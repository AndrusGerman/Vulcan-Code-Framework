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
    auto start=trace::Clock::now();
    unsigned slot=cache.prepare(engine,job,reuse);
    auto& v=trace::vkdata;
    v.upload+=trace::elapsed(start);
    engine.dispatch(nx,ny,1,{w,h,65532,4*slot+(reuse?2u:0u)},v);
    ++engine.calls;engine.blocks+=n;
    ++v.calls;v.blocks+=n;
    ++stats.submissions;stats.grids+=n;stats.peak=std::max<uint64_t>(stats.peak,n);
    auto map=std::make_shared<Map>();
    map->poc=job.org.poc;map->ref=job.ref->poc;map->w=w;map->h=h;
    map->values.resize(n);
    auto read=trace::Clock::now();
    std::memcpy(map->values.data(),engine.output.ptr,n*sizeof(Result));
    v.download+=trace::elapsed(read);
    engine.ms+=trace::elapsed(start);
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
struct Entry {
    std::atomic<int> owner{-1};
    std::shared_ptr<Map> map;
};
Entry entries[64];
std::mutex mu;
std::condition_variable ready;
std::deque<Job> jobs;
std::thread worker;
bool stopping=false,initialized=false;
std::shared_ptr<const Frame> recent[2];
void loop(){
    try{
        static const uint32_t shader[]=
#include "resident.inc"
        ;
        static motionvk::Engine engine(false,shader,sizeof(shader));
        static bool warm=false;
        trace::vkdata.gpu=engine.name;trace::vkdata.setup=warm?0:engine.setupMs;
        warm=true;stats.local=engine.input.local;
        Cache cache{};
        {std::lock_guard<std::mutex> lock(mu);initialized=true;}
        ready.notify_all();
        for(;;){
            std::unique_lock<std::mutex> lock(mu);
            ready.wait(lock,[]{return stopping||!jobs.empty();});
            if(jobs.empty())break;
            auto job=std::move(jobs.front());jobs.pop_front();
            lock.unlock();
            auto m=run(engine,cache,job);
            if(stats.errors)break;
            auto& slot=entries[unsigned(m->poc)%64];
            std::atomic_store(&slot.map,std::move(m));
        }
    }catch(const std::exception& e){
        stats.failed=true;
        {std::lock_guard<std::mutex> lock(mu);initialized=true;}
        ready.notify_all();
        std::fprintf(stderr,"[resident] %s\n",e.what());
    }
}
}
Session::Session(bool on,bool verify){
    active=on;audit=on&&verify;
    stats={};hits=pending=other=drops=lookup=0;
    if(!on)return;
    for(auto& e:entries)e.owner=-1;
    stopping=initialized=false;
    worker=std::thread(loop);
    // Only verification runs may delay encoding for a cold driver.
    if(audit){
        std::unique_lock<std::mutex> lock(mu);
        ready.wait(lock,[]{return initialized;});
    }
}
void Session::finish(){
    if(!worker.joinable())return;
    auto t=trace::Clock::now();
    {std::lock_guard<std::mutex> lock(mu);stopping=true;}
    ready.notify_one();worker.join();
    jobs.clear();recent[0].reset();recent[1].reset();
    for(auto& e:entries)e.map.reset();
    stats.drain=trace::elapsed(t);
}
bool predict(int poc,int ref,int x,int y,Plane org,Plane reco,int& dx,int& dy){
    if(poc<0||org.w!=reco.w||org.h!=reco.h||org.w<16||org.h<16||
       org.w>4096||org.h>2304||org.pitch<org.w||reco.pitch<org.w||!org.buf||!reco.buf)return false;
    ++lookup;
    auto& slot=entries[unsigned(poc)%64];
    int old=slot.owner.load();
    if(old<poc&&slot.owner.compare_exchange_strong(old,poc)){
        // Copy before returning to VVenC. Neither picture lifetime nor raw
        // encoder pointers cross the asynchronous queue boundary.
        try{
            std::shared_ptr<const Frame> image;
            {
                std::lock_guard<std::mutex> lock(mu);
                if(jobs.size()>=3){++drops;return false;}
                for(auto& p:recent)if(p&&p->poc==ref&&p->w==org.w&&p->h==org.h)image=p;
            }
            if(!image)image=std::make_shared<Frame>(ref,reco);
            Job j{Frame(poc,org),image};
            {
                std::lock_guard<std::mutex> lock(mu);
                if(jobs.size()>=3){++drops;return false;}
                if(recent[0]!=image){recent[1]=recent[0];recent[0]=image;}
                jobs.push_back(std::move(j));
            }
            ready.notify_one();
        }catch(const std::bad_alloc&){++drops;}
    }
    auto m=std::atomic_load(&slot.map);
    if(!m||m->poc!=poc){++pending;return false;}
    if(m->ref!=ref||x<0||y<0||x>=m->w/16*16||y>=m->h/16*16){++other;return false;}
    auto j=m->values[(y/16)*(m->w/16)+x/16].index;
    dx=(int(j%8)-4)*5;dy=(int(j/8)-4)*5;
    ++hits;
    return true;
}
}

