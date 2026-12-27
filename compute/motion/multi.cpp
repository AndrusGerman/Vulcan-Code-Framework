#include "multi.hpp"
#include "slot28.hpp"
#include "rd30.hpp"
#include "rd18.hpp"
#include "regional.hpp"
#include "gpu.hpp"
#include <thread>
#include <deque>
#include <condition_variable>
#include <memory>
#include <unordered_set>
namespace slot28 {
static std::mutex lock;
static std::deque<std::weak_ptr<Ticket>> pending;
void reset(){
    std::lock_guard<std::mutex> guard(lock);
    pending.clear();offered=ran=expired=bypassed=0;draining=false;
}
std::shared_ptr<Ticket> offer(std::function<void()> work){
    auto t=std::make_shared<Ticket>();t->work=std::move(work);
    std::lock_guard<std::mutex> guard(lock);
    while(!pending.empty()&&pending.front().expired())pending.pop_front();
    if(draining||pending.size()>=limit29.load()){++bypassed;return {};}
    pending.emplace_back(t);++offered;return t;
}
void afterSource(){
    while(!draining.load()){
        std::shared_ptr<Ticket> t;
        {
            std::lock_guard<std::mutex> guard(lock);
            if(pending.empty())return;
            t=pending.front().lock();pending.pop_front();
        }
        if(t&&t->claim())return;
    }
}
}
namespace multi13 {
static trace::Vulkan telemetry;
namespace {
constexpr int widths[]={16,32,64,32,16},heights[]={16,32,64,16,32};
struct Frame {
    int poc,w,h;
    std::vector<int16_t> data;
    Frame(int p,Plane f):poc(p),w(f.w),h(f.h),data(w*h){
        for(int y=0;y<h;y++)std::memcpy(data.data()+y*w,f.buf+y*f.pitch,2*w);
    }
};
using Image=std::shared_ptr<const Frame>;
struct Job {Image org;std::vector<Image> refs;};
struct Result {uint32_t xy,score;};
struct Map {
    int poc,w,h,n;
    unsigned quiet=0;
    int refs[8]{};
    unsigned offsets[6]{};
    std::vector<Result> data;
    std::vector<uint16_t> hints;
};
struct Entry {std::atomic<int> owner{-1};std::shared_ptr<Map> map;};
Entry entries[64];
// Separate source-frame hints from reference-validated reconstructed maps.
std::shared_ptr<Map> plans[128];
Image prior;
uint64_t generation=0;
std::mutex mu;
std::condition_variable ready,progress18;
int submitted18=-1,published18=-1;
bool aborted18=false;
// Only wait for a pair already accepted by the producer. A final unpaired
// picture or unsupported geometry has no job and must never wait.
std::shared_ptr<Map> plan18(int id){
    auto& slot=plans[(unsigned(id)/2)%128];
    auto p=std::atomic_load(&slot);
    if(!rd18::enabled || (p&&p->poc==id))return p;
    std::unique_lock<std::mutex> lk(mu);
    if(id>submitted18)return {};
    const bool time=rd30::measure&&published18<id;
    auto start=time?rd30::Clock::now():rd30::Clock::time_point{};
    progress18.wait(lk,[id]{return aborted18||published18>=id;});
    if(time){++rd30::planWaits;rd30::planNs+=rd30::ns(start,rd30::Clock::now());}
    return std::atomic_load(&slot);
}
std::deque<Job> queue;
std::thread worker;
bool stop=false,initialized=false;
size_t pixels=0;
std::atomic<unsigned> limit{4};
std::deque<Image> recent;
struct Cache {
    struct Slot {int poc=-1,w=0,h=0;unsigned last=0,uses=0;};
    Slot slots[32];
    unsigned live=0;
    std::unordered_set<int> seen;
    uint64_t reloadMark=0;
    void adapt(motionvk::Engine& e){
        if(!autonomous||!stats.batches||stats.batches%16)return;
        uint64_t free=e.availableNow();
        stats.minBudget=std::min(stats.minBudget,free);++stats.checks;
        unsigned n=e.cacheSlots,next=n;
        const auto reloads=stats.reloads-reloadMark;reloadMark=stats.reloads;
        if(free<(512ull<<20)&&n>4)next=n>16?16:n>8?8:4;
        else if(live==n&&reloads>=2&&n<(profile?profile:32u)){
            next=std::min(profile?profile:32u,n>=16?32u:n>=8?16u:8u);
            if(free<2ull*(256+pixels*3*(next+1))+(512ull<<20)){++stats.denied;return;}
        }
        if(next==n)return;
        if(!e.resizeCache(next,pixels*3)){++stats.denied;return;}
        if(next<n){
            ++stats.shrinks;
            for(unsigned s=next;s<n;s++)if(slots[s].poc>=0){slots[s]=Slot{};--live;++stats.evicted;}
        }else ++stats.grows;
        limit=stats.slots=next;
        stats.high=std::max(next,stats.high);
        stats.allocated=e.storageBytes;
        stats.peakBytes=std::max(stats.peakBytes,e.storageBytes);
    }
    void prepare(motionvk::Engine& e,const Job& j,Map& m){
        uint32_t head[64]{};
        auto dest=static_cast<uint32_t*>(e.input.ptr);
        const auto planeBytes=j.org->data.size()*2;
        head[0]=uint32_t(pixels*3/4);
        head[1]=m.offsets[5];head[3]=balance?3u:sprint?2u:rapid?1u:0u;
        head[52]=policy26;
        head[31]=quant17;head[32]=m.offsets[5]*m.n;
        head[36]=head[32]*(audit17?2:1);
        head[34]=head[36]+(rd18::enabled?2u*m.offsets[5]:0u);
        if(rd18::enabled){
            constexpr unsigned scale[]={26214,23302,20560,18396,16384,14564};
            constexpr unsigned inv[]={40,45,51,57,64,72};
            head[37]=rd18::qp/6;head[38]=scale[rd18::qp%6];head[39]=inv[rd18::qp%6];
        }
        for(int i=0;i<6;i++)head[24+i]=m.offsets[i];
        auto* original=e.stageInput.ptr?static_cast<uint32_t*>(e.stageInput.ptr):dest+64;
        size_t written=planeBytes;
        stats.original+=planeBytes;
        if(autonomous){
            const auto& src=j.org->data;
            uint32_t bits=0;
            size_t i=0;
            for(;i+2<src.size();i+=3){
                uint32_t x=uint16_t(src[i]),y=uint16_t(src[i+1]),z=uint16_t(src[i+2]);
                bits|=x|y|z;original[i/3]=x|(y<<10)|(z<<20);
            }
            if(i<src.size()){
                uint32_t x=uint16_t(src[i]),y=i+1<src.size()?uint16_t(src[i+1]):0;
                bits|=x|y;original[i/3]=x|(y<<10);
            }
            if(bits<1024){head[2]=1;written=4*((src.size()+2)/3);}
        }
        if(!head[2])std::memcpy(original,j.org->data.data(),planeBytes);
        if(e.stageInput.ptr){e.stageOriginal(written);++stats.transfers;}
        stats.packed+=written;
        stats.bytes+=written+sizeof(head);
        bool pinned[32]{};
        unsigned ids[8]{};
        for(int i=0;i<m.n;i++){
            ids[i]=32;
            for(unsigned s=0;s<e.cacheSlots;s++)
                if(slots[s].poc==m.refs[i]&&slots[s].w==m.w&&slots[s].h==m.h){
                    pinned[s]=true;ids[i]=s;break;
                }
        }
        for(int i=0;i<m.n;i++){
            auto id=ids[i];
            if(id==32){
                uint64_t best=~uint64_t(0);
                for(unsigned s=0;s<e.cacheSlots;s++)if(!pinned[s]){
                    auto& v=slots[s];
                    // The look-back reference is read once more and then expires.
                    // Refreshing it on that final use evicts the next reference.
                    const uint64_t score=v.poc<0?0:balance?1ull+v.poc:
                        1ull+v.last+std::min(3u,v.uses/3);
                    if(score<best){best=score;id=s;}
                }
                if(id>=e.cacheSlots)throw std::runtime_error("cache capacity");
                pinned[id]=true;
                if(slots[id].poc>=0)++stats.evicted;else ++live;
                stats.live=std::max(stats.live,live);
                if(!seen.insert(m.refs[i]).second)++stats.reloads;
                slots[id]={m.refs[i],m.w,m.h,0,0};
                std::memcpy(dest+64+(id+1)*head[0],j.refs[i]->data.data(),planeBytes);
                ++stats.uploads;stats.bytes+=planeBytes;
                head[12+i]=1;
            }else ++stats.reuse;
            slots[id].last=unsigned(stats.batches);++slots[id].uses;
            head[4+i]=id+1;
        }
        std::memcpy(dest,head,sizeof(head));
        stats.occupied=std::max<uint64_t>(stats.occupied,(live+1)*j.org->data.size()*3);
    }
};
#include "check17.hpp"
#include "check18.hpp"
bool verify(const Job& j,const Map& m,int r,unsigned id,Result out){
    int shape=0;
    while(shape<4&&id>=m.offsets[shape+1])++shape;
    int w=widths[shape],h=heights[shape],pitch=m.w;
    int i=int(id-m.offsets[shape]),x=i%(pitch/w)*w,y=i/(pitch/w)*h;
    const auto* org=j.org->data.data()+y*pitch+x;
    const auto* ref=j.refs[r]->data.data()+y*pitch+x;
    int dx=0,dy=0;
    for(int pass=0;pass<3;pass++){
        int side=pass==2?3:5,d=pass==0?8:pass==1?2:1,bx=dx,by=dy;
        unsigned best=~0u;
        for(int k=0;k<side*side;k++){
            int u=dx+(k%side-side/2)*d,v=dy+(k/side-side/2)*d;
            if(x+u<0||y+v<0||x+u+w>m.w||y+v+h>m.h)continue;
            unsigned sad=0;
            int n=pass?8:4;
            for(int a=0;a<h;a+=h/n)for(int b=0;b<w;b+=w/n){
                int aa=a*pitch+b,bb=aa+v*pitch+u;
                int diff=org[aa]-ref[bb];
                if(!pass)diff+=org[aa+1]+org[aa+pitch]+org[aa+pitch+1]-ref[bb+1]-ref[bb+pitch]-ref[bb+pitch+1];
                if(autonomous&&!pass){
                    auto detail=[&](const int16_t* p){return p[0]+p[pitch]-p[1]-p[pitch+1];};
                    sad+=std::abs(detail(org+aa)-detail(ref+bb))/2;
                }
                sad+=std::abs(diff);
            }
            if(sad<best){best=sad;bx=u;by=v;}
        }
        dx=bx;dy=by;
    }
    unsigned s=0;
    for(int a=0;a<h;a+=2)for(int b=0;b<w;b++)
        s+=std::abs(org[a*pitch+b]-ref[(a+dy)*pitch+b+dx]);
    return out.xy==unsigned(dx+32+64*(dy+32))&&out.score==s;
}
// The caller owns the job until retirement. Only this producer mutates the cache.
auto startMap30(motionvk::Engine& engine,Cache& cache,Job& j){
    auto m=std::make_shared<Map>();
    m->poc=j.org->poc;m->w=j.org->w;m->h=j.org->h;
    m->n=std::min<int>(engine.cacheSlots,int(j.refs.size()));
    for(int i=0;i<m->n;i++)m->refs[i]=j.refs[i]->poc;
    for(int i=0;i<5;i++)m->offsets[i+1]=m->offsets[i]+(m->w/widths[i])*(m->h/heights[i]);
    if(balance)for(int i=2;i<=5;i++)m->offsets[i]=m->offsets[1];
    const unsigned n=m->offsets[5],total=n*m->n;
    const unsigned rdOffset=total*(audit17?2:1);
    const unsigned packedOffset=rdOffset+(rd18::enabled?2*n:0);
    if((balance?packedOffset+(n+3)/4:total)*sizeof(Result)>engine.OUT)throw std::runtime_error("map capacity");
    if(balance)m->hints.resize(n);
    else m->data.resize(total);
    auto& v=telemetry;
    auto start=trace::Clock::now();
    if(!engine.separate30)cache.adapt(engine);
    cache.prepare(engine,j,*m);
    v.upload+=trace::elapsed(start);
    engine.dispatch(balance?(n+255)/256:256,balance?1:(n+255)/256,m->n,{unsigned(m->w),unsigned(m->h),rd18::enabled?65529u:autonomous?65530u:65531u,0},v);
    return [&engine,&j,&v,m,n,total,rdOffset,packedOffset,start]{
    engine.complete30(v);
    auto read=trace::Clock::now();
    if(sprint&&m->offsets[1]){
        const auto votes=static_cast<const uint32_t*>(engine.input.ptr)[30];
        if(votes>m->offsets[1])throw std::runtime_error("Invalid motion histogram");
        m->quiet=100u*votes/m->offsets[1];
    }
    if(!balance)std::memcpy(m->data.data(),engine.output.ptr,total*sizeof(Result));
    if(balance){
        stats.trials+=4ull*total-static_cast<const uint32_t*>(engine.input.ptr)[33];
        const auto* results=static_cast<const Result*>(engine.output.ptr);
        std::vector<Result> snapshot18;
        if(rd18::enabled && audit17){
            // Take one contiguous snapshot rather than millions of uncached PCIe reads.
            snapshot18.resize(packedOffset+(n+3)/4);
            std::memcpy(snapshot18.data(),results,snapshot18.size()*sizeof(Result));
            results=snapshot18.data();
        }
        const auto veto=static_cast<const uint32_t*>(engine.input.ptr)[35];
        protectedBlocks+=veto;
        if(rd18::enabled){
            auto& rd=rd18::totals;
            const auto* head=static_cast<const uint32_t*>(engine.input.ptr);
            unsigned count=0;
            for(int k=0;k<4;++k){rd.choices[k]+=head[40+k];count+=head[40+k];}
            if(count!=n||head[44]>n)throw std::runtime_error("RD18 histogram");
            if(policy26){
                unsigned sum=0;
                for(int k=0;k<9;k++){unsigned v=head[(k<5?46:48)+k];directions26[k]+=v;sum+=v;}
                complex27+=head[57];
                if(sum!=n||head[45]>n||head[51]>n)throw std::runtime_error("RD26 histogram");
                alternatives26+=head[45];confident26+=head[51];
            }
            rd.changed+=head[44];rd.grids+=n;++rd.frames;
            rd.peak=std::max<uint64_t>(rd.peak,n);
        }
        std::memcpy(m->hints.data(),results+packedOffset,n*sizeof(uint16_t));
        stats.mapBytes+=n*sizeof(uint16_t);
        if(audit17){
            unsigned count=0,changes=0;
            unsigned counts18[4]{};
            for(unsigned i=0;i<n;i++){
                unsigned w=results[i].xy,level=w>>16;
                if(m->n>1&&level>=3&&(results[n+i].xy>>16)==0){level=1;++count;}
                if(rd18::enabled){
                    auto& rd=rd18::totals;
                    const auto* p=results+rdOffset+2*i;
                    unsigned mode=oracle18::winner(p),before=level;
                    ++counts18[mode];
                    if(mode && level>=3)level=2;
                    if(!mode && level==2 && results[i].score<=2304 &&
                       (m->n==1 || (results[n+i].xy>>16)>=2))level=3;
                    if(policy26>=5 && (results[i].score>3072 || (mode && results[i].score>768) ||
                       ((w&0xf000u)&&results[i].score>1536)))level=0;
                    if(policy26&&!mode&&level>=3&&p[0].xy<=16384)level=p[0].xy<=4096?(policy26>=4&&!(w&0xf000u)?7:6):5;
                    changes+=(level!=before);
                    if(level!=before)level|=8u;
                    // Full scalar reconstruction for every block during audit.
                    rd.checks+=4;
                    if(!(policy26?oracle18::check26(j,i,w,results[i].score,p):oracle18::check(j,i,w,p))){++rd.errors;++stats.errors;}
                }
                if(m->hints[i]!=((w&4095u)|(level<<12)))++stats.errors;
            }
            if(count!=veto)++stats.errors;
            if(rd18::enabled){
                const auto* head=static_cast<const uint32_t*>(engine.input.ptr);
                for(int k=0;k<4;k++)if(counts18[k]!=head[40+k])++stats.errors;
                if(changes!=head[44])++stats.errors;
            }
            for(int r=0;r<m->n;r++)for(unsigned i=0;i<n;i+=127){
                ++stats.checked;
                if(!check17(j,r,i,results[r*n+i],results[total+r*n+i]))++stats.errors;
            }
        }
    }else if(autonomous)for(auto& r:m->data){
        stats.reusedSads+=r.score>>24;
        r.score&=0x00ffffff;
    }
    v.download+=trace::elapsed(read);engine.ms+=trace::elapsed(start);
    ++engine.calls;engine.blocks+=total;
    ++v.calls;v.blocks+=total;
    ++stats.batches;stats.refs+=m->n;stats.peak=std::max<uint64_t>(stats.peak,m->n);
    stats.grids+=total;
    if(total>peakWork.load())peakWork=total;
    if(audit)for(int r=0;r<m->n;r++)for(unsigned i=0;i<n;i++){
        if(i%127!=0&&i+1!=n)continue;
        ++stats.checked;
        if(!verify(j,*m,r,i,m->data[r*n+i]))++stats.errors;
    }
    return m;
    };
}
std::shared_ptr<motionvk::Engine> owner;
void loop(){
    try{
        static const uint32_t code[]=
#include "multi.inc"
        ;
        static const uint32_t code18[]=
#include "multi18.inc"
        ;
        static const uint32_t code26[]=
#include "multi26.inc"
        ;
        static bool previousShare=false,lastRD=false,last26=false;
        static size_t previous=0;
        static unsigned lastProfile=0;
        static bool lastAuto=false;
        bool cold=last26!=bool(policy26)||(owner && bool(owner->lane20)!=bank20)||lastRD!=rd18::enabled||previousShare!=shared15||!owner||previous!=pixels||lastProfile!=profile||lastAuto!=autonomous;
        if(cold){
            owner.reset();
            owner=std::make_shared<motionvk::Engine>(false,policy26?code26:rd18::enabled?code18:code,policy26?sizeof(code26):rd18::enabled?sizeof(code18):sizeof(code),false,false,nullptr,0,nullptr,pixels*3,profile,shared15,rd18::enabled,false,bank20?1u:0u);
            last26=bool(policy26);lastRD=rd18::enabled;
            previousShare=shared15;
            previous=pixels;lastProfile=profile;lastAuto=autonomous;
        }
        auto& e=*owner;
        if(rd18::enabled)rd18::totals.local=e.output.local;
        queueCount=e.queues;warm=!cold;
        stats.slots=e.cacheSlots;stats.heap=e.heapBytes;stats.budget=e.budgetBytes;
        stats.usage=e.usageBytes;stats.allocated=e.storageBytes;stats.local=e.input.local;
        stats.initial=stats.high=e.cacheSlots;stats.minBudget=e.availableNow();
        stats.peakBytes=e.storageBytes;
        limit=e.cacheSlots;
        telemetry.gpu=e.name;telemetry.setup=cold?e.setupMs:0;
        {std::lock_guard<std::mutex> lock(mu);initialized=true;}
        ready.notify_all();
        Cache cache,secondCache;
        std::unique_ptr<motionvk::Engine> peer;
        e.separate30=false;
        if(rd30::enabled&&e.queues>=2&&rd18::enabled&&balance&&rapid&&
           e.availableNow()>e.storageBytes*2+(512ull<<20)&&!std::getenv("VVC_SINGLE30")){
            try{
                peer=std::make_unique<motionvk::Engine>(false,code26,sizeof(code26),false,false,nullptr,0,
                     &e,pixels*3,e.cacheSlots,true,true,false,0);
                if(peer->queue==e.queue||peer->queueLock!=&e.secondarySubmit||peer->cacheSlots<2)
                    throw std::runtime_error("RD30 queue unavailable");
                e.separate30=peer->separate30=true;
                rd30::peerBytes=peer->storageBytes+peer->OUT;
            }catch(const vk::OutOfDeviceMemoryError&){peer.reset();}
        }
        int64_t previousGain=0;
        double previousUpload=0;
        for(;;){
            std::unique_lock<std::mutex> lock(mu);
            ready.wait(lock,[]{return stop||!queue.empty();});
            if(queue.empty())break;
            auto job=std::move(queue.front());queue.pop_front();lock.unlock();
            if(rd18::enabled)progress18.notify_all();
            if(peer){
                // Keep reference locality by assigning alternating source pairs to
                // stable lanes. Take a second job only when already available.
                const bool odd=(job.org->poc&2)!=0;
                auto& first=odd?*peer:e;
                auto& second=odd?e:*peer;
                auto finish=startMap30(first,odd?secondCache:cache,job);
                if(odd)++rd30::peerJobs;
                Job next;
                {
                    std::lock_guard<std::mutex> q(mu);
                    if(!queue.empty()&&((queue.front().org->poc^job.org->poc)&2)){
                        next=std::move(queue.front());queue.pop_front();
                    }
                }
                auto publish=[](const std::shared_ptr<Map>& map){
                    if(stats.errors)throw std::runtime_error("RD30 source validation");
                    std::atomic_store(&plans[(unsigned(map->poc)/2)%128],map);
                    {std::lock_guard<std::mutex> guard(mu);published18=map->poc;}
                    progress18.notify_all();
                    if(!slot28::draining)slot28::afterSource();
                };
                if(next.org){
                    progress18.notify_all();
                    auto finishNext=startMap30(second,odd?cache:secondCache,next);
                    if(!odd)++rd30::peerJobs;
                    ++rd30::pairs;
                    if(first.busy30()&&second.busy30())++rd30::dualPending;
                    publish(finish());publish(finishNext());
                }else publish(finish());
                continue;
            }
            auto m=startMap30(e,cache,job)();
            if(stats.errors)throw std::runtime_error("GPU map validation");
            if(rapid){
                std::atomic_store(&plans[(unsigned(m->poc)/2)%128],m);
                if(rd18::enabled){
                    {std::lock_guard<std::mutex> sync(mu);published18=m->poc;}
                    progress18.notify_all();
                    if(!slot28::draining)slot28::afterSource();
                }
                continue;
            }
            if(shared15&&!audit&&stats.batches%16==0){
                // Compare paired scan savings with host work, excluding the GPU wait.
                const int64_t gain=regional::plain.load()-regional::seeded.load();
                const double host=telemetry.upload+telemetry.download;
                const unsigned old=mapInterval.load();
                const bool wins=double(gain-previousGain)*64.0>(host-previousUpload)*1e6;
                const unsigned next=wins?std::max(1u,old/2):std::min(8u,old*2);
                if(next!=old){mapInterval=next;++mapChanges;}
                previousGain=gain;previousUpload=host;
            }
            auto& entry=entries[unsigned(m->poc)%64];
            std::atomic_store(&entry.map,std::move(m));
        }
    }catch(const std::exception& ex){
        stats.failed=true;
        {std::lock_guard<std::mutex> lock(mu);initialized=true;aborted18=true;}
        progress18.notify_all();
        ready.notify_all();
        std::fprintf(stderr,"[multi] %s\n",ex.what());
    }
}
}
void shutdown27(){owner.reset();}
std::shared_ptr<motionvk::Engine> acquire(){
    std::unique_lock<std::mutex> lock(mu);
    ready.wait(lock,[]{return initialized;});
    return owner;
}
Session::Session(bool on,bool verifyMode,unsigned policy,int w,int h){
    active=on;audit=on&&verifyMode;profile=policy;
    if(!on)return;
    pixels=size_t((w+127)/128*128)*((h+127)/128*128);
    submitted18=published18=-1;aborted18=false;
    stats={};telemetry={};stop=initialized=false;limit=4;
    protectedBlocks=protectedSearch=protectedRD=0;
    ++generation;alfFrames=saoFrames=observedFrames=0;singleRD=skipPass=reducedME=0;seeds=intraSkips=0;shortcut=reuseMerge=prunedSplits=peakWork=0;
    mapInterval=1;bypassedMaps=0;mapChanges=0;
    for(auto& e:entries)e.owner=-1;
    for(auto& d:demand)d=0;
    for(auto& c:hits)c=0;
    late=missing=drops=saved=exact=queries=0;
    worker=std::thread(loop);
    if(audit||rapid){
        std::unique_lock<std::mutex> lock(mu);
        ready.wait(lock,[]{return initialized;});
    }
}
void mergeTelemetry(){
    auto& v=trace::vkdata;
    const auto& d=telemetry;
    v.calls+=stats.grows+stats.shrinks+stats.transfers;
    v.gpu=d.gpu;v.setup+=d.setup;v.upload+=d.upload;v.device+=d.device;
    v.submitWait+=d.submitWait;v.download+=d.download;v.calls+=d.calls;v.blocks+=d.blocks;v.queries+=d.queries;
}
void Session::finish(){
    if(!worker.joinable())return;
    {std::lock_guard<std::mutex> lock(mu);stop=true;}
    ready.notify_one();worker.join();
    queue.clear();recent.clear();prior.reset();
    for(auto& plan:plans)plan.reset();
    for(auto& e:entries)e.map.reset();
}
// The decoder provides independent frame pairs far ahead of the WPP frontier.
// Legacy hints are speculative. RD18 preserves accepted frame pairs.
void ahead(int poc,Plane org){
    if(!rapid||org.w<16||org.h<16||org.w>4096||org.h>2304||
        (org.w|org.h)&1||size_t(org.w)*org.h>pixels)return;
    if(!(poc&1)){prior=std::make_shared<Frame>(poc,org);return;}
    if(!prior||prior->poc!=poc-1||prior->w!=org.w||prior->h!=org.h)return;
    Job j{std::make_shared<Frame>(poc,org),{prior}};
    if(balance){
        if(!recent.empty()&&recent.back()->w==org.w&&recent.back()->h==org.h)
            j.refs.push_back(recent.back());
        recent.push_front(prior);
        while(recent.size()>std::min(12u,limit.load()-1))recent.pop_back();
    }
    prior.reset();
    {
        std::unique_lock<std::mutex> lock(mu);
        if(rd18::enabled){
            progress18.wait(lock,[]{return aborted18||queue.size()<24u;});
            if(aborted18)return;
            submitted18=poc;
        }else if(queue.size()>=(balance?24u:12u)){++drops;return;}
        queue.push_back(std::move(j));
        queued27=std::max<uint64_t>(queued27,queue.size());
    }
    ready.notify_one();
}
unsigned quietShare(int poc){
    if(!sprint||poc<0)return 0;
    auto m=plan18(poc|1);
    if(!m||m->poc!=(poc|1))return 0;
    ++observedFrames;
    return m->quiet;
}
void bind30(int poc){
    // Pin the immutable map before mode selection, once per CTU.
    thread_local std::shared_ptr<Map> view;
    thread_local uint64_t version=0;
    if(version!=generation||!view||view->poc!=(poc|1)){
        view=plan18(poc|1);version=generation;
    }
    if(!view||view->poc!=(poc|1)||view->hints.empty())return;
    auto& s=rd30::scratch;
    s.decisions=view->hints.data();s.poc=poc;s.pitch=view->w/16;s.rows=view->h/16;
}
unsigned action(int poc,int x,int y,int w,int h,int* vx,int* vy){
    if(!rapid||poc<0||x<0||y<0)return 0;
    if(rd30::enabled){
        auto& s=rd30::scratch;
        if(s.poc==poc&&s.decisions){
            const int col=(x+w/2)>>4,row=(y+h/2)>>4;
            if(col>=s.pitch||row>=s.rows)return 0;
            const int tile=row*s.pitch+col;
            if(s.prev==tile)++s.repeated;
            else {s.prev=tile;s.packed=s.decisions[tile];}
            ++s.visits;
            if(vx&&vy){*vx=int(s.packed&63)-32;*vy=int((s.packed>>6)&63)-32;}
            if(s.packed&0x8000u)++::subpel172::local().rdVisits;
            return (s.packed>>12)&7u;
        }
    }
    thread_local uint64_t gen=0;
    thread_local std::shared_ptr<Map> cached;
    int id=poc|1;
    if(gen!=generation||!cached||cached->poc!=id){
        gen=generation;
        cached=plan18(id);
        if(!cached||cached->poc!=id)return 0;
    }
    auto& m=*cached;
    if(balance){
        const int col=(x+w/2)>>4,row=(y+h/2)>>4,pitch=m.w>>4;
        if(col>=pitch||row>=(m.h>>4))return 0;
        unsigned packed=m.hints[row*pitch+col];
        if(vx&&vy){*vx=int(packed&63)-32;*vy=int((packed>>6)&63)-32;}
        if(packed&0x8000u)++::subpel172::local().rdVisits;
        return (packed>>12)&7u;
    }
    int shape=w>=64&&h>=64?2:w>=32&&h>=32?1:w>=32?3:h>=32?4:0;
    int bw=widths[shape],bh=heights[shape];
    int col=(x+w/2)/bw,row=(y+h/2)/bh;
    if(col>=m.w/bw||row>=m.h/bh)return 0;
    const auto word=m.data[m.offsets[shape]+row*(m.w/bw)+col].xy;
    if(vx&&vy){*vx=int(word&63)-32;*vy=int((word>>6)&63)-32;}
    return word>>16;
}
bool claim(int poc){
    if(rapid)return false;
    if(poc<0)return false;
    auto& owner=entries[unsigned(poc)%64].owner;
    int old=owner.load();
    if(old>=poc||!owner.compare_exchange_strong(old,poc))return false;
    if(shared15&&unsigned(poc)%mapInterval.load()!=0){++bypassedMaps;return false;}
    return true;
}
void schedule(int poc,Plane org,Ref* refs,int n){
    if(!n){entries[unsigned(poc)%64].owner=-1;return;}
    if(!org.buf||org.pitch<org.w||org.w<16||org.h<16||org.w>4096||org.h>2304||
        (org.w|org.h)&1||size_t(org.w)*org.h>pixels){++drops;return;}
    try{
        // Freeze scores before sorting. Concurrent queries update demand.
        uint64_t score[32]{};
        int order[32]{};
        for(int i=0;i<n;i++){
            int d=refs[i].poc-poc;
            score[i]=(demand[bucket(d)].load(std::memory_order_relaxed)+128)/(1+std::abs(d)/4);
            order[i]=i;
        }
        std::stable_sort(order,order+n,[&](int a,int b){return score[a]>score[b];});
        const unsigned cap=limit.load();
        n=std::min(n,int(std::min(4u,cap)));
        while(n>2&&score[order[n-1]]*16<score[order[0]])--n;
        Job j;
        {
            std::lock_guard<std::mutex> lock(mu);
            if(queue.size()>=3){++drops;return;}
        }
        j.org=std::make_shared<Frame>(poc,org);
        for(int i=0;i<n;i++){
            auto& f=refs[order[i]];
            if(!f.image.buf||f.image.pitch<org.w)continue;
            Image image;
            {
                std::lock_guard<std::mutex> lock(mu);
                for(auto& p:recent)if(p->poc==f.poc&&p->w==org.w&&p->h==org.h){image=p;break;}
            }
            if(!image){
                image=std::make_shared<Frame>(f.poc,f.image);
                std::lock_guard<std::mutex> lock(mu);
                recent.push_front(image);
                while(recent.size()>std::min(8u,cap))recent.pop_back();
            }
            j.refs.push_back(image);
        }
        if(j.refs.empty()){++drops;return;}
        {
            std::lock_guard<std::mutex> lock(mu);
            if(queue.size()>=3){++drops;return;}
            queue.push_back(std::move(j));
        }
        ready.notify_one();
    }catch(const std::bad_alloc&){++drops;}
}
bool predict(int poc,int ref,int x,int y,int w,int h,int& dx,int& dy,uint32_t& sad){
    if(rapid)return false;
    ++queries;demand[bucket(ref-poc)].fetch_add(1,std::memory_order_relaxed);
    auto m=std::atomic_load(&entries[unsigned(poc)%64].map);
    if(!m||m->poc!=poc){++late;return false;}
    int r=0;
    while(r<m->n&&m->refs[r]!=ref)++r;
    if(r==m->n){++missing;return false;}
    int t=w>=64&&h>=64?2:w>=32&&h>=32?1:w>=32?3:h>=32?4:0;
    int bw=widths[t],bh=heights[t],cx=(x+w/2)/bw,cy=(y+h/2)/bh;
    if(cx<0||cy<0||cx>=m->w/bw||cy>=m->h/bh){++missing;return false;}
    auto v=m->data[r*m->offsets[5]+m->offsets[t]+cy*(m->w/bw)+cx];
    dx=int(v.xy%64)-32;dy=int(v.xy/64)-32;
    if(w==bw&&h==bh&&x==cx*bw&&y==cy*bh)sad=v.score;
    ++hits[t==0?0:t==1||t==2?1:2];
    return true;
}
}

