#include "filters.hpp"
#include "gpu.hpp"
namespace filters {
bool run(Kind k,const std::vector<int16_t>& src,unsigned x,unsigned y,unsigned groups,std::vector<int>& dst){
    static std::mutex guard;
    std::lock_guard<std::mutex> lock(guard);
    auto t=trace::Clock::now();
    auto& m=meters[k];
    try{
        static const uint32_t shader[]=
#include "filters.inc"
        ;
        static motionvk::Engine engine(false,shader,sizeof(shader));
        size_t bytes=src.size()*2;
        if(bytes>(32u<<20)||dst.size()*4>engine.OUT||!groups||groups>65535)throw std::runtime_error("filter bounds");
        std::memcpy(engine.input.ptr,src.data(),bytes);
        if(bytes%4)std::memset(static_cast<char*>(engine.input.ptr)+bytes,0,2);
        trace::Vulkan metrics;
        engine.dispatch(groups,1,1,{x,y,unsigned(k),0},metrics);
        std::memcpy(dst.data(),engine.output.ptr,dst.size()*4);
        m.values+=dst.size()*(k==Fraction?2:1);m.ms+=trace::elapsed(t);
        ++engine.calls;engine.blocks+=groups;engine.ms+=trace::elapsed(t);
        return true;
    }catch(const std::exception& e){
        if(++m.errors==1)std::fprintf(stderr,"Vulkan filter: %s\n",e.what());
        return false;
    }
}
}
