#include "tz.hpp"
#include "gpu.hpp"
#include <condition_variable>
#include <deque>
#include <algorithm>
#include <atomic>
namespace raster {
namespace {
struct Job{
    Grid g;
    std::vector<uint32_t>* costs;
    bool done=false,valid=false;
};
std::mutex mu;
std::condition_variable ready;
std::deque<Job*> queue;
bool running=false;
Stats stats;
std::atomic<unsigned> accepted{0};
std::atomic<uint64_t> distribution[6]{};
constexpr unsigned capacity=16;
constexpr size_t headerWords=capacity*12;
struct Result{size_t input,output;};
Result submit(Job** jobs,unsigned n){
    // The engine, pipeline and mapped allocations persist between batches.
    static motionvk::Engine engine(true);
    auto& gpu=trace::vkdata;
    gpu.gpu=engine.name;
    stats.cached=engine.output.cached;
    const auto t=trace::Clock::now();
    auto* meta=static_cast<uint32_t*>(engine.input.ptr);
    auto* data=static_cast<int16_t*>(engine.input.ptr);
    unsigned pos=2*headerWords,base=0,largest=0;
    for(unsigned j=0;j<n;++j){
        const auto& g=jobs[j]->g;
        const unsigned width=g.w+(g.columns-1)*g.step;
        const unsigned height=g.h+(g.lines-1)*g.step;
        const unsigned rows=g.h>>g.shift;
        const unsigned count=g.columns*g.lines;
        if((pos+g.w*rows+width*height+2)*sizeof(int16_t)>engine.IN ||
            (base+count)*sizeof(uint32_t)>engine.OUT)throw std::runtime_error("TZ buffer too small");
        uint32_t head[12]={count,g.columns,g.step,g.w,rows,width,pos,pos+g.w*rows,g.shift,base,g.precision,0};
        std::memcpy(meta+j*12,head,sizeof(head));
        for(unsigned y=0;y<g.h;y+=1u<<g.shift){
            std::memcpy(data+pos,g.org+y*g.srcPitch,g.w*2);pos+=g.w;
        }
        for(unsigned y=0;y<height;y++){
            std::memcpy(data+pos,g.ref+y*g.refPitch,width*2);pos+=width;
        }
        pos=(pos+1)&~1u;
        largest=std::max(largest,count);base+=count;
    }
    gpu.upload+=trace::elapsed(t);
    engine.dispatch(largest,n,1);
    auto read=trace::Clock::now();
    auto* src=static_cast<const uint32_t*>(engine.output.ptr);
    for(unsigned j=0;j<n;++j){
        auto& dst=*jobs[j]->costs;
        std::memcpy(dst.data(),src,dst.size()*4);
        src+=dst.size();
    }
    gpu.download+=trace::elapsed(read);
    gpu.calls++;gpu.blocks+=n;
    engine.calls++;engine.blocks+=n;engine.ms+=trace::elapsed(t);
    return {size_t(pos)*2,size_t(base)*4};
}
}
void reset(){
    stats={};accepted=0;for(auto& i:distribution)i=0;
}
Stats snapshot(){
    Stats s=stats;
    for(size_t i=0;i<s.histogram.size();i++)s.histogram[i]=distribution[i].load();
    return s;
}
void checked(unsigned n,unsigned wrong){
    std::lock_guard<std::mutex> lk(mu);
    stats.audited+=n;stats.mismatch+=wrong;
}
bool evaluate(const Grid& g,std::vector<uint32_t>& out){
    const unsigned count=g.columns*g.lines;
    ++distribution[count<128?0:count<256?1:count<512?2:count<1024?3:count<2048?4:5];
    if(count<threshold || count>32768 || g.w>128 || g.h>128 || g.shift>1 ||
       g.w%2 || g.h%(1u<<g.shift) || g.w+(g.columns-1)*g.step>768 ||
       g.h+(g.lines-1)*g.step>768 || (limit&&accepted.fetch_add(1)>=limit))return false;
    auto start=trace::Clock::now();
    out.resize(count);
    Job me{g,&out};
    std::unique_lock<std::mutex> lk(mu);
    if(stats.failed)return false;
    queue.push_back(&me);
    // The first caller submits immediately. Other workers join the next batch
    // while the device is busy. Never wait for a minimum number of workers.
    while(!me.done){
        ready.wait(lk,[&]{return me.done||(!running&&queue.front()==&me);});
        if(me.done)break;
        running=true;
        Job* group[capacity]{};
        unsigned n=0;
        while(!queue.empty()&&n<capacity){
            group[n++]=queue.front();queue.pop_front();
        }
        lk.unlock();
        bool success=true;
        Result amount{};
        try{amount=submit(group,n);}
        catch(const std::exception& e){
            success=false;std::fprintf(stderr,"TZ Vulkan: %s\n",e.what());
        }
        lk.lock();
        if(!success){
            stats.failed=true;
            for(auto* j:queue)j->done=true;
            queue.clear();
        }
        stats.inputBytes+=amount.input;stats.outputBytes+=amount.output;
        stats.peak=std::max<uint64_t>(n,stats.peak);
        for(unsigned i=0;i<n;i++){
            group[i]->done=true;group[i]->valid=success;
            if(success){stats.grids++;stats.candidates+=group[i]->costs->size();}
        }
        running=false;ready.notify_all();
    }
    stats.waitedMs+=trace::elapsed(start);
    return me.valid;
}
}
