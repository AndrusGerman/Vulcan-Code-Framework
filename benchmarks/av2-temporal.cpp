// Compare trusted local builds of av2_temporal.comp with identical push constants.
// First argument is the reference SPIR-V, followed by one or more candidates.
#include "../codecs/av2/temporal.hpp"
#include <fstream>
#include <iostream>
#include <vector>
#include <random>
#include <io.h>
#include <fcntl.h>
using namespace vkcf;
int main(int argc,char** argv)try{
    const bool stream=argc>1&&std::string(argv[1])=="--yuv420p10le";
    const int first=stream?2:1;
    if(argc<first+2)return 2;
    if(stream&&_setmode(_fileno(stdin),_O_BINARY)==-1)return 4;
    constexpr unsigned w=3840,h=2160,refs=3;
    using T=av2::Temporal;
    compute::Search gpu(true,T::inputBytes(w,h),T::outputBytes(w,h));
    gpu.enableTiming();
    if(!gpu.timestamps)throw std::runtime_error("Timestamps required");
    std::vector<T> variants;
    for(int a=first;a<argc;a++){
        std::ifstream f(argv[a],std::ios::binary|std::ios::ate);
        auto bytes=f.tellg();
        if(bytes<20||bytes>4194304||bytes%4)throw std::runtime_error("Shader length");
        std::vector<uint32_t> words(size_t(bytes)/4);
        f.seekg(0);
        if(!f.read(reinterpret_cast<char*>(words.data()),bytes))return 3;
        variants.emplace_back(gpu);
        variants.back().pipeline=compute::kernel(*gpu.device,*gpu.layout,words.data(),size_t(bytes));
    }
    VkcfTfPic pic[refs+1]{};
    std::vector<uint8_t> hi[refs+1][3],lo[refs+1][3];
    std::vector<uint16_t> dst[3];
    std::mt19937 rng(992);
    for(unsigned c=0;c<3;c++){
        const unsigned width=c?w/2:w,height=c?h/2:h;
        dst[c].resize(width*height);pic[0].dst[c]=dst[c].data();
        for(unsigned f=0;f<=refs;f++){
            auto& y=hi[f][c];y.resize(width*height);
            auto& low=lo[f][c];low.resize(y.size()/4);
            if(!stream)for(unsigned j=0;j<height;j++)for(unsigned i=0;i<width;i++)
                y[j*width+i]=uint8_t(((i+3*f)^(j+f))%248+rng()%5);
            if(!stream)for(auto& b:low)b=uint8_t(rng());
            pic[f].hi[c]=y.data();pic[f].lo[c]=low.data();pic[f].stride[c]=width;
        }
    }
    // Four frames in display order. Filter the second using -1, +1 and +2.
    if(stream){
        std::vector<uint16_t> line(w);
        for(unsigned f:{1u,0u,2u,3u})for(unsigned c=0;c<3;c++){
            const unsigned width=c?w/2:w,height=c?h/2:h;
            for(unsigned j=0;j<height;j++){
                if(!std::cin.read(reinterpret_cast<char*>(line.data()),2*width))
                    throw std::runtime_error("Missing 3840x2160 yuv420p10le samples");
                for(unsigned x=0;x<width;x++){
                    const unsigned index=j*width+x;
                    if(line[x]>1023)throw std::runtime_error("Sample exceeds 10 bits");
                    hi[f][c][index]=uint8_t(line[x]>>2);
                    lo[f][c][index/4]|=uint8_t((line[x]&3)<<(6-2*(x%4)));
                }
            }
        }
        if(std::cin.peek()!=std::char_traits<char>::eof())throw std::runtime_error("Expected exactly four input frames");
    }
    auto& timer=gpu.times[compute::Search::Filter];
    std::vector<std::vector<double>> times(variants.size()),wall(variants.size());
    using Clock=std::chrono::steady_clock;
    std::vector<uint8_t> expected;
    const size_t active=2*T::samples(w,h)+((w+15)/16)*((h+15)/16)*refs*4;
    for(unsigned round=0;round<14;round++)for(size_t i=0;i<variants.size();i++){
        size_t k=round%2?variants.size()-1-i:i;
        unsigned x=0,y=0;
        const auto before=timer.gpuMs;
        if(round==0)std::memset(gpu.output.ptr,k?0xaa:0x55,active);
        const auto start=Clock::now();
        variants[k].run(gpu,0,pic,refs,w,h,true,&x,&y,false,true);
        const double ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        if(!round){
            auto data=static_cast<const uint8_t*>(gpu.output.ptr);
            if(!k)expected.assign(data,data+active);
            else if(std::memcmp(data,expected.data(),active))throw std::runtime_error("TF output differs");
        }
        if(round>=2){
            times[k].push_back(timer.gpuMs-before);
            wall[k].push_back(ms);
        }
    }
    std::cout<<(stream?"yuv420p10le ":"synthetic ")<<gpu.name<<" 4K 10-bit, 3 refs, matching samples and vectors\n";
    for(size_t k=0;k<times.size();k++){
        auto& v=times[k];std::sort(v.begin(),v.end());
        auto& elapsed=wall[k];std::sort(elapsed.begin(),elapsed.end());
        std::cout<<argv[k+first]<<" wall ms "<<(elapsed[5]+elapsed[6])/2<<" GPU ms "<<(v[5]+v[6])/2<<" min "<<v.front()<<" max "<<v.back()<<"\n";
    }
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
