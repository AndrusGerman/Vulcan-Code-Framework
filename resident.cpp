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
// Exhaustive independent reference. Include edge tiles and deterministic interior samples.
bool validate(const Job& job,int index,const Result& r){
    int w=job.org.w,h=job.org.h;
    int x=index%(w/16)*16,y=index/(w/16)*16;
    unsigned win=0,cost=~0u,zero=0;
    for(unsigned j=0;j<64;j++){
        int a=x+(int(j%8)-4)*5,b=y+(int(j/8)-4)*5;
        if(a<0||b<0||a+16>w||b+16>h)continue;
        unsigned sad=0;
        for(int k=0;k<16;k++)for(int l=0;l<16;l++)
            sad+=std::abs(int(job.org.data[(y+k)*w+x+l])-job.ref->data[(b+k)*w+a+l]);
        if(j==36)zero=sad;
        if(sad<cost){win=j;cost=sad;}
    }
    return r.index==win&&r.sad==cost&&r.zero==zero;
}
std::shared_ptr<Map> run(motionvk::Engine& engine,Cache& cache,const Job& job){
    const auto w=unsigned(job.org.w),h=unsigned(job.org.h);
    const unsigned nx=w/16,ny=h/16,n=nx*ny;
    bool reuse=false;
    unsigned slot=cache.prepare(engine,job,reuse);
    auto& v=trace::vkdata;
    engine.dispatch(nx,ny,1,{w,h,65532,4*slot+(reuse?2u:0u)},v);
    ++engine.calls;engine.blocks+=n;
    ++v.calls;v.blocks+=n;
    ++stats.submissions;stats.grids+=n;stats.peak=std::max<uint64_t>(stats.peak,n);
    auto map=std::make_shared<Map>();
    map->poc=job.org.poc;map->ref=job.ref->poc;map->w=w;map->h=h;
    map->values.resize(n);
    std::memcpy(map->values.data(),engine.output.ptr,n*sizeof(Result));
    for(unsigned i=0;i<n;i++){
        const auto& r=map->values[i];
        stats.pruned+=r.pruned;
        if(r.index>=64||r.sad>r.zero||r.pruned>63)++stats.errors;
        if(audit&&(i==0||i+1==n||(i+unsigned(job.org.poc))%31==0)){
            ++stats.checked;
            if(!validate(job,int(i),r))++stats.errors;
        }
    }
    return map;
}

