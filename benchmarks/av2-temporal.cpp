// Compare trusted local builds of av2_temporal.comp with identical push constants.
// First argument is the reference SPIR-V, followed by one or more candidates.
#include "../codecs/av2/temporal.hpp"
#include <fstream>
#include <iostream>
#include <vector>
#include <random>
using namespace vkcf;
int main(int argc,char** argv)try{
    if(argc<3)return 2;
    constexpr unsigned w=3840,h=2160,refs=3;
    using T=av2::Temporal;
    compute::Search gpu(true,T::inputBytes(w,h),T::outputBytes(w,h));
    gpu.enableTiming();
    if(!gpu.timestamps)throw std::runtime_error("Timestamps required");
    std::vector<T> variants;
    for(int a=1;a<argc;a++){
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
            for(unsigned j=0;j<height;j++)for(unsigned i=0;i<width;i++)
                y[j*width+i]=uint8_t(((i+3*f)^(j+f))%248+rng()%5);
            for(auto& b:low)b=uint8_t(rng());
            pic[f].hi[c]=y.data();pic[f].lo[c]=low.data();pic[f].stride[c]=width;
        }
    }
    auto& timer=gpu.times[compute::Search::Filter];
    std::vector<std::vector<double>> times(variants.size());
    std::vector<uint8_t> expected;
    const size_t active=2*T::samples(w,h)+((w+15)/16)*((h+15)/16)*refs*4;
    for(unsigned round=0;round<14;round++)for(size_t i=0;i<variants.size();i++){
        size_t k=round%2?variants.size()-1-i:i;
        unsigned x=0,y=0;
        const auto before=timer.gpuMs;
        if(round==0)std::memset(gpu.output.ptr,k?0xaa:0x55,active);
        variants[k].run(gpu,0,pic,refs,w,h,true,&x,&y,false,true);
        if(!round){
            auto data=static_cast<const uint8_t*>(gpu.output.ptr);
            if(!k)expected.assign(data,data+active);
            else if(std::memcmp(data,expected.data(),active))throw std::runtime_error("TF output differs");
        }
        if(round>=2)times[k].push_back(timer.gpuMs-before);
    }
    std::cout<<gpu.name<<" 4K 10-bit, 3 refs, matching samples and vectors\n";
    for(size_t k=0;k<times.size();k++){
        auto& v=times[k];std::sort(v.begin(),v.end());
        std::cout<<argv[k+1]<<" median ms "<<(v[5]+v[6])/2<<" min "<<v.front()<<" max "<<v.back()<<"\n";
    }
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
