#include "tz.hpp"
#include "pool16.hpp"
#include "multi.hpp"
#include "coop.hpp"
#include "field.hpp"
#include "gpu.hpp"
#include <condition_variable>
#include <deque>
#include <thread>
#include <unordered_set>
#include <unordered_map>
#include <algorithm>
#include <atomic>
namespace raster {
namespace {
using Job=Request;
std::mutex mu;
std::condition_variable ready;
std::deque<Job*> queue;
bool busy[2]{};
Stats stats;
std::unordered_set<int> frames;
std::mutex budgetMutex;
struct Budget {unsigned used=0,seen=0,large=0,open=0;};
std::unordered_map<int,Budget> pictureBudget;
uint64_t passId=0;
unsigned activePictures=0;
thread_local unsigned currentAddress=0,regionLimit=0,regionTaken=0;

std::atomic<unsigned> inflight{0},bypass{0};
std::atomic<unsigned> accepted{0};
std::atomic<uint64_t> distribution[6]{};
constexpr unsigned capacity=16;
constexpr size_t headerWords=capacity*12;
struct Result{size_t uploads=0,residentGrids=0,padded=0,saved=0,pruned=0,input=0,output=0,hits=0,misses=0;bool timeline=false,wave=false,local=false,cached=false;trace::Vulkan gpu;};
// Row slots are pinned until the command using them has completed.
// A pointer only selects a bucket. Compare the actual pixels on every hit.
struct Rows {
    struct Entry {uint64_t epoch=0;unsigned width=0;int16_t pixels[768];};
    // Index overlapping windows by source address. Never dereference a
    // retained address. Validate all requested pixels against the CPU shadow.
    struct Window {uintptr_t base=0;unsigned slot=0;uint64_t serial=0;};
    std::vector<Window> windows=std::vector<Window>(65536);
    std::vector<uint64_t> serial=std::vector<uint64_t>(16384);
    static size_t bucket(uintptr_t address){return ((address>>8)*0x9e3779b97f4a7c15ULL)>>48;}
    std::vector<Entry> entries=std::vector<Entry>(16384);
    uint64_t epoch=0;
    unsigned put(const int16_t* p,unsigned w,int16_t* data,Result& r){
        const auto addr=uintptr_t(p);
        const Window& win=windows[bucket(addr)];
        if(win.serial && serial[win.slot]==win.serial && addr>=win.base){
            auto& e=entries[win.slot];
            size_t delta=(addr-win.base)/2;
            if(delta+w<=e.width && !std::memcmp(e.pixels+delta,p,w*2)){
                ++r.hits;r.saved+=w*2;e.epoch=epoch;
                return (8u<<19)+win.slot*768+unsigned(delta);
            }
        }
        uint64_t h=uintptr_t(p)*0x9e3779b97f4a7c15ULL;
        unsigned slot=unsigned(h>>50);
        for(;;slot=(slot+1)&16383){
            auto& e=entries[slot];
            unsigned offset=(8u<<19)+slot*768;
            if(e.width==w && !std::memcmp(e.pixels,p,w*2)){
                ++r.hits;r.saved+=w*2;e.epoch=epoch;return offset;
            }
            if(e.epoch==epoch)continue;
            ++serial[slot];
            for(uintptr_t page=addr&~uintptr_t(255);page<addr+w*2;page+=256)
                windows[bucket(page)]={addr,slot,serial[slot]};
            std::memcpy(e.pixels,p,w*2);
            std::memcpy(data+offset,p,w*2);
            e.epoch=epoch;e.width=w;r.input+=w*2;++r.misses;return offset;
        }
    }
};
struct Slot {
    bool expanded=resident;
    // Strong ownership keeps the device alive across session teardown.
    std::shared_ptr<motionvk::Engine> parent=multi13::shared15?multi13::acquire():nullptr;
    motionvk::Engine engine{true,nullptr,0,false,expanded&&!parent,nullptr,0,
        parent?parent.get():field::sharedDevice(),0,0,bool(parent),false,false,parent&&parent->lane20?3u:0u};
    Rows rows;
    // 32 MiB row cache followed by four 24 MiB slots. Each contains a
    // 4096x2304 luma plane and a 2048x1152 decimated plane, both signed 16.
    struct Frame {uint64_t pass=0,pinned=0,last=0;int poc=0;const int16_t* ptr=nullptr;};
    Frame frames[4]{};
    // Resident reconstructed planes. In nonhierarchical mode only populate
    // the requested scanlines. Validity follows slot identity and pass.
    struct Span {unsigned begin=0,end=0;};
    Span valid[4][2304]{};
    // Bounded frequency sketch, aged every 512 eligible windows.
    struct Counter {uint64_t pass=0;int poc=0;unsigned uses=0;};
    Counter frequency[128]{};
    unsigned windows=0;
    unsigned heat(int poc) const {
        const auto& f=frequency[unsigned(poc)%128];
        return f.pass==passId&&f.poc==poc?f.uses:0;
    }
    unsigned locate(const Grid& g,unsigned width,unsigned height,int16_t* data,Result& r){
        if(engine.linked||!resident||!engine.wave||!engine.input.local||!g.frame||g.fw>4096||g.fh>2304||g.refPitch<=0)return 0;
        ptrdiff_t off=g.ref-g.frame;
        if(off<0)return 0;
        size_t y=off/g.refPitch,x=off%g.refPitch;
        if(x+width>g.fw||y+height>g.fh)return 0;
        if(dense){
            if(++windows%512==0)for(auto& entry:frequency)entry.uses/=2;
            auto& entry=frequency[unsigned(g.refPOC)%128];
            entry={passId,g.refPOC,heat(g.refPOC)+1};
        }
        int id=-1;
        for(int i=0;i<4;++i){
            auto& f=frames[i];
            if(f.pass==passId&&f.ptr==g.frame&&f.poc==g.refPOC){id=i;break;}
            if(f.pinned==rows.epoch)continue;
            auto rank=[&](const Frame& a){
                return std::make_pair(dense&&a.pass==passId?heat(a.poc):0u,a.last);
            };
            if(id<0||rank(f)<rank(frames[id]))id=i;
        }
        if(id<0)return 0;
        Frame& f=frames[id];
        unsigned base=(16u+12u*id)<<20;
        if(coop::enabled&&!hierarchical){
            if(f.pass!=passId||f.ptr!=g.frame||f.poc!=g.refPOC){
                std::fill_n(valid[id],2304,Span{});
                f.pass=passId;f.ptr=g.frame;f.poc=g.refPOC;
                ++r.uploads;
            }
            const unsigned a=unsigned(x),b=a+width;
            for(unsigned row=unsigned(y);row<y+height;row++){
                auto& v=valid[id][row];
                auto copy=[&](unsigned lo,unsigned hi){
                    if(hi<=lo)return;
                    std::memcpy(data+base+4096*row+lo,g.frame+row*g.refPitch+lo,2*(hi-lo));
                    r.input+=2*(hi-lo);
                };
                if(a>=v.end||b<=v.begin){
                    copy(a,b);v={a,b};
                }else{
                    copy(a,v.begin);copy(v.end,b);
                    r.saved+=2*(std::min(b,v.end)-std::max(a,v.begin));
                    v={std::min(a,v.begin),std::max(b,v.end)};
                }
            }
            f.last=f.pinned=rows.epoch;
            ++r.residentGrids;
            return base+unsigned(y*4096+x);
        }
        if(f.pass!=passId||f.ptr!=g.frame||f.poc!=g.refPOC){
            // Cold references stay on the validated row cache.
            if(dense && (heat(g.refPOC)<96 || (f.pass==passId && heat(g.refPOC)<=heat(f.poc))))return 0;
            for(unsigned j=0;j<g.fh;j++)
                std::memcpy(data+base+4096*j,g.frame+j*g.refPitch,g.fw*2);
            engine.dispatch((g.fw+127)/128,(g.fh+1)/2,1,{base,g.fw,3,0},r.gpu);
            r.input+=size_t(g.fw)*g.fh*2;++r.uploads;
            f.pass=passId;f.ptr=g.frame;f.poc=g.refPOC;
        }
        f.last=f.pinned=rows.epoch;
        ++r.residentGrids;
        return base+unsigned(y*4096+x);
    }
};
std::unique_ptr<Slot> pool[2];
Result submit(Job** jobs,unsigned n,unsigned slot){
    // Each lane exclusively owns a command buffer, device queue, fence and cache.
    Result r;
    auto& gpu=r.gpu;
    if(!pool[slot]){
        pool[slot]=std::make_unique<Slot>();
        gpu.setup=pool[slot]->engine.setupMs;
    }
    auto& engine=pool[slot]->engine;
    field::ReadPlanes lease;
    auto& cache=pool[slot]->rows;
    ++cache.epoch;
    gpu.gpu=engine.name;
    r.timeline=bool(engine.timeline);r.wave=engine.wave;
    r.cached=engine.output.cached;r.local=engine.input.local;
    const auto t=trace::Clock::now();
    auto* meta=static_cast<uint32_t*>(engine.input.ptr);
    auto* data=static_cast<int16_t*>(engine.input.ptr);
    unsigned pos=2*headerWords,base=0,largest=0,coarse=0;
    for(unsigned j=0;j<n;++j){
        if(hierarchical)meta[524288+j]=jobs[j]->g.seed;
        const auto& g=jobs[j]->g;
        const unsigned width=g.w+(g.columns-1)*g.step;
        const unsigned height=g.h+(g.lines-1)*g.step;
        const unsigned rows=g.h>>g.shift;
        const unsigned count=g.columns*g.lines;
        unsigned origin=pos;
        for(unsigned y=0;y<g.h;y+=1u<<g.shift){
            std::memcpy(data+pos,g.org+y*g.srcPitch,g.w*2);pos+=g.w;
        }
        unsigned refs=pos/2;
        unsigned first=0,stride=4096;
        if(engine.borrowed&&!engine.linked&&engine.wave&&g.frame&&g.refPitch>0){
            auto offset=g.ref-g.frame;
            if(offset>=0){
                size_t y=offset/g.refPitch,x=offset%g.refPitch;
                if(x+width<=g.fw&&y+height<=g.fh){
                    unsigned address=lease.acquire(g.refPOC,g.fw,g.fh,g.frame);
                    if(address){
                        first=address+unsigned(y*g.fw+x);stride=g.fw;
                        ++coop::shared;coop::bytes+=uint64_t(width)*height*2;
                        ++r.residentGrids;
                    }
                }
            }
        }
        if(!first)first=pool[slot]->locate(g,width,height,data,r);
        for(unsigned y=0;y<height;y++)
            meta[refs+y]=first?first+y*stride:cache.put(g.ref+y*g.refPitch,width,data,r);
        unsigned table=refs+height;
        std::memcpy(meta+table,g.xb,g.columns*4);
        std::memcpy(meta+table+g.columns,g.yb,g.lines*4);
        std::memcpy(meta+table+g.columns+g.lines,g.price,sizeof(g.price));
        pos=2*(table+g.columns+g.lines+129);
        uint32_t head[12]={count,g.columns,g.step,g.w,rows,first?((first-(16u<<20))/(12u<<20)*12u+16u)<<20:width,origin,refs,g.shift,base,g.precision,table};
        std::memcpy(meta+j*12,head,sizeof(head));
        coarse=std::max(coarse,((g.columns+3)/4)*((g.lines+3)/4));
        largest=std::max(largest,count);base+=count;
    }
    gpu.upload+=trace::elapsed(t);
    unsigned tasks=0;
    if(pool16::capacity&&engine.wave&&!hierarchical){
        for(unsigned j=0;j<n;j++)tasks+=(meta[12*j]+3)/4;
        if(tasks>65535)tasks=0;
        if(tasks){
            unsigned first=0;
            for(unsigned j=0;j<n;j++){
                meta[12*j+5]=first;first+=(meta[12*j]+3)/4;
            }
            pool16::groups+=tasks;
            auto prev=pool16::maxGroups.load();
            while(tasks>prev&&!pool16::maxGroups.compare_exchange_weak(prev,tasks)){}
        }
    }
    const bool pack=(inter||coop::enabled) && engine.wave && !hierarchical && base<=65535;
    if(coop::adaptive)coop::regions+=n;
    if(pack)r.padded=largest*n-base;
    engine.dispatch(largest,n,1,{unsigned(audit)|(tasks?2u:0u),unsigned(hierarchical),0,hierarchical?coarse:0u},gpu,tasks?tasks:pack?base:0u);
    auto read=trace::Clock::now();
    auto* src=static_cast<const uint32_t*>(engine.output.ptr);
    for(unsigned j=0;j<n;++j){
        auto& a=*jobs[j]->answer;
        if(hierarchical)r.pruned+=src[32+j];
        a.index=src[2*j];a.sad=src[2*j+1];
        if(!hierarchical){a.total=src[32+j];if(a.total<a.sad)throw std::runtime_error("TZ cost overflow");}
        if(a.index>=jobs[j]->g.columns*jobs[j]->g.lines)throw std::runtime_error("Invalid TZ winner");
        if(audit)std::memcpy(a.costs.data(),src+48+meta[j*12+9],a.costs.size()*4);
    }
    gpu.download+=trace::elapsed(read);
    gpu.calls++;gpu.blocks+=n;
    engine.calls++;engine.blocks+=n;engine.ms+=trace::elapsed(t);
    r.input+=size_t(pos)*2;if(hierarchical)r.input+=n*4;r.output=n*12+(audit?base*4:0);return r;
}
}
namespace {
bool stopping=false;
std::condition_variable work;
std::vector<std::thread> workers;
void failQueue(){
    stats.failed=true;
    for(auto* j:queue)j->signal();
    queue.clear();
    ready.notify_all();work.notify_all();
}
void runLane(unsigned slot){
    // Each lane owns its Vulkan objects for the duration of the pass.
    try{
        if(multi13::shared15){
            auto device=multi13::acquire();
            if(!device)throw std::runtime_error("Shared device not initialized");
            if(pool[slot]&&pool[slot]->parent!=device)pool[slot].reset();
        }
        if(!pool[slot]){
            pool[slot]=std::make_unique<Slot>();
            std::lock_guard<std::mutex> guard(mu);
            trace::vkdata.setup+=pool[slot]->engine.setupMs;
        }
        if(multi13::shared15)multi13::laneReady=true;
    }catch(const std::exception& ex){
        std::lock_guard<std::mutex> guard(mu);
        std::fprintf(stderr,"TZ init: %s\n",ex.what());failQueue();return;
    }
    std::unique_lock<std::mutex> lk(mu);
    for(;;){
        work.wait(lk,[]{return stopping||stats.failed||!queue.empty();});
        if(stopping||stats.failed)return;
        // Busy collect briefly, never wait for another CTU indefinitely.
        const auto deadline=trace::Clock::now()+std::chrono::microseconds(multi13::shared15?38:coop::enabled?0:dense?165:inter?12:52);
        if(multi13::shared15&&!pool16::capacity&&queue.size()==1)
            work.wait_until(lk,deadline,[]{return stopping||stats.failed||queue.size()>=2;});
        if(stopping||stats.failed)return;
        while(!multi13::shared15&&queue.size()<std::min(dense?6u:4u,batchLimit)&&!queue.empty()&&trace::Clock::now()<deadline){
            lk.unlock();std::this_thread::yield();lk.lock();
        }
        if(queue.empty())continue;
        busy[slot]=true;
        if(busy[1-slot])++stats.parallel;
        Job* group[capacity]{};
        unsigned n=0;
        // Each Y workgroup owns a distinct reference table, bound and result.
        // Adjacent jobs may belong to different pictures or CTUs.
        for(auto it=queue.begin();it!=queue.end() && n<std::min(capacity,batchLimit);){
            frames.insert((*it)->g.poc);
            group[n++]=*it;
            it=queue.erase(it);
        }
        for(unsigned i=1;i<n;i++){
            if(group[i]->g.poc!=group[0]->g.poc || group[i]->g.ctu!=group[0]->g.ctu){
                ++stats.distinctBatches;break;
            }
        }
        if(n>1){++stats.multi;stats.regions+=n;}
        stats.frames=frames.size();
        if(!queue.empty())work.notify_one();
        lk.unlock();
        bool success=true;
        Result amount{};
        try{amount=submit(group,n,slot);}
        catch(const std::exception& e){
            success=false;std::fprintf(stderr,"TZ Vulkan: %s\n",e.what());
        }
        lk.lock();
        if(!success)failQueue();
        auto& v=trace::vkdata;
        auto& d=amount.gpu;
        v.gpu=d.gpu;v.setup+=d.setup;v.upload+=d.upload;v.device+=d.device;
        v.submitWait+=d.submitWait;v.download+=d.download;v.calls+=d.calls;v.blocks+=d.blocks;v.queries+=d.queries;
        stats.uploads+=amount.uploads;stats.residentGrids+=amount.residentGrids;
        stats.paddedSaved+=amount.padded;
        stats.saved+=amount.saved;
        stats.pruned+=amount.pruned;
        stats.timeline=amount.timeline;stats.wave=amount.wave;
        stats.cached=amount.cached;
        stats.local=amount.local;stats.hits+=amount.hits;stats.misses+=amount.misses;
        stats.inputBytes+=amount.input;stats.outputBytes+=amount.output;
        stats.peak=std::max<uint64_t>(n,stats.peak);
        for(unsigned i=0;i<n;i++){
            group[i]->valid=success;group[i]->signal();
            if(success){if(group[i]->g.seed!=UINT32_MAX)stats.guesses+=4;stats.grids++;stats.candidates+=group[i]->g.columns*group[i]->g.lines;}
        }
        busy[slot]=false;ready.notify_all();
    }

}
}
Session::Session(){
    if(!active)return;
    for(auto& lane:pool)if(lane&&(bool(lane->parent)!=multi13::shared15||lane->expanded!=resident||coop::adaptive))lane.reset();
    stopping=false;
    try{for(unsigned i=0;i<slots;++i)workers.emplace_back(runLane,i);}
    catch(...){finish();throw;}
}
void Session::finish(){
    if(workers.empty())return;
    {std::lock_guard<std::mutex> guard(mu);stopping=true;}
    work.notify_all();
    for(auto& w:workers)w.join();
    workers.clear();
    for(auto& lane:pool)if(lane&&lane->engine.borrowed&&!lane->engine.linked)lane.reset();
}
Session::~Session(){finish();}
void shutdown27(){for(auto& lane:pool)lane.reset();}
unsigned currentCTU(){return currentAddress;}
Region::Region(int poc,unsigned address):picture(poc){
    if(!active)return;
    std::lock_guard<std::mutex> lock(budgetMutex);
    currentAddress=address;
    auto& b=pictureBudget[poc];
    if(!b.open++)++activePictures;
    ++stats.planned;
    stats.parallelPictures=std::max<uint64_t>(stats.parallelPictures,activePictures);
    // Leave capacity for following CTUs when only the start of a wave is ready.
    regionTaken=0;
    regionLimit=multi13::shared15?1u:perPicture>=32 && address<4 && b.open<3 ? 4u : 0u;
}
Region::~Region(){
    if(!active)return;
    std::lock_guard<std::mutex> lock(budgetMutex);
    if(!--pictureBudget.at(picture).open)--activePictures;
    regionLimit=0;
}
void reset(){
    activePictures=0;
    for(auto& h:latency){h.sampled=h.completed=h.routedCPU=0;}
    inflight=0;bypass=0;
    ++passId;pictureBudget.clear();
    frames.clear();stats={};accepted=0;for(auto& i:distribution)i=0;
}
Stats snapshot(){
    Stats s=stats;s.bypass=bypass.load();
    for(size_t i=0;i<s.histogram.size();i++)s.histogram[i]=distribution[i].load();
    return s;
}
void sample(unsigned kind,bool better,bool correct){
    std::lock_guard<std::mutex> lk(mu);
    ++stats.probes[kind];stats.better[kind]+=better;stats.correct[kind]+=better&&correct;
}
void predicted(bool used){
    std::lock_guard<std::mutex> lk(mu);
    if(used)++stats.usedAhead;else ++stats.ahead;
}
void checked(unsigned n,unsigned wrong){
    std::lock_guard<std::mutex> lk(mu);
    stats.audited+=n;stats.mismatch+=wrong;
}
bool fiberPicture(int poc){
    return multi13::laneReady.load()&&(pool16::stress||audit||poc%8==0);
}
bool chooseDevice(unsigned bucket,int poc){
    if(pool16::capacity){
        if(!pool16::attached())return false;
        if(audit||pool16::stress)return true;
        // Admit probes even after saturation. Avoid issuing a new request
        // when parking it could exhaust the independent context pool.
        if(pool16::outstanding.load()*4>=pool16::capacity*3)return false;
        if(poc%32==0)return true;
        if(bucket<2)return false;
    }
    auto& h=latency[bucket];
    const auto cpu=h.cpu.load(std::memory_order_relaxed);
    const auto gpu=h.gpu.load(std::memory_order_relaxed);
    // Retain periodic paired bursts so changes to clock rates and load
    // can reverse a prior CPU preference.
    if(!audit&&cpu&&h.completed.load()>=8&&gpu>cpu*(pool16::capacity?std::max(1u,pool16::capacity/2):1u)&&poc%32!=0){
        ++h.routedCPU;
        return false;
    }
    return true;
}
bool eligible(unsigned count,int poc){
    if(!dense||trace::active||audit)++distribution[count<128?0:count<256?1:count<512?2:count<1024?3:count<2048?4:5];
    if(multi13::shared15&&!multi13::laneReady.load())return false;
    if(pool16::capacity&&!pool16::attached())return false;
    if(count<threshold || count>32768 || (limit&&accepted.load(std::memory_order_relaxed)>=limit))return false;
    // Keep other VVenC workers productive while the GPU consumes a batch.
    if(!audit && inflight.load(std::memory_order_relaxed)>=slots*std::min(8u,batchLimit)){
        ++bypass;return false;
    }
    if(perPicture){
        // A fixed whole-file budget would be spent on the first inter picture.
        thread_local uint64_t lastPass=0;
        thread_local int exhausted=0;
        if(lastPass==passId && exhausted==poc)return false;
        std::lock_guard<std::mutex> lock(budgetMutex);
        auto& b=pictureBudget[poc];
        const unsigned quota=pool16::capacity&&(pool16::stress||audit)?128u:multi13::autonomous?multi13::quota.load(std::memory_order_relaxed):perPicture;
        if(b.used>=(coop::adaptive?coop::control[0].limit.load():quota)){lastPass=passId;exhausted=poc;return false;}
        // Keep the first scan. In dense pictures let SIMD start the wavefront,
        // then favour large scans once several independent CTUs are available.
        ++b.seen;
        if(count>=1024)++b.large;
        if(multi13::shared15&&b.open<2&&b.seen<96)return false;
        // Prefer bursts once the CTU wavefront is populated. Avoid isolated
        // requests at picture start unless the caller requests a small sample.
        if(dense && perPicture>=16 && b.seen<=128)return false;
        if(!dense && perPicture>=32 && b.used && b.large){
            if(b.seen<=256)return false;
            if(b.large>=32 && count<1024 && b.seen<=1024)return false;
        }
        if(regionLimit&&regionTaken>=regionLimit)return false;
        if(!regionTaken++)++stats.regional;
        ++b.used;
    }
    return !limit||accepted.fetch_add(1)<limit;
}
bool Request::launch(){
    auto& out=*answer;
    const unsigned count=g.columns*g.lines;
    if( g.w>128 || g.h>128 || g.shift>1 ||
       g.w%2 || g.h%(1u<<g.shift) || g.w+(g.columns-1)*g.step>768 ||
       g.h+(g.lines-1)*g.step>768)return false;
    if(audit)out.costs.resize(count);
    std::unique_lock<std::mutex> lk(mu);
    if(stats.failed)return false;
    if(pool16::attached()){host=coop::local.pool;notify=coop::local.notify;}
    queue.push_back(this);
    pending=true;++inflight;
    work.notify_one();
    return true;
}
Request::~Request(){if(pending)consume();}
bool Request::consume(){
    if(!pending)return valid;
    auto start=trace::Clock::now();
    std::unique_lock<std::mutex> lk(mu);
    // Suspend the current TZ continuation on its stack. While the GPU
    // owns the request, run dependency-ready filters only, never EncCu.
    const bool parked=coop::sync15&&!done;
    if(parked)++coop::suspended;
    if(parked&&pool16::attached()){
        const auto addr=currentAddress,cap=regionLimit,used=regionTaken;
        lk.unlock();
        pool16::suspend(fence);
        currentAddress=addr;regionLimit=cap;regionTaken=used;
        lk.lock();
    }else if(coop::enabled||parked){
        for(unsigned i=0;i<24&&!done;i++){
            lk.unlock();
            bool useful=coop::help(false);
            lk.lock();
            if(!useful)break;
        }
        if(!done)++coop::tzPark;
    }
    auto blocked=trace::Clock::now();
    ready.wait(lk,[&]{return done;});
    if(parked){
        ++coop::resumed;
        coop::blockedNs+=uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(trace::Clock::now()-blocked).count());
    }
    pending=false;--inflight;
    if(coop::adaptive)coop::control[0].latency(std::chrono::duration_cast<std::chrono::nanoseconds>(trace::Clock::now()-start).count());
    const double waited=trace::elapsed(start);
    stats.waitedMs+=waited;
    if(multi13::shared15&&!audit){
        auto& h=latency[band(uint64_t(g.columns)*g.lines*g.w*(g.h>>g.shift))];
        History::update(h.gpu,uint64_t(waited*1000000));
        ++h.completed;
    }
    if(multi13::autonomous){
        // This section runs under mu. Use windows to avoid responding to
        // single scheduler outliers or the first pipeline creation.
        static uint64_t epoch=0;
        static unsigned samples=0;
        static double window=0;
        if(epoch!=passId){epoch=passId;window=0;samples=0;}
        else{
            window+=waited;
            if(++samples==16){
                unsigned q=multi13::quota.load();
                if(window>16*0.25)q=std::max(1u,q/2);
                else if(window<16*0.09)q=std::min(8u,q*2);
                if(q!=multi13::quota.load())++multi13::adjustments;
                multi13::quota=q;samples=0;window=0;
            }
        }
    }
    return valid;
}
}
