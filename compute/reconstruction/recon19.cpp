#include "recon19.hpp"
#include "slot28.hpp"
#include "gpu.hpp"
#include "CommonLib/Rom.h"
#include "multi.hpp"
#include <emmintrin.h>
#include <future>
#include <condition_variable>
#include <deque>
#include <thread>

namespace recon19 {
static const uint32_t program[]=
#include "recon19.inc"
;
static const uint32_t program20[]=
#include "recon20.inc"
;
static const uint32_t program21[]=
#include "recon21.inc"
;
static const uint32_t treeProgram21[]=
#include "tree21.inc"
;
static const uint32_t winner22[]=
#include "winner22.inc"
;
static const uint32_t treeProgram22[]=
#include "tree22.inc"
;
static const uint32_t winner25[]=
#include "winner25.inc"
;
static const uint32_t treeProgram25[]=
#include "tree25.inc"
;
static const uint32_t residualProgram22[]=
#include "residual22.inc"
;
static const uint32_t winner27[]=
#include "winner27.inc"
;
static const uint32_t treeProgram27[]=
#include "tree27.inc"
;
static const uint32_t treeProgram29[]=
#include "tree29.inc"
;
Counts21 s21;
Counts20 s20;
struct Map {
    int top=0;
    bool trial=false;
    mutable std::atomic<bool> started{false},claimed{false};
    Planes refs[2];
    unsigned mask;
    int cols,rows;
    std::vector<uint32_t> scores;
    std::atomic<bool> done{false};
    std::shared_future<void> pending;
    std::shared_ptr<slot28::Ticket> ticket;
    ~Map(){if(ticket)ticket->cancel();if(pending.valid())pending.wait();}
};
#include "check20.hpp"
#include "check21.hpp"
bool protect21(const Map& m,int x,int y,int size){
    if(m.ticket)return false; // Availability must not change the partition tree.
    if((v22 && y<m.rows*8)||!m.trial||(size!=16&&size!=32)||x<0||y<0||((x|y)&(size-1))||x/32>=m.cols/2||y/32>=m.rows/2)return false;
    if(!m.done.load(std::memory_order_acquire)){
        ++stats.waits;m.pending.wait();
        if(!m.done.load(std::memory_order_acquire))return false;
    }
    ++s21.votes;
    auto shape=m.scores[(v22?3*(m.cols*m.rows+(m.cols/2)*(m.rows/2)):57*m.cols*m.rows)+2*((y/32)*(m.cols/2)+x/32)];
    return (shape & (size==32?16u:1u<<((x/16%2)+2*(y/16%2))))!=0;
}
Totals stats;
static std::mutex dispatchLock;
static std::shared_ptr<motionvk::Engine> parent;
static std::unique_ptr<motionvk::Engine> gpu;
static trace::Vulkan timing;

struct Slot {int poc;const int16_t* ptr;uint64_t last;};
static Slot slots[17];
static int storedW=0,storedH=0;
#include "recon22.hpp"
unsigned bankMask(){return parent?parent->clients20.load():0;}
bool resident20(){return gpu&&gpu->input.local;}
// Keep UHD map submissions on one host thread and one isolated logical
// device. Only CPU data crosses this boundary. The picture owns the future.
struct MapQueue25 {
    std::mutex lock;
    std::condition_variable cv;
    std::deque<std::packaged_task<void()>> jobs;
    bool closed=false;
    std::thread worker;
    MapQueue25():worker([this]{
        for(;;){
            std::unique_lock<std::mutex> l(lock);
            cv.wait(l,[&]{return closed||!jobs.empty();});
            if(jobs.empty())return;
            auto job=std::move(jobs.front());
            jobs.pop_front();
            l.unlock();
            job();
        }
    }){}
    std::shared_future<void> submit(std::packaged_task<void()> job){
        auto result=job.get_future().share();
        {std::lock_guard<std::mutex> l(lock);jobs.emplace_back(std::move(job));}
        cv.notify_one();
        return result;
    }
    ~MapQueue25(){
        {std::lock_guard<std::mutex> l(lock);closed=true;}
        cv.notify_one();worker.join();
    }
};
static std::unique_ptr<MapQueue25> mapQueue;
static bool guard27=false;
bool uhd27=false;
static void initMapDevice(){
    if(compact29){
        // Packed reference planes, exact SSE winners, no rotating pixel quadrant.
        gpu=std::make_unique<motionvk::Engine>(false,compact25?winner25:winner22,
            compact25?sizeof(winner25):sizeof(winner22),false,false,nullptr,0,parent.get(),0,0,true,true,true,2u);
        gpu->omitTree29=uhd27&&!audit;
        if(!gpu->omitTree29)gpu->addTree21(compact25?treeProgram29:treeProgram27,
                                           compact25?sizeof(treeProgram29):sizeof(treeProgram27));
        gpu->addResidual22(residualProgram22,sizeof(residualProgram22));
        if(uhd27)gpu->enableBands29(*parent);
        timeline29=bool(gpu->timeline);
        return;
    }
    if(rd27){
        gpu=std::make_unique<motionvk::Engine>(false,winner27,sizeof(winner27),false,false,nullptr,0,
            isolated25?nullptr:parent.get(),0,0,true,true,true,isolated25?0u:2u);
        gpu->addTree21(treeProgram27,sizeof(treeProgram27));
        gpu->addResidual22(residualProgram22,sizeof(residualProgram22));
        return;
    }
    if(isolated25){
        gpu=std::make_unique<motionvk::Engine>(false,compact25?winner25:winner22,
              compact25?sizeof(winner25):sizeof(winner22),false,false,nullptr,0,nullptr,0,0,true,true,true);
        if(compact25)gpu->addTree21(treeProgram25,sizeof(treeProgram25));
        else gpu->addTree21(treeProgram22,sizeof(treeProgram22));
        gpu->addResidual22(residualProgram22,sizeof(residualProgram22));
        return;
    }
    gpu=std::make_unique<motionvk::Engine>(false,compact25?winner25:v22?winner22:v21?program21:v20?program20:program,compact25?sizeof(winner25):v22?sizeof(winner22):v21?sizeof(program21):v20?sizeof(program20):sizeof(program),false,false,nullptr,0,parent.get(),0,0,true,true,true,v20?2u:0u);
    if(v22){
        if(compact25)gpu->addTree21(treeProgram25,sizeof(treeProgram25));
        else gpu->addTree21(treeProgram22,sizeof(treeProgram22));
        gpu->addResidual22(residualProgram22,sizeof(residualProgram22));
    }else if(v21)gpu->addTree21(treeProgram21,sizeof(treeProgram21));
    // Submit to the same queue under the same external synchronization as the frame analysis.
    std::fprintf(stderr,"[rd19] inLocal=%d outLocal=%d cacheOut=%d\n",gpu->input.local,gpu->output.local,gpu->stageOutput.cached);
    gpu->queue=parent->queue;gpu->queueLock=parent->queueLock;
}
Session::Session(bool use,bool quick,bool check){
    s20.bypass=s20.frac=s20.guided=s20.skipped=s20.avoided=s20.maps=s20.leaves=s20.quantVeto=s20.probes=0;
    s21.quarter=s21.reused=s21.fractional=s21.protectedRD=s21.votes=s21.eligible=s21.verified=s21.fromGpu=0;
    s22.missed=s22.direct=s22.idChecks=s22.pending=s22.overlap=s22.copies=s22.restored=0;
    s22.hits=s22.winners=s22.checked=s22.tus=s22.samples=s22.verified=0;
    rd27=use&&multi13::policy26>=5;
    material27=tested27=exact27=protected27=hits27=0;
    exhausted25=false;
    s22.restarts25=s22.saved25=0;s22.residualMs=0;residualTime={};
    s21.restored=0;
    s21.trees=s21.tested=s21.capacity=0;
    s20.audited=0;s20.avgMs=0;
    enabled=use;fast=quick;audit=check;
    stats.hits=stats.leaves=stats.miss=stats.checked=stats.errors=stats.reuse=stats.late=stats.fast=stats.samples=stats.waits=0;
    stats.submissions=stats.tiles=stats.upload=stats.download=0;
    stats.prepMs=stats.copyMs=stats.waitMs=stats.deviceMs=0;stats.saved=0;
    timing={};storedW=storedH=0;
    bytes28=baseline29=waits29=avoidedTrees29=0;
    local29=eligible29=0;timeline29=false;
    slot28::window29=slot28::peak29=1;slot28::limit29=4;slot28::tunes29=0;
    guard27=false;
    if(!use)return;
    // Keep VVenC zero-cost reuse, GPU source analysis and MCTF active.
    // Avoid creating the isolated map device on UHD, even during audit.
    if(v22 && !isolated25 && uhd27 && !shared28){
        guard27=true;
        std::fprintf(stderr,"[rd27] UHD guard: reconstructed reference maps disabled, source RD and MCTF active\n");
        return;
    }
    parent=multi13::acquire();
    if(!parent)throw std::runtime_error("RD19: missing shared Vulkan device");
    try{
        if(isolated25||(shared28&&!uhd27)){
            mapQueue=std::make_unique<MapQueue25>();
            mapQueue->submit(std::packaged_task<void()>(initMapDevice)).get();
        }else initMapDevice();
        if(shared28&&(!gpu->borrowed||gpu->handle!=parent->handle||gpu->queue!=parent->queue||
           gpu->queueLock!=parent->queueLock||gpu->lane20!=2||gpu->offset20!=motionvk::Engine::OUT))
           throw std::runtime_error("RD28 device/queue mismatch");
    }catch(...){mapQueue.reset();gpu.reset();parent.reset();throw;}
}
Session::~Session(){
    // Flush the FIFO and release the isolated device on its submitting thread.
    if(mapQueue)try{
        mapQueue->submit(std::packaged_task<void()>([]{gpu.reset();})).get();
    }catch(...){std::fprintf(stderr,"[rd] queue close fallback\n");}
    mapQueue.reset();gpu.reset();parent.reset();enabled=false;
}
std::shared_ptr<Map> prepare(const Planes& frame,const Planes* past,const Planes* future,int poc,int qp){
    Planes org=frame;
    const int w=org.c[0].w;
    int h=org.c[0].h;
    if(guard27||!enabled||(!past&&!future)||w<8||h<8||w>4096||h>2304||(w|h)&7)return {};
    for(auto* f:{&frame,past,future})if(f)for(int c=0;c<3;c++){
        const auto& p=f->c[c];
        if(!p.p||p.w!=(c?w/2:w)||p.h!=(c?h/2:h))return {};
    }
    // Adjacent B pictures 1 and 3 share the completed reference at POC 2.
    // Keep the same number of deterministic maps per GOP as RD21.
    const bool trial=v20 && (fixed20 || (v22?((poc&31)==1||(poc&31)==3):(poc&15)==1));
    if(shared28&&uhd27&&trial&&slot28::draining){++slot28::bypassed;return {};}
    if(v20){
        if(!past||!future)return {};
        // Only extra, bit-exact lookups depend on time. The trial set
        // is deterministic across machines, schedules and audit runs.
        if(!trial && (v22||s20.avgMs.load()>0.28*double(w)/1920.0)){
            ++s20.skipped;s20.avoided+=uint64_t(w)*h*3;return {};
        }
        if(trial)++s20.probes;
    }
    // Complete pictures only. The consumer falls back at partial right/bottom tiles.
    if(v21 && (w<32||h<32||uint64_t(w/16)*(h/16)*(v22?17:232)>motionvk::Engine::OUT))return {};
    auto m=std::make_shared<Map>();m->trial=trial;
    m->cols=w/8;m->rows=h/8;m->mask=(past?1:0)|(future?2:0);
    if(past)m->refs[0]=*past;
    if(future)m->refs[1]=*future;
    if(v21){
        m->cols=w/16;m->rows=h/16;++s20.maps;
    }else if(v20){
        const int full=h;
        h=std::min(full,w>=3000?192:128);
        m->top=((full-h)/16)*8;m->rows=h/8;
        for(auto* f:{&org,&m->refs[0],&m->refs[1]})for(int c=0;c<3;c++){
            auto& p=f->c[c];p.p+=p.pitch*(m->top/(c?2:1));p.h=h/(c?2:1);
        }
        ++s20.maps;s20.avoided+=uint64_t(w)*(full-h)*3;
    }
    const unsigned modes=v21?19u:v20?11u:(m->mask==3?3u:1u);
    const unsigned count=m->cols*m->rows*modes;
    const unsigned coeffQP=unsigned(std::clamp(qp+12,0,75));
    m->scores.resize(v21?3*(v22?count/modes+(w/32)*(h/32):count)+2*(w/32)*(h/32):(v20?4:3)*count);
    if(compact29&&gpu->omitTree29)m->scores.resize(3*(count/modes+(w/32)*(h/32)));
    if(rd27&&!compact29){
        const size_t words=m->scores.size()+size_t(w/32)*(h/32)*192;
        if(words>motionvk::Engine::OUT/4)throw std::runtime_error("RD27 payload capacity");
        m->scores.resize(words);
    }
    // The picture owns the future and joins it before VVenC releases its references.
    // No encoder context is accessed on this worker.
    auto calculate=[map=m.get(),org,w,h,count,coeffQP,modes]{
      diag28::Scope scope28("Reconstructed map");
      std::lock_guard<std::mutex> guard(dispatchLock);
      try{
       if(exhausted25)return;
       if(!gpu)throw std::runtime_error("RD25 unavailable");
       for(;;)try{
        if(isolated25 && !s22.restarts25 && !stats.submissions && std::getenv("VVC_TEST_REBUILD27"))
            throw vk::DeviceLostError("synthetic map replay test");
        const auto start=trace::Clock::now();
        const size_t bytes=size_t(w)*h*3;
        const unsigned limit=std::min(16u,unsigned((gpu->storageBytes-(v21?1344*4:0))/bytes)-1);
        if(v21 && (limit<2||limit>16||bytes*(limit+1)+1344*4>gpu->storageBytes))
            throw std::runtime_error("RD28 reference range");
        const unsigned table=unsigned(bytes*(limit+1)/4);
        if(storedW!=w||storedH!=h){
            for(auto& s:slots)s={};
            storedW=w;storedH=h;
            if(v21){
                s21.capacity=limit;
                int* dst=static_cast<int*>(gpu->input.ptr)+table;
                auto add=[&](const auto& matrix){for(auto& row:matrix)for(auto value:row)*dst++=value;};
                add(vvenc::g_trCoreDCT2P8[0]);add(vvenc::g_trCoreDCT2P16[0]);add(vvenc::g_trCoreDCT2P32[0]);
                stats.upload+=1344*4;
            }
        }
        auto copy=[&](unsigned slot,const Planes& src){
            if(compact25){
                // Leave the DCT table at its original address. The TU scratch
                // region at slot 0 never overlaps a cached reference.
                if(w%48)throw std::runtime_error("RD25: unaligned packed planes");
                auto* out=static_cast<__m128i*>(gpu->input.ptr)+slot*(bytes/24);
                const __m128i zero=_mm_setzero_si128();
                for(const auto& p:src.c)for(int y=0;y<p.h;y++){
                    const auto* row=p.p+y*p.pitch;
                    for(int x=0;x<p.w;x+=24){
                        auto* v=reinterpret_cast<const __m128i*>(row+x);
                        auto a=_mm_loadu_si128(v),b=_mm_loadu_si128(v+1),c=_mm_loadu_si128(v+2);
                        auto store3=[&](__m128i i,__m128i j,__m128i k){
                            _mm_stream_si128(out++,_mm_or_si128(i,_mm_or_si128(_mm_slli_epi32(j,10),_mm_slli_epi32(k,20))));
                        };
                        store3(_mm_unpacklo_epi16(a,zero),_mm_unpacklo_epi16(b,zero),_mm_unpacklo_epi16(c,zero));
                        store3(_mm_unpackhi_epi16(a,zero),_mm_unpackhi_epi16(b,zero),_mm_unpackhi_epi16(c,zero));
                    }
                }
                stats.upload+=bytes*2/3;s22.saved25+=bytes/3;
                return;
            }
            auto* dst=static_cast<int16_t*>(gpu->input.ptr)+slot*(bytes/2);
            for(const auto& p:src.c){
                for(int y=0;y<p.h;y++,dst+=p.w){
                    const auto* row=p.p+y*p.pitch;
                    int x=0;
                    if(!(reinterpret_cast<uintptr_t>(dst)&15)){
                        for(;x+8<=p.w;x+=8)_mm_stream_si128(reinterpret_cast<__m128i*>(dst+x),
                            _mm_loadu_si128(reinterpret_cast<const __m128i*>(row+x)));
                    }
                    if(x<p.w)std::memcpy(dst+x,row+x,(p.w-x)*2);
                }
            }
            stats.upload+=bytes;
        };
        auto cache=[&](const Planes& src,unsigned exclude){
            unsigned pick=exclude==1?2:1;
            for(unsigned i=1;i<=limit;i++)if(i!=exclude){
                if(slots[i].ptr==src.c[0].p&&slots[i].poc==src.poc){
                    if(v22)++s22.hits;
                    slots[i].last=stats.submissions+1;stats.saved+=bytes;return i;
                }
                if(slots[i].last<slots[pick].last)pick=i;
            }
            copy(pick,src);slots[pick]={src.poc,src.c[0].p,stats.submissions+1};return pick;
        };
        copy(0,org);
        const unsigned a=cache(map->refs[map->mask==2],0);
        const unsigned b=map->mask==3?cache(map->refs[1],a):0;
        _mm_sfence();
        stats.copyMs+=trace::elapsed(start);
        const unsigned readback=unsigned(map->scores.size()*4);
        if(readback>gpu->OUT)throw std::runtime_error("RD28 output range");
        if(shared28)bytes28+=readback;
        if(compact29)baseline29+=4ull*(3*(count/modes)+197ull*(w/32)*(h/32));
        if(v21){
            // Bound UHD submissions. The upper byte is the first 32-pixel row.
            // Only the final transfer reads the complete set of disjoint outputs.
            // Limit each UHD queue submission to 128 scanlines, including
            // the last partial band, during the drain of the encoder as well.
            const int band=v22 && (w*h>=6000000)?8:map->rows;
            const unsigned window=timeline29?slot28::window29.load():1;
            unsigned index=0;
            for(int y=0;y<map->rows;y+=band){
                const int rows=std::min(band,map->rows-y);
                unsigned config=a+(b<<8)+(coeffQP<<16)+(unsigned(y/2)<<24);
                const bool last=y+rows==map->rows;
                const bool defer=!last && index+1<window;
                gpu->dispatch(map->cols,rows,modes,{unsigned(w),unsigned(h),table,config},timing,0,
                              last?readback:0,index,defer);
                if(defer)++index;
                else {if(compact29){++waits29;slot28::peak29=std::max(slot28::peak29.load(),index+1);}index=0;}
            }
            if(v22)s22.winners+=count/modes+(w/32)*(h/32);
            if(gpu->omitTree29)avoidedTrees29+=(w/32)*(h/32);
            else s21.trees+=(w/32)*(h/32);
        }else if(v20)gpu->dispatch((map->cols+7)/8,(map->rows+3)/4,modes,{unsigned(w),unsigned(h),map->mask,a+(b<<8)+(coeffQP<<16)},timing,0,readback);
        else gpu->dispatch((map->cols+7)/8,(map->rows+7)/8,1,{unsigned(w),unsigned(h),map->mask,a+(b<<8)},timing,0,readback);
        std::memcpy(map->scores.data(),gpu->stageOutput.ptr,readback);
        stats.submissions++;stats.tiles+=count;stats.download+=readback;
        double duration=trace::elapsed(start);
        if(timeline29&&!slot28::draining)slot28::adapt29(duration);
        stats.prepMs+=duration;stats.waitMs=timing.submitWait;stats.deviceMs=timing.device;
        if(v20){
            const double prev=s20.avgMs.load();
            s20.avgMs=prev>0?prev*0.8+0.2*duration:duration;
            if(audit){
                int n=map->cols*map->rows;
                if(v21)for(int j=0;j<3;j++){
                    if(!oracle21::tree(*map,org.c[0],coeffQP,(int(stats.submissions)*73+j*991)%((w/32)*(h/32))))++stats.errors;
                    ++s21.tested;
                }
                if(v22)for(int j=0;j<6;j++){
                    int idx=j==0?0:j==1?n-1:(j*7919+int(stats.submissions%4093)*79)%n;
                    if(!checkWinner22(*map,org,idx,false)||!checkWinner22(*map,org,idx%((w/32)*(h/32)),true))++stats.errors;
                    if(rd27&&!compact29){
                        const int area=(map->cols/2)*(map->rows/2),idx27=idx%area;
                        int x=idx27%(map->cols/2),y=idx27/(map->cols/2),q=(x+y)&3;
                        const auto* entry=map->scores.data()+3*((2*y+q/2)*map->cols+2*x+q%2);
                        const int mode=int((entry[0]>>30)*16+(entry[1]>>28));
                        const auto* data=map->scores.data()+3*n+5*area+192*idx27;
                        if(mode>=19)++stats.errors;
                        else for(int c=0;c<3;c++){
                            int side=c?8:16;
                            for(int j=0;j<side*side;++j){
                                int off=(c?256+64*(c-1):0)+j;
                                int xx=(2*x+q%2)*side+j%side,yy=(2*y+q/2)*side+j/side;
                                if(int((data[off/2]>>(16*(off%2)))&65535)!=oracle20::pred(*map,mode,c,xx,yy))++stats.errors;
                            }
                        }
                        ++tested27;
                    }
                    s20.audited+=38;
                }
                else for(int k=0;k<(v21?19:11);k++)for(int j=0;j<12;j++){
                    int i=j==0?0:j==1?n-1:(j*7919+int(stats.submissions%4093)*79)%n;
                    if(!(v21?oracle21::score(*map,org,k,i):oracle20::check(*map,org,coeffQP,k,i)))++stats.errors;
                    ++s20.audited;
                }
            }
        }
        map->done.store(true,std::memory_order_release);
        break;
       }catch(const vk::DeviceLostError&){
           if(shared28){exhausted25=true;++diag28::faults;throw;}
           if(!isolated25)throw;
           if(s22.restarts25){exhausted25=true;throw;}
           ++s22.restarts25;
           std::fprintf(stderr,"[rd25] ErrorDeviceLost: rebuilding isolated device and replaying map\n");
           gpu.reset();storedW=storedH=0;
           try{initMapDevice();}catch(...){exhausted25=true;throw;}
           // Re-enter the whole map, including table and reference uploads.
       }
      }catch(const std::exception& e){std::fprintf(stderr,"[recon] Vulkan: %s\n",e.what());++stats.errors;}
      catch(...){std::fprintf(stderr,"[recon] unknown error\n");++stats.errors;}
    };
    if(shared28&&uhd27){
        m->ticket=slot28::offer(std::move(calculate));
        if(!m->ticket)return {};
    }else if(mapQueue)m->pending=mapQueue->submit(std::packaged_task<void()>(std::move(calculate)));
    else m->pending=std::async(std::launch::async,std::move(calculate)).share();
    return m;
}
// Only consume the map if the *actual* motion-compensated pixels agree.
// This rejects DMVR, BDOF, weighted blends, etc. whenever they changed any sample.
static bool matches(const Map& m,int mode,int x,int y,const Planes& pred){
    for(int c=0;c<3;c++){
        const auto& p=pred.c[c];
        const auto& a=m.refs[mode==2].c[c];
        const auto& b=m.refs[mode==3?1:mode==2].c[c];
        const int u=x>>(c?1:0),v=y>>(c?1:0);
        if(p.w!=(pred.c[0].w>>(c?1:0))||p.h!=(pred.c[0].h>>(c?1:0)))return false;
        for(int j=0;j<p.h;j++){
            const auto* l=a.p+(j+v)*a.pitch+u;
            const auto* r=b.p+(j+v)*b.pitch+u;
            const auto* q=p.p+j*p.pitch;
            if(mode!=3){if(std::memcmp(l,q,p.w*2))return false;continue;}
            int i=0;
            for(;i+8<=p.w;i+=8){
                auto a0=_mm_loadu_si128(reinterpret_cast<const __m128i*>(l+i));
                auto b0=_mm_loadu_si128(reinterpret_cast<const __m128i*>(r+i));
                auto z=_mm_loadu_si128(reinterpret_cast<const __m128i*>(q+i));
                if(_mm_movemask_epi8(_mm_cmpeq_epi16(_mm_avg_epu16(a0,b0),z))!=65535)return false;
            }
            for(;i<p.w;i++)if((l[i]+r[i]+1)/2!=q[i])return false;
        }
    }
    return true;
}
bool lookup(const Map& m,unsigned dir,int x,int y,const Planes& pred,uint64_t* sum,bool direct,int dx,int dy,uint64_t* coded,const uint32_t** pixels){
    if(v20)y-=m.top;
    const int w=pred.c[0].w,h=pred.c[0].h;
    const int tile=v21?16:8;
    if(!dir||dir>3||(dir&m.mask)!=dir||x<0||y<0||w<tile||h<tile||((w|h|x|y)&(tile-1))||x+w>tile*m.cols||y+h>tile*m.rows)return false;
    int mode=m.mask==3?int(dir-1):0;
    const bool half=dx||dy;
    if(half){
        const bool quarter=v21&&std::abs(dx)+std::abs(dy)==4;
        if(!v20||dir>2||(!quarter&&std::abs(dx)+std::abs(dy)!=8)||(dx&&dy))return false;
        mode=(quarter?11:3)+(dir==2?4:0)+(dy?2:0)+((dx+dy)<0);
        // The stripe contains no vertical margins from the neighbouring rows.
        if(!v21&&dy&&(y<8||y+h>8*m.rows-8))return false;
    }
    if(v22){
        // Selection is advisory. If one tile lost or has not finished, let
        // VVenC evaluate this block. Never combine partial CPU/GPU sums.
        if(!candidate22(m)){++s22.pending;return false;}
        uint64_t cost[3]{};
        const bool large=((x|y|w|h)&31)==0;
        const int n=large?32:16,cols=large?m.cols/2:m.cols;
        const auto* origin=m.scores.data()+(large?3*m.cols*m.rows:0);
        for(int j=0;j<h/n;j++)for(int i=0;i<w/n;i++){
            const uint32_t* v=origin+3*((y/n+j)*cols+x/n+i);
            if(int(((v[0]>>30)<<4)|(v[1]>>28))!=mode){++s22.missed;return false;}
            cost[0]+=v[0]&0x3fffffffu;cost[1]+=v[1]&0xfffffffu;cost[2]+=v[2];
        }
        if(half){
            if(direct&&!audit)++s22.direct;
            else {
                for(int c=0;c<3;c++){
                    auto& p=pred.c[c];
                    for(int j=0;j<p.h;j++)for(int i=0;i<p.w;i++)
                        if(p.p[j*p.pitch+i]!=oracle20::pred(m,mode,c,x/(c?2:1)+i,y/(c?2:1)+j)){
                            if(direct&&audit)++stats.errors;
                            ++stats.miss;return false;
                        }
                }
                if(direct&&audit)++s22.idChecks;
            }
            if(mode>=11)++s21.quarter;
            ++s20.frac;
        }else if(direct&&dir<3&&!audit)++s20.bypass;
        else if(!matches(m,dir,x,y,pred)){++stats.miss;return false;}
        if(compact29&&pixels)++eligible29;
        if(rd27&&!compact29&&pixels&&w==16&&h==16&&x/32<m.cols/2&&y/32<m.rows/2&&
           (x/16%2+2*(y/16%2))==((x/32+y/32)&3)){
            const auto count=(m.cols/2)*(m.rows/2);
            const auto i=(y/32)*(m.cols/2)+x/32;
            *pixels=m.scores.data()+3*m.cols*m.rows+5*count+192*i;
            ++hits27;
        }
        for(int c=0;c<3;c++)sum[c]+=cost[c];
        ++stats.hits;stats.samples+=uint64_t(w)*h*3/2;
        return true;
    }
    if(v20&&!m.done.load(std::memory_order_acquire)&&!m.trial){++stats.late;return false;}
    if(half){
        for(int c=0;c<3;c++){
            auto& p=pred.c[c];
            for(int j=0;j<p.h;j++)for(int i=0;i<p.w;i++)
                if(p.p[j*p.pitch+i]!=oracle20::pred(m,mode,c,x/(c?2:1)+i,y/(c?2:1)+j)){++stats.miss;return false;}
        }
        if(mode>=11)++s21.quarter;
        ++s20.frac;
    }else if(v20&&direct&&dir<3&&!audit){++s20.bypass;}
    else if(!matches(m,dir,x,y,pred)){++stats.miss;return false;}
    if(!m.done.load(std::memory_order_acquire)){
        // Exact lookups can immediately fall back. Fast decisions must be
        // independent of task scheduling, so always use a fixed row cutoff.
        if(v20?!m.trial:(!fast||y<2*m.rows)){++stats.late;return false;}
        ++stats.waits;m.pending.wait();
        if(!m.done.load(std::memory_order_acquire))return false;
    }
    const int stride=v20&&!v21?4:3;
    auto* base=m.scores.data()+stride*(mode*m.cols*m.rows+(y/tile)*m.cols+x/tile);
    if(v20&&!v21&&coded&&m.trial)*coded=0;
    for(int j=0;j<h/tile;j++)for(int i=0;i<w/tile;i++){
        auto* v=base+stride*(j*m.cols+i);
        if(v20&&!v21&&coded&&m.trial)*coded+=v[3];
        for(int c=0;c<3;c++)sum[c]+=v[c];
    }
    ++stats.hits;stats.samples+=uint64_t(w)*h*3/2;
    return true;
}
}
