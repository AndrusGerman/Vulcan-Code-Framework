#include "resident.hpp"
#include "gpu.hpp"
#include <memory>
#include <thread>
#include <deque>
#include <condition_variable>
#include <array>
namespace resident12 {
namespace {
using Pixels=std::vector<int16_t>;
struct Result {uint32_t index,sad,pruned,zero;};
struct Map {int poc,ref,w,h;std::vector<Result> values;};
struct Frame {
    int poc,w,h;
    Pixels data;
    Frame(int p,Plane src):poc(p),w(src.w),h(src.h),data(w*h){
        for(int y=0;y<h;y++)std::memcpy(data.data()+y*w,src.buf+y*src.pitch,2*w);
    }
};
struct Job {
    Frame org;
    std::shared_ptr<const Frame> ref;
};
struct Slot {
    std::shared_ptr<const Frame> ref;
    uint64_t last=0;
};
constexpr size_t capacity=4096u*2304u;
struct Cache {
    Slot slots[2];
    unsigned prepare(motionvk::Engine& engine,const Job& job,bool& reuse){
        auto dst=static_cast<int16_t*>(engine.input.ptr);
        size_t size=2*job.org.data.size();
        std::memcpy(dst,job.org.data.data(),size);
        stats.bytes+=size;
        unsigned id=slots[0].last<=slots[1].last?0u:1u;
        reuse=false;
        for(unsigned i=0;i<2;i++)if(slots[i].ref&&slots[i].ref->poc==job.ref->poc&&
            slots[i].ref->w==job.ref->w&&slots[i].ref->h==job.ref->h){
            reuse=true;id=i;break;
        }
        if(reuse)++stats.reuse;
        else{
            std::memcpy(dst+capacity+id*3*capacity,job.ref->data.data(),size);
            slots[id].ref=job.ref;
            ++stats.builds;stats.bytes+=size;
        }
        slots[id].last=stats.submissions+1;
        return id;
    }
};

