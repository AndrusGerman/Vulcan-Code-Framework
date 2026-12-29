// Compare trusted local SPIR-V builds of av2_open_me.comp in the full dual path.
// Supply eight consecutive UHD luma planes, MSB-aligned to 8 bits per sample.
#include "../codecs/av2/open-me.hpp"
#include <fstream>
#include <iostream>
#include <io.h>
#include <fcntl.h>
#include <chrono>
#include <random>
using namespace vkcf;
int main(int argc,char** argv)try{
    const bool stream=argc>1&&std::string(argv[1])=="--luma8";
    const bool rank=argc>(stream?2:1)&&std::string(argv[stream?2:1])=="--rank";
    const int first=(stream?2:1)+int(rank);
    if(argc<first+2)return 2;
    if(stream&&_setmode(_fileno(stdin),_O_BINARY)==-1)return 4;
    constexpr unsigned w=3840,h=2160,refs=7,cells=w*h/256;
    using M=av2::OpenMe;
    compute::Search gpu(true,M::inBytes(w,h),M::outBytes(w,h));
    gpu.enableTiming();
    if(!gpu.timestamps)throw std::runtime_error("Timestamps required");
    std::vector<M> variants;
    for(int a=first;a<argc;a++){
        std::ifstream f(argv[a],std::ios::binary|std::ios::ate);
        auto bytes=f.tellg();
        if(bytes<20||bytes>4194304||bytes%4)throw std::runtime_error("Shader length");
        std::vector<uint32_t> words(size_t(bytes)/4);
        f.seekg(0);
        if(!f.read(reinterpret_cast<char*>(words.data()),bytes))return 3;
        variants.emplace_back(gpu);
        variants.back().pipe=compute::kernel(*gpu.device,*gpu.layout,words.data(),size_t(bytes));
    }
    std::vector<uint8_t> data((refs+1)*w*h);
    if(stream){
        if(!std::cin.read(reinterpret_cast<char*>(data.data()),data.size())||
            std::cin.peek()!=std::char_traits<char>::eof())throw std::runtime_error("Expected 8 UHD luma planes");
    }else{
        std::mt19937 rng(277);
        for(auto& v:data)v=uint8_t(rng());
    }
    VkcfMePlane planes[refs+1]{};
    unsigned next=1;
    for(unsigned i=0;i<=refs;i++)planes[i==3?0:next++]={data.data()+i*w*h,w,i+1};
    // Each variant uploads the same immutable references in identical slots.
    // Clear unused proposal words before comparing every frame.
    av2::MotionTable table(w,h,refs);
    std::vector<uint32_t> decisions(2*cells),expected,map;
    constexpr unsigned nx=(w+63)/64,ny=(h+63)/64,tiles=nx*ny;
    std::vector<uint32_t> weak(tiles);
    unsigned weakTiles=0;
    auto& timer=gpu.times[compute::Search::OpenME];
    std::vector<std::vector<double>> times(variants.size()),wall(variants.size());
    using Clock=std::chrono::steady_clock;
    for(unsigned round=0;round<14;round++)for(size_t i=0;i<variants.size();i++){
        size_t k=round%2?variants.size()-1-i:i;
        const auto before=timer.gpuMs;
        std::memset(gpu.output.ptr,0,M::outBytes(w,h));
        std::fill(decisions.begin(),decisions.end(),0u);
        const auto start=Clock::now();
        variants[k].run(gpu,0,table,planes,w,h,false,3,decisions.data(),decisions.data()+cells,
                        false,true,true,10,3,5,false,3,false,3,rank&&k?8:0);
        const double ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        if(rank&&k){
            auto data=decisions.data()+cells+10*tiles;
            if(!std::equal(weak.begin(),weak.end(),data))throw std::runtime_error("GPU rank mismatch");
            std::fill_n(data,tiles,0u);
        }
        if(!round&&!k){
            if(rank)for(unsigned y=0;y<ny;y++)for(unsigned x=0;x<nx;x++){
                weak[y*nx+x]=M::weakMask(table.block(x,y),table.refs,true);
                weakTiles+=weak[y*nx+x]!=0;
            }
            expected=table.words;map=decisions;
            variants[k].audit(table,planes,w,h);
            if(variants[k].differences||!variants[k].verified)throw std::runtime_error("CPU mismatch");
        }else if(table.words!=expected || decisions!=map)throw std::runtime_error("ME output differs");
        if(round>=2){
            times[k].push_back(timer.gpuMs-before);
            wall[k].push_back(ms);
        }
    }
    std::cout<<(stream?"luma8 ":"synthetic ")<<gpu.name<<" UHD 7 refs, "<<table.words.size()
             <<" matching records, CPU checks "<<variants[0].verified<<"\n";
    if(rank)std::cout<<"weak tiles "<<weakTiles<<"/"<<tiles<<" (first variant off, others enabled)\n";
    for(size_t k=0;k<times.size();k++){
        auto& v=times[k];std::sort(v.begin(),v.end());
        auto& elapsed=wall[k];std::sort(elapsed.begin(),elapsed.end());
        std::cout<<argv[k+first]<<" wall ms "<<(elapsed[5]+elapsed[6])/2<<" GPU ms "<<(v[5]+v[6])/2<<" min "<<v.front()<<" max "<<v.back()<<"\n";
    }
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
