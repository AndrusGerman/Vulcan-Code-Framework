#include "bounds.hpp"
#include "gpu.hpp"
#include <memory>
namespace bounds {
bool compute(const Grid& g,Values& result){
    const int W=g.width(),H=g.height(),n=g.cols*g.rows;
    if(W>1024||H>1024||W<1||H<1||n>768*768)return false;
    auto start=std::chrono::steady_clock::now();
    if(!gpu)cpu(g,result);
    else{
        static std::mutex mutex;
        std::unique_lock<std::mutex> guard(mutex,std::try_to_lock);
        if(!guard||fail.load()){++busy;return false;}
        static std::unique_ptr<motionvk::Engine> engine;
        try{
            static const uint32_t shader[]=
#include "bounds.inc"
            ;
            if(!engine)engine=std::make_unique<motionvk::Engine>(false,shader,sizeof(shader));
            auto& e=*engine;
            local=e.input.local;
            int* a=static_cast<int*>(e.input.ptr);
            const int header[16]={g.w,g.h,g.cols,g.rows,g.spacing,g.step,g.shift,0,g.sums[0],g.sums[1],g.sums[2],g.sums[3]};
            std::memcpy(a,header,sizeof(header));
            auto dst=reinterpret_cast<int16_t*>(a+16);
            for(int y=0;y<H;y++)std::memcpy(dst+y*W,g.ref+y*g.stride,2*W);
            if(W*H%2)dst[W*H]=0;
            trace::Vulkan timing{};
            e.dispatch((n+63)/64,1,1,{unsigned(W),unsigned(H),65533,0},timing);
            result.resize(n);
            std::memcpy(result.data(),e.output.ptr,n*sizeof(uint32_t));
            ++sent;evaluated+=n;upload+=2*W*H+64;
        }catch(const std::exception& ex){
            ++fail;std::fprintf(stderr,"[bounds] %s\n",ex.what());engine.reset();return false;
        }
        guard.unlock();
        if(verify){
            thread_local Values expected;
            cpu(g,expected);checked+=n;
            if(expected!=result){++errors;return false;}
        }
    }
    elapsed+=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();
    ++grids;tested+=n;
    return true;
}
}
