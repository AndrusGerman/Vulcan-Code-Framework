#include "field.hpp"
#include "coop.hpp"
#include "gpu.hpp"
#include "partition.hpp"
#include <thread>
#include <deque>
#include <condition_variable>
#include <algorithm>
#include <climits>
namespace field {
namespace {
constexpr unsigned slots=7,capacity=1u<<23,pitch=9u<<20;
struct Map {
    unsigned w,h,n,mode=1;
    int poc,ref[4];
    std::vector<MV> data;
    struct Child {int16_t x,y;};
    std::vector<Child> children;
    std::shared_ptr<Partition> tree;
};
struct Job {
    std::shared_ptr<Map> map;
    std::vector<uint32_t> chroma;
    unsigned id[5]{};
    bool direct[5]{};
    std::unique_ptr<int16_t[]> data[5];
};
struct Key {int poc=INT_MIN; unsigned w=0,h=0; uint64_t age=0; const int16_t* source=nullptr;};
struct State {
    std::mutex mu;
    std::condition_variable ready;
    std::thread worker;
    std::deque<Job> queue;
    std::shared_ptr<Map> maps[256];
    std::atomic<int> published[256];
    std::shared_ptr<Partition> plans[256];
    std::atomic<int> latest{-1};
    Key keys[slots];
    unsigned pins[slots]{};
    int16_t* mapped=nullptr;
    std::shared_ptr<motionvk::Engine> engine;
    std::atomic<int> pending[64];
    bool stop=false,audit=false,initialized=false;
    std::atomic<bool> failed{false};
    std::atomic<uint64_t> dropped{0};
    Stats stats;
    State(){for(auto& x:pending)x=INT_MIN;for(auto& x:published)x=INT_MIN;}
};
std::unique_ptr<State> state;
thread_local std::shared_ptr<Map> current;
struct Packed {int x,y,sad;unsigned meta;};
static_assert(sizeof(Packed)==16);
void verify(const Map& m,unsigned list,unsigned index,const int16_t* a,const int16_t* b,unsigned hint){
    int cols=(m.w+31)/32,ox=int(index%cols)*32+2,oy=int(index/cols)*32+2;
    auto at=[&](const int16_t* p,int x,int y){
        return int(p[std::clamp(y,0,int(m.h)-1)*m.w+std::clamp(x,0,int(m.w)-1)]);
    };
    auto quarter=[&](const int16_t* p,int x,int y){
        int sum=0;
        for(int j=0;j<4;j++)for(int i=0;i<4;i++)sum+=at(p,x+i,y+j);
        return (sum+8)/16;
    };
    auto low=[&](const int16_t* p,int x,int y,int step){
        x=std::clamp(x,0,cols*32-step);
        y=std::clamp(y,0,int((m.h+31)/32)*32-step);
        int q=quarter(p,x,y);
        return step==4?q:(q+quarter(p,x+4,y)+quarter(p,x,y+4)+quarter(p,x+4,y+4)+2)/4;
    };
    MV best{};
    best.price=65535;
    auto bits=[](int v){int n=1;for(int u=2*std::abs(v)+1;u>1;u>>=1)n+=2;return n;};
    for(int j=0;j<32;j+=4)for(int i=0;i<32;i+=4)
        best.still+=std::abs(at(a,ox+i,oy+j)-at(b,ox+i,oy+j));
    for(int step=8;step>0;step/=2){
        int radius=step==8?3:step==1?1:2;
        int cx=best.x,cy=best.y;
        best.sad=INT_MAX;
        for(int dy=-radius;dy<=radius;dy++)for(int dx=-radius;dx<=radius+(step==4&&dy==radius&&hint?1:0);dx++){
            int x=cx+dx*step,y=cy+dy*step,cost=0;
            if(dx>radius){x=int8_t(hint&255);y=int8_t((hint>>8)&255);}
            if(step>=4){
                for(int j=0;j<32;j+=step)for(int i=0;i<32;i+=step)
                    cost+=std::abs(low(a,ox-2+i,oy-2+j,step)-low(b,ox-2+i+x,oy-2+j+y,step));
            }else for(int j=0;j<32;j+=4)for(int i=0;i<32;i+=4)
                cost+=std::abs(at(a,ox+i,oy+j)-at(b,ox+i+x,oy+j+y));
            if(step==1)best.price=std::min(best.price,cost+8*(bits(x)+bits(y)));
            if(cost<best.sad||(cost==best.sad&&!dx&&!dy)){
                best.x=x;best.y=y;best.sad=cost;
            }
        }
    }
    for(int j=0;j<32;j+=4)for(int i=0;i<32;i+=4){
        int v=at(a,ox+i,oy+j);
        if(i)best.texture+=std::abs(v-at(a,ox+i-4,oy+j));
        if(j)best.texture+=std::abs(v-at(a,ox+i,oy+j-4));
    }
    best.texture/=112;
    auto got=m.data[list*cols*((m.h+31)/32)+index];
    ++state->stats.checked;
    if(got.x!=best.x||got.y!=best.y||got.sad!=best.sad||got.still!=best.still||got.texture!=best.texture||got.price!=best.price)++state->stats.wrong;
}
void work(){
    auto& s=*state;
    try{
        static const uint32_t code[]=
#include "field.inc"
        ;
        static const uint32_t bw[]=
#include "field_bw.inc"
        ;
        // The encoder joins this worker between passes. Retain only device
        // objects. Slot validity, predictions and pending work are per pass.
        static std::shared_ptr<motionvk::Engine> saved;
        if(regional::retain&&saved){
            s.engine=saved;
            s.stats.reusedEngine=true;
        }else{
            s.engine=std::make_shared<motionvk::Engine>(false,code,sizeof(code),false,false,bw,sizeof(bw));
            std::copy_n(s.engine->startup,8,s.stats.startup);
            if(regional::retain)saved=s.engine;
        }
        {std::lock_guard<std::mutex> lock(s.mu);s.initialized=true;}
        s.ready.notify_all();
        s.stats.blackwell=s.engine->wave;
        auto& engine=*s.engine;
        if(!s.audit){
            std::lock_guard<std::mutex> lock(s.mu);
            s.mapped=static_cast<int16_t*>(engine.input.ptr);
        }
        // The TZ lanes own vkdata in concurrent mode.
        trace::Vulkan separate{};
        auto& v=coop::enabled?separate:trace::vkdata;
        v.gpu=engine.name;v.setup=s.stats.reusedEngine?0:engine.setupMs;
        s.stats.local=engine.input.local;
        std::unique_ptr<int16_t[]> shadow[slots];
        std::shared_ptr<Map> history[8];
        std::vector<unsigned> hints;
        unsigned next=0,hold=0;
        for(;;){
            Job j;
            {
                std::unique_lock<std::mutex> lock(s.mu);
                s.ready.wait(lock,[&]{return s.stop||!s.queue.empty();});
                if(s.queue.empty())break;
                j=std::move(s.queue.front());s.queue.pop_front();
            }
            auto& m=*j.map;
            if(adaptive){
                auto plan=std::atomic_load(&s.plans[unsigned(m.poc)%256]);
                if(plan&&plan->poc==m.poc&&plan->width==m.w&&plan->height==m.h){
                    m.tree=std::move(plan);++s.stats.ahead;
                    s.stats.maxLead=std::max(s.stats.maxLead,uint64_t(std::max(0,s.latest.load()-m.poc)));
                }
            }
            if(adaptive&&!m.tree){
                auto id=j.id[0];
                auto p=static_cast<const int16_t*>(engine.input.ptr)+pitch*id;
                if(j.data[0])p=j.data[0].get();
                m.tree=std::make_shared<Partition>(m.poc,m.w,m.h,p,m.w);
            }
            if(m.tree){s.stats.nodes+=m.tree->nodes;s.stats.branches+=m.tree->branches;}
            auto start=trace::Clock::now();
            unsigned packed=0,cols=(m.w+31)/32,rows=(m.h+31)/32;
            for(unsigned i=0;i<=m.n;i++){
                unsigned id=j.id[i];packed|=id<<(4*i);
                if(!j.direct[i]&&!j.data[i]){++s.stats.hits;continue;}
                packed|=1048576u<<i;
                auto bytes=size_t(m.w)*m.h*2;
                if(j.direct[i])++s.stats.direct;
                else std::memcpy(static_cast<int16_t*>(engine.input.ptr)+pitch*id,j.data[i].get(),bytes);
                s.stats.bytes+=bytes;++s.stats.uploads;
                if(s.audit)shadow[id]=std::move(j.data[i]);
            }
            // Last completed POC within a short window, same signed reference
            // distance only. Re-evaluate the prior on the current image.
            hints.assign(cols*rows*m.n,0);
            for(unsigned l=0;l<m.n;l++){
                int dist=m.ref[l]-m.poc,nearest=9;
                const MV* previous=nullptr;
                for(const auto& item:history){
                    if(!item||item->w!=m.w||item->h!=m.h)continue;
                    int gap=std::abs(m.poc-item->poc);
                    if(!gap||gap>=nearest)continue;
                    for(unsigned k=0;k<item->n;k++)if(item->ref[k]-item->poc==dist){
                        previous=item->data.data()+k*cols*rows;nearest=gap;break;
                    }
                }
                if(!previous)continue;
                for(unsigned k=0;k<cols*rows;k++){
                    auto& mv=previous[k];
                    if(mv.sad>=mv.still||mv.sad>1280)continue;
                    int x=std::clamp(mv.x/4,-8,8)*4,y=std::clamp(mv.y/4,-8,8)*4;
                    if(!x&&!y)continue;
                    hints[l*cols*rows+k]=65536u|unsigned(uint8_t(x))|(unsigned(uint8_t(y))<<8);
                    ++s.stats.temporal;
                }
            }
            std::memcpy(static_cast<uint32_t*>(engine.input.ptr)+33030144,hints.data(),hints.size()*4);
            s.stats.bytes+=hints.size()*4;
            if(planner){
                packed|=0x80000000u|((planQP/2u)<<25);
                if(m.n>1&&m.ref[0]-m.poc==m.poc-m.ref[1]){packed|=0x40000000u;++s.stats.paired;}
                std::memcpy(static_cast<uint32_t*>(engine.input.ptr)+33100000,j.chroma.data(),j.chroma.size()*4);
                s.stats.bytes+=j.chroma.size()*4;
            }
            v.upload+=trace::elapsed(start);
            if(regional::device)packed|=0x20000000u;
            auto submitted=regional::Clock::now();
            engine.dispatch(cols,rows,m.n,{m.w,m.h,65534,packed},v);
            if(!v.calls)s.stats.firstSend=regional::ns(submitted)/1e6;
            if(regional::device){
                regional::dispatch+=regional::ns(submitted);
                regional::peak=std::max<uint64_t>(regional::peak.load(),uint64_t(cols)*rows*m.n*64);
            }
            {
                std::lock_guard<std::mutex> lock(s.mu);
                for(unsigned i=0;i<=m.n;i++)--s.pins[j.id[i]];
            }
            start=trace::Clock::now();
            m.data.resize(cols*rows*m.n);
            auto* packedData=static_cast<const Packed*>(engine.output.ptr);
            for(size_t i=0;i<m.data.size();i++){
                const auto a=packedData[i];
                m.data[i]={int(int16_t(a.x&65535)),a.y,a.sad,int(a.meta&65535u),int(a.meta>>16),int(unsigned(a.x)>>16)};
                ++s.stats.classes[m.data[i].category()];
            }
            if(regional::device){
                m.children.reserve(m.data.size()*4);
                for(unsigned i=0;i<m.data.size()*4;i++){
                    const auto& p=packedData[50000+i];
                    if(std::abs(p.x)>64||std::abs(p.y)>64||unsigned(p.meta)>15||unsigned(p.sad)>16368)
                        throw std::runtime_error("Regional winner out of range");
                    m.children.push_back({int16_t(p.x),int16_t(p.y)});
                    if(!s.audit)continue;
                    const unsigned tile=i/4,q=i%4;
                    const auto& parent=m.data[tile];
                    int best=INT_MAX;
                    for(int k=0;k<16;k++){
                        int sum=0;
                        auto at=[&](int slot,int x,int y){
                            return int(shadow[slot][std::clamp(y,0,int(m.h)-1)*m.w+std::clamp(x,0,int(m.w)-1)]);
                        };
                        for(int b=0;b<16;b++){
                            int x=(tile%cols)*32+(q%2)*16+2+4*(b%4);
                            int y=(tile/cols)*32+(q/2)*16+2+4*(b/4);
                            sum+=std::abs(at(j.id[0],x,y)-at(j.id[1],x+parent.x+k%4-2,y+parent.y+k/4-2));
                        }
                        best=std::min(best,sum*32+k+(k==10?0:16));
                    }
                    ++s.stats.validated;
                    int k=best&15;
                    if(p.sad!=(best>>5)||p.meta!=unsigned(k)||p.x!=parent.x+k%4-2||p.y!=parent.y+k/4-2)++s.stats.wrong;
                }
            }
            if(planner)for(unsigned i=0;i<cols*rows;i++){
                auto q=packedData[50000+i];
                unsigned act=q.meta&15,mode=(q.meta>>4)&3,shape=(q.meta>>20)&7;
                if(act>=7||shape>=6||((q.meta>>12)&127)>64||std::abs(q.x)>96||std::abs(q.y)>96||unsigned(q.sad)>65472)
                    throw std::runtime_error("Plan Vulkan invalido");
                ++s.stats.actions[act];++s.stats.modes[mode];++s.stats.shapes[shape];
                for(int k=0;k<3;k++)s.stats.filters[k]+=(q.meta>>(8+k))&1;
                auto& mv=m.data[i];mv.action=int(act);
                mv.flat=(q.meta&(1u<<24))!=0;
                s.stats.quick+=mv.flat;
                if(s.audit){
                    int sum=0;
                    for(int l=0;l<64;l+=2){
                        int t=l+((l>>3)&1),x=(i%cols)*32+2+4*(t&7),y=(i/cols)*32+2+4*(t>>3);
                        auto at=[&](unsigned slot,int dx,int dy){return int(shadow[slot][std::clamp(y+dy,0,int(m.h)-1)*m.w+std::clamp(x+dx,0,int(m.w)-1)]);};
                        sum+=std::abs(at(j.id[0],0,0)-at(j.id[1],q.x,q.y));
                    }
                    ++s.stats.validated;
                    if(q.sad!=sum*2)++s.stats.wrong;
                }
                if(!s.audit&&!mv.flat&&act&&q.sad+64<mv.sad){mv.x=q.x;mv.y=q.y;}
            }
            // Classify each image from the primary map. A majority of poor
            // matches also covers cuts without trusting temporal predictions.
            if(adaptive){
                unsigned calm=0,poor=0,risky=0;
                for(unsigned i=0;i<cols*rows;i++){
                    auto& a=m.data[i];
                    calm+=a.category()==0;
                    poor+=a.sad>1536||a.texture>48;
                    risky+=a.price>1280||a.texture>40;
                }
                m.mode=poor*5>cols*rows*2?2:calm*2>=cols*rows?0:1;
                // Hold off pruning on difficult pictures and two subsequent submissions.
                if(risky*4>cols*rows)hold=3;
                if(hold){--hold;m.mode=2;++s.stats.guarded;}
                ++s.stats.scenes[m.mode];
            }
            v.download+=trace::elapsed(start);
            ++v.calls;v.blocks+=m.data.size();
            s.stats.sends=v.calls;s.stats.blocks=v.blocks;s.stats.shaderMs=v.device;
            s.stats.maps+=m.n;++s.stats.fanout[m.n-1];
            engine.calls++;engine.blocks+=m.data.size();engine.ms=v.submitWait;
            if(s.audit)for(unsigned l=0;l<m.n;l++){
                auto first=m.data.begin()+l*cols*rows,last=first+cols*rows;
                unsigned moving=unsigned(std::count_if(first,last,[](MV a){return a.x||a.y;}));
                auto& stats=s.stats;
                if(stats.sample<0||moving>stats.moving){
                    stats.sample=m.poc;stats.reference=m.ref[l];stats.moving=moving;
                    stats.cols=cols;stats.rows=rows;stats.preview.assign(first,last);
                }
                for(unsigned k=0;k+1<cols*rows;k+=cols*rows<=512?1:127)
                    verify(m,l,k,shadow[j.id[0]].get(),shadow[j.id[l+1]].get(),hints[l*cols*rows+k]);
                verify(m,l,cols*rows-1,shadow[j.id[0]].get(),shadow[j.id[l+1]].get(),hints[(l+1)*cols*rows-1]);
            }
            history[next++%8]=j.map;
            const int poc=m.poc;
            std::atomic_store(&s.maps[unsigned(poc)%(regional::device?256:32)],std::move(j.map));
            if(regional::device)s.published[unsigned(poc)%256].store(poc,std::memory_order_release);
        }
    }catch(const std::exception& e){{std::lock_guard<std::mutex> lock(s.mu);s.failed=true;}
    s.ready.notify_all();std::fprintf(stderr,"Field: %s\n",e.what());}
}
}
Session::Session(bool on,bool fast,bool audit){
    current.reset();decisions=0;rd=0;leaves=0;directional=0;seeds=0;tightened=0;reduced=0;splits=0;fallback=0;
    enabled=on;turbo=on&&fast;
    if(!enabled)return;
    state=std::make_unique<State>();state->audit=audit;
    state->worker=std::thread(work);
}
void Session::finish(){
    if(!state||!state->worker.joinable())return;
    {std::lock_guard<std::mutex> lock(state->mu);state->stop=true;}
    state->ready.notify_one();state->worker.join();
}
Session::~Session(){finish();enabled=turbo=adaptive=planner=false;state.reset();current.reset();}
Stats result(){
    if(!state)return {};
    auto t=state->stats;t.dropped=state->dropped.load();t.failed=state->failed.load();return t;
}
motionvk::Engine* sharedDevice(){
    if(!enabled||!coop::adaptive)return nullptr;
    auto& s=*state;
    std::unique_lock<std::mutex> lock(s.mu);
    s.ready.wait(lock,[&]{return s.initialized||s.failed.load();});
    return s.initialized?s.engine.get():nullptr;
}
// Borrow only fully uploaded planes with no queued replacements. Keep the
// metadata lock through the TZ fence so the producer cannot replace a hit.
unsigned ReadPlanes::acquire(int poc,unsigned w,unsigned h,const int16_t* ptr){
    auto& s=*state;
    bool wasLocked=locked;
    if(!locked&&!s.mu.try_lock())return 0;
    for(unsigned k=2;k<slots;k++){
        auto& key=s.keys[k];
        if(!s.pins[k]&&key.poc==poc&&key.w==w&&key.h==h&&key.source==ptr){
            locked=true;
            return 0x80000000u+k*pitch;
        }
    }
    if(!wasLocked)s.mu.unlock();
    return 0;
}
ReadPlanes::~ReadPlanes(){if(locked)state->mu.unlock();}
bool wanted(int poc){return !state->failed&&state->pending[unsigned(poc)%64]!=poc;}
void submit(unsigned w,unsigned h,Plane original,const Plane* refs,unsigned n){
    if(uint64_t((w+31)/32)*((h+31)/32)>10922||!n||!w||!h||w>8192||h>8192||uint64_t(w)*h>capacity||n>4)return;
    auto& s=*state;
    auto start=trace::Clock::now();
    std::unique_lock<std::mutex> lock(s.mu,std::try_to_lock);
    if(!lock||s.queue.size()>=3){++s.dropped;return;}
    if(!wanted(original.poc))return;
    try{
        Job j;
        j.map=std::make_shared<Map>();
        auto& m=*j.map;m.w=w;m.h=h;m.n=n;m.poc=original.poc;
        if(planner){
            unsigned cols=(w+31)/32,rows=(h+31)/32;
            j.chroma.resize(cols*rows*16);
            for(unsigned y=0;y<rows;y++)for(unsigned x=0;x<cols;x++)for(unsigned k=0;k<16;k++){
                unsigned u=std::min(w/2-1,16*x+1+4*(k%4)),v=std::min(h/2-1,16*y+1+4*(k/4));
                auto a=v*original.chromaStride+u,b=v*refs[0].chromaStride+u;
                int cb=original.cb[a]-refs[0].cb[b],cr=original.cr[a]-refs[0].cr[b];
                j.chroma[16*(y*cols+x)+k]=uint16_t(cb)|(uint32_t(uint16_t(cr))<<16);
            }
        }
        // Slots follow FIFO execution order. A hit can reference a queued upload.
        // Pin through fence completion. Queue a private snapshot on conflict.
        for(unsigned i=0;i<=n;i++){
            auto plane=i?refs[i-1]:original;
            if(i)m.ref[i-1]=plane.poc;
            unsigned first=i?2:0,last=i?slots:2,id=slots;
            for(unsigned k=first;k<last;k++){
                bool taken=false;
                for(unsigned prev=0;prev<i;++prev)taken|=j.id[prev]==k;
                if(taken)continue;
                const auto& key=s.keys[k];
                if(key.poc==plane.poc&&key.w==w&&key.h==h){id=k;break;}
                if(id==slots||key.age<s.keys[id].age)id=k;
            }
            // Preserve hits of other references in this same picture.
            if(i&&s.keys[id].poc!=plane.poc){
                for(unsigned k=2;k<slots;k++){
                    bool reserved=false;
                    for(unsigned q=0;q<n;q++)reserved|=refs[q].poc==s.keys[k].poc;
                    for(unsigned q=1;q<i;q++)reserved|=j.id[q]==k;
                    if(!reserved&&(s.keys[k].age<s.keys[id].age||std::any_of(refs+i,refs+n,[&](const Plane& p){return p.poc==s.keys[id].poc;})))id=k;
                }
            }
            j.id[i]=id;
            auto& key=s.keys[id];
            if(key.poc!=plane.poc||key.w!=w||key.h!=h){
                j.direct[i]=s.mapped&&!s.pins[id];
                if(!j.direct[i])j.data[i].reset(new int16_t[w*h]);
                auto* dst=j.direct[i]?s.mapped+pitch*id:j.data[i].get();
                for(unsigned y=0;y<h;y++)std::memcpy(dst+y*w,plane.p+y*plane.pitch,w*2);
            }
            ++s.pins[id];
            key={plane.poc,w,h,1+s.stats.accepted,plane.p};
        }
        s.queue.push_back(std::move(j));++s.stats.accepted;
        s.pending[unsigned(original.poc)%64]=original.poc;
        s.stats.copyMs+=trace::elapsed(start);
        lock.unlock();s.ready.notify_one();
    }catch(...){s.failed=true;}
}
void anticipate(int poc,unsigned w,unsigned h,const int16_t* p,ptrdiff_t stride){
    if(!adaptive||!state||uint64_t(w)*h>capacity)return;
    auto plan=std::make_shared<Partition>(poc,w,h,p,stride);
    std::atomic_store(&state->plans[unsigned(poc)%256],std::move(plan));
    state->latest=poc;
}
void bind(int poc){
    if(!enabled){current.reset();return;}
    if(!regional::device){current=std::atomic_load(&state->maps[unsigned(poc)%32]);return;}
    current.reset();
    // Only adjacent input pairs are submitted, with second POC = 1 mod 4.
    for(int i=poc-((poc+3)&3);i>=1&&poc-i<12;i-=4){
        if(state->published[unsigned(i)%256].load(std::memory_order_acquire)!=i)continue;
        auto m=std::atomic_load(&state->maps[unsigned(i)%256]);
        if(m&&m->poc==i){current=std::move(m);break;}
    }
}
bool project(int poc,int ref,int x,int y,int& dx,int& dy,int& parentX,int& parentY,unsigned& age){
    auto m=current.get();
    if(!m||m->children.empty()||unsigned(x)>=m->w||unsigned(y)>=m->h||
       unsigned(poc-m->poc)>=12||std::abs(poc-ref)>8)return false;
    unsigned tile=(y/32)*((m->w+31)/32)+x/32;
    auto p=m->children[tile*4+((y/16)&1)*2+((x/16)&1)];
    dx=p.x*(poc-ref);dy=p.y*(poc-ref);
    if(regional::study){
        parentX=m->data[tile].x*(poc-ref);
        parentY=m->data[tile].y*(poc-ref);
        age=unsigned(poc-m->poc);
    }
    return true;
}
const MV* lookup(int poc,int ref,int x,int y){
    auto m=current.get();
    if(!m||m->poc!=poc||unsigned(x)>=m->w||unsigned(y)>=m->h)return nullptr;
    for(unsigned i=0;i<m->n;i++)if(m->ref[i]==ref||ref==INT_MIN)
        return &m->data[(i*((m->h+31)/32)+y/32)*((m->w+31)/32)+x/32];
    return nullptr;
}
int policy(int poc){return current&&current->poc==poc?int(current->mode):2;}
bool flat(int poc,int x,int y,unsigned w,unsigned h){
    if(!planner||policy(poc)!=0||w>32||h>32||w<8||h<8||x/32!=(x+int(w)-1)/32||y/32!=(y+int(h)-1)/32)return false;
    auto p=lookup(poc,INT_MIN,x,y);
    return p&&p->flat;
}
int structure(int poc,int x,int y,unsigned w,unsigned h){
    if(!adaptive||policy(poc)==2||w<8||h<8||w>64||h>64)return 0;
    if(!planner&&w==h&&current->tree&&current->tree->split(x,y,w))return 0;
    auto a=lookup(poc,INT_MIN,x,y);
    auto b=lookup(poc,INT_MIN,x+int(w)-1,y);
    auto c=lookup(poc,INT_MIN,x,y+int(h)-1);
    auto d=lookup(poc,INT_MIN,x+int(w)-1,y+int(h)-1);
    if(!a||!b||!c||!d)return 0;
    if(planner){
        ++decisions;
        if(!a->action||!b->action||!c->action||!d->action)return 0;
        if(a==d&&a->action>=2&&a->action<=5)return a->action;
        if(a==d&&a->flat)return 1;
        if(w==h&&current->tree&&current->tree->split(x,y,w))return 0;
        if(a==d&&w>=16&&h>=16&&a->action==1)return 1;
    }
    auto delta=[](const MV* u,const MV* v){
        return std::abs(u->x-v->x)+std::abs(u->y-v->y)+std::abs(u->texture-v->texture)/4;
    };
    int across=delta(a,b)+delta(c,d),down=delta(a,c)+delta(b,d);
    auto reliable=[](const MV* v){return v->category()<=1&&v->price<=976&&v->sad<=864&&v->texture<=24;};
    if(reliable(a)&&reliable(b)&&reliable(c)&&reliable(d)&&
        (across+down<=8||(a->category()==0&&b->category()==0&&c->category()==0&&d->category()==0)))return 1;
    if(across>=12&&across>3*down)return 2;
    if(down>=12&&down>3*across)return 3;
    return 0;
}
bool quiet(int poc,int x,int y,unsigned w,unsigned h){
    if((adaptive&&policy(poc)==2)||w>32||h>32||w<8||h<8||x/32!=(x+int(w)-1)/32||y/32!=(y+int(h)-1)/32)return false;
    auto p=lookup(poc,INT_MIN,x,y);
    return p&&p->action!=0&&p->category()==0&&p->sad<=640;
}
}
