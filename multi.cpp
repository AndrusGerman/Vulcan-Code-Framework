#include "multi.hpp"
#include "gpu.hpp"
#include <thread>
#include <deque>
#include <condition_variable>
#include <memory>
#include <unordered_set>
namespace multi13 {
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
    int refs[8]{};
    unsigned offsets[6]{};
    std::vector<Result> data;
};
struct Entry {std::atomic<int> owner{-1};std::shared_ptr<Map> map;};
Entry entries[64];
std::mutex mu;
std::condition_variable ready;
std::deque<Job> queue;
std::thread worker;
bool stop=false,initialized=false;
size_t pixels=0;
std::atomic<unsigned> limit{4};
std::deque<Image> recent;
struct Cache {
    struct Slot {int poc=-1,w=0,h=0;unsigned last=0,uses=0;};
    Slot slots[8];
    std::unordered_set<int> seen;
    void prepare(motionvk::Engine& e,const Job& j,Map& m){
        uint32_t head[64]{};
        auto dest=static_cast<uint32_t*>(e.input.ptr);
        const auto planeBytes=j.org->data.size()*2;
        head[0]=uint32_t(pixels*3/4);
        head[1]=m.offsets[5];
        for(int i=0;i<6;i++)head[24+i]=m.offsets[i];
        std::memcpy(dest+64,j.org->data.data(),planeBytes);
        stats.bytes+=planeBytes+sizeof(head);
        bool pinned[8]{};
        unsigned ids[8]{};
        for(int i=0;i<m.n;i++){
            ids[i]=8;
            for(unsigned s=0;s<e.cacheSlots;s++)
                if(slots[s].poc==m.refs[i]&&slots[s].w==m.w&&slots[s].h==m.h){
                    pinned[s]=true;ids[i]=s;break;
                }
        }
        for(int i=0;i<m.n;i++){
            auto id=ids[i];
            if(id==8){
                uint64_t best=~uint64_t(0);
                for(unsigned s=0;s<e.cacheSlots;s++)if(!pinned[s]){
                    auto& v=slots[s];
                    const uint64_t score=v.poc<0?0:1ull+v.last+std::min(3u,v.uses/3);
                    if(score<best){best=score;id=s;}
                }
                if(id>=e.cacheSlots)throw std::runtime_error("cache capacity");
                pinned[id]=true;
                if(slots[id].poc>=0)++stats.evicted;else ++stats.live;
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
        stats.occupied=std::max<uint64_t>(stats.occupied,(stats.live+1)*j.org->data.size()*3);
    }
};

