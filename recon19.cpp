#include "recon19.hpp"
#include "gpu.hpp"
#include "multi.hpp"
#include <emmintrin.h>

namespace recon19 {
static const uint32_t program[]=
#include "recon19.inc"
;
struct Map {
    Planes refs[2];
    unsigned mask;
    int cols,rows;
    std::vector<uint32_t> scores;
};
Totals stats;
static std::mutex dispatchLock;
static std::shared_ptr<motionvk::Engine> parent;
static std::unique_ptr<motionvk::Engine> gpu;
static trace::Vulkan timing;
Session::Session(bool use,bool quick,bool check){
    enabled=use;fast=quick;audit=check;
    stats.hits=stats.miss=stats.checked=stats.errors=stats.reuse=stats.skip=stats.fast=stats.samples=stats.attempts=0;
    stats.submissions=stats.tiles=stats.upload=stats.download=0;
    stats.prepMs=0;
    if(!use)return;
    parent=multi13::acquire();
    if(!parent)throw std::runtime_error("RD19: missing shared Vulkan device");
    gpu=std::make_unique<motionvk::Engine>(false,program,sizeof(program),false,false,nullptr,0,parent.get(),0,0,true);
    // Submit to the same queue under the same external synchronization as the frame analysis.
    gpu->queue=parent->queue;gpu->queueLock=parent->queueLock;
}
Session::~Session(){gpu.reset();parent.reset();enabled=false;}
std::shared_ptr<Map> prepare(const Planes& org,const Planes* past,const Planes* future){
    const int w=org.c[0].w,h=org.c[0].h;
    if(!enabled||(!past&&!future)||w<8||h<8||w>4096||h>2304||(w|h)&7)return {};
    for(auto* f:{&org,past,future})if(f)for(int c=0;c<3;c++){
        const auto& p=f->c[c];
        if(!p.p||p.w!=(c?w/2:w)||p.h!=(c?h/2:h))return {};
    }
    auto m=std::make_shared<Map>();
    m->cols=w/8;m->rows=h/8;m->mask=(past?1:0)|(future?2:0);
    if(past)m->refs[0]=*past;
    if(future)m->refs[1]=*future;
    const unsigned count=m->cols*m->rows*(m->mask==3?3:1);
    m->scores.resize(3*count);
    std::lock_guard<std::mutex> guard(dispatchLock);
    const auto start=trace::Clock::now();
    auto* dst=static_cast<int16_t*>(gpu->input.ptr);
    for(auto* f:{&org,past,future})if(f)for(const auto& p:f->c){
        for(int y=0;y<p.h;y++,dst+=p.w)std::memcpy(dst,p.p+y*p.pitch,2*p.w);
    }
    gpu->dispatch((m->cols+7)/8,(m->rows+7)/8,1,{unsigned(w),unsigned(h),m->mask,0},timing);
    std::memcpy(m->scores.data(),gpu->output.ptr,count*12);
    stats.submissions++;stats.tiles+=count;
    stats.upload+=uint64_t(w)*h*3*(m->mask==3?3:2);stats.download+=count*12;
    stats.prepMs+=std::chrono::duration<double,std::milli>(trace::Clock::now()-start).count();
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
bool lookup(const Map& m,unsigned dir,int x,int y,const Planes& pred,uint64_t* sum){
    const int w=pred.c[0].w,h=pred.c[0].h;
    if(!dir||dir>3||(dir&m.mask)!=dir||x<0||y<0||w<8||h<8||((w|h|x|y)&7)||x+w>8*m.cols||y+h>8*m.rows)return false;
    if(!matches(m,dir,x,y,pred)){++stats.miss;return false;}
    auto* base=m.scores.data()+3*((m.mask==3?dir-1:0)*m.cols*m.rows+(y/8)*m.cols+x/8);
    for(int j=0;j<h/8;j++)for(int i=0;i<w/8;i++){
        auto* v=base+3*(j*m.cols+i);
        for(int c=0;c<3;c++)sum[c]+=v[c];
    }
    ++stats.hits;stats.samples+=uint64_t(w)*h*3/2;
    return true;
}
}
