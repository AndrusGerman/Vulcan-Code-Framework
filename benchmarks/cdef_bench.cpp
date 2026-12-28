// Isolate the luma pass from the codec. Compare all active costs before
// timing, alternate dispatch order, and keep the same resident input.
#include "../compute/motion/search.hpp"
#include <fstream>
#include <iostream>
#include <vector>
#include <iomanip>

using vkcf::compute::Search;
struct Shader {
    std::string name;
    vk::UniquePipeline pipe;
    std::vector<double> samples;
    bool compact;
};
static void runCase(unsigned w,unsigned h,int argc,char** argv,bool timed) {
    unsigned pixels=w*h,n=pixels/64;
    Search gpu(true,4*pixels,44*n);
    gpu.enableTiming();
    if(!gpu.timestamps)throw std::runtime_error("no GPU timers");
    std::cerr<<gpu.name<<" "<<w<<"x"<<h<<" input_local="<<gpu.input.local<<" output_local="<<gpu.output.local<<"\n";
    std::vector<Shader> shaders;
    bool compact=false;
    for(int i=1;i<argc;i++){
        if(std::string(argv[i])=="--compact"){
            if(i==1||i==argc-1)throw std::runtime_error("expected fixed reference and packed variant");
            compact=true;continue;
        }
        std::ifstream f(argv[i],std::ios::binary|std::ios::ate);
        if(!f || f.tellg()<20 || size_t(f.tellg())%4)throw std::runtime_error("bad SPIR-V size");
        std::vector<uint32_t> words(size_t(f.tellg())/4);
        f.seekg(0);
        if(!f.read((char*)words.data(),words.size()*4))throw std::runtime_error("SPIR-V read");
        shaders.push_back({argv[i],vkcf::compute::kernel(*gpu.device,*gpu.layout,words.data(),words.size()*4),{},compact});
    }
    // Deterministic mix of gradients, low and high variance texture, clipped
    // values, and all eight orientations, independent of encoder decisions.
    auto src=static_cast<uint16_t*>(gpu.input.ptr);
    auto result=static_cast<uint32_t*>(gpu.output.ptr);
    unsigned seed=1009;
    auto next=[&](){return seed=seed*1664525u+1013904223u;};
    for(unsigned i=0;i<pixels;i++){
        int center=(i%w+i/w*3)&1023;
        int x=(i/w)%96<32?int(next()>>22):std::clamp(center+int(next()>>27)-16,0,1023);
        src[i]=uint16_t(x);
        src[i+pixels]=uint16_t(std::clamp(x+int(next()>>28)-8,0,1023));
    }
    for(unsigned i=0;i<n;i++){
        unsigned var=i%11==0?0u:(next()>>13)>>(i%16);
        result[i]=(var<<3)|(i%8);
    }
    auto dispatch=[&](Shader& s,unsigned mask,unsigned damping){
        gpu.device->resetCommandPool(*gpu.commands);
        auto cb=gpu.cb;
        cb.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        gpu.startTiming(Search::Cdef);
        auto bind=vk::PipelineBindPoint::eCompute;
        cb.bindPipeline(bind,*s.pipe);
        cb.bindDescriptorSets(bind,*gpu.layout,0,1,&gpu.ds,0,nullptr);
        unsigned pc[]={0,w,n,2,h,mask,damping};
        cb.pushConstants(*gpu.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),pc);
        cb.dispatch(w/8,h/8,1);
        auto& timer=gpu.times[Search::Cdef];
        const auto before=timer.gpuMs;
        gpu.finish();
        return timer.gpuMs-before;
    };
    for(unsigned mask:{1023u,341u,5u,1u,514u,896u}){
        if(timed && mask!=1023 && mask!=341 && mask!=5)continue;
        for(unsigned damp=3;damp<=6;damp++){
            if(timed && damp!=5)continue;
            std::vector<uint32_t> reference;
            for(auto& s:shaders){
                std::fill_n(result+n,10*n,UINT32_MAX);
                dispatch(s,mask,damp);
                unsigned packed=0;
                for(unsigned i=0;i<10*n;i++){
                    if(!(mask>>(i%10)&1))continue;
                    const auto value=result[n+(s.compact?packed++:i)];
                    if(value>64u*1023*1023 ||
                       (!reference.empty() && reference[i]!=value)){
                        std::cerr<<s.name<<" mask="<<mask<<" damp="<<damp<<" block="<<i/10<<" k="<<i%10<<"\n";
                        throw std::runtime_error("CDEF cost mismatch");
                    }
                }
                if(reference.empty())reference.assign(result+n,result+11*n);
            }
        }
        if(!timed)continue;
        for(auto& s:shaders){s.samples.clear();dispatch(s,mask,5);}
        for(unsigned r=0;r<12;r++)for(size_t k=0;k<shaders.size();k++){
            auto& s=shaders[(r%2)?shaders.size()-1-k:k];
            s.samples.push_back(dispatch(s,mask,5));
        }
        for(auto& s:shaders){
            auto& v=s.samples;
            std::sort(v.begin(),v.end());
            std::cout<<s.name<<","<<mask<<","<<v.size()<<","<<(v[5]+v[6])/2<<","<<v.front()<<","<<v.back()<<"\n";
        }
    }
}
int main(int argc,char** argv)try{
    if(argc<3)throw std::runtime_error("usage: cdef_bench reference.spv candidate.spv ... [--compact packed.spv ...]");
    runCase(648,368,argc,argv,false);
    std::cout<<std::fixed<<std::setprecision(5)<<"shader,mask,n,median_ms,min_ms,max_ms\n";
    runCase(3840,2160,argc,argv,true);
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
