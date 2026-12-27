#pragma once
#include <cstdint>
#include <memory>
#include <atomic>
namespace recon19 {
struct Plane {const int16_t* p;ptrdiff_t pitch;int w,h;};
struct Planes {Plane c[3]; int poc=0;};
struct Map;
struct Totals {
    std::atomic<uint64_t> hits{0},leaves{0},miss{0},checked{0},errors{0},reuse{0},late{0},fast{0},samples{0},waits{0};
    uint64_t submissions=0,tiles=0,upload=0,download=0;
    uint64_t saved=0;
    double prepMs=0,copyMs=0,waitMs=0,deviceMs=0;
};
extern Totals stats;
inline std::atomic<bool> exhausted25{false};
extern bool uhd27;
inline bool shared28=false;
inline bool compact29=false,timeline29=false;
inline uint64_t baseline29=0,waits29=0,avoidedTrees29=0;
inline std::atomic<uint64_t> local29{0},eligible29{0};
inline uint64_t bytes28=0;
inline bool rd27=false;
inline std::atomic<uint64_t> material27{0},tested27{0},exact27{0},protected27{0},hits27{0};
inline bool v21=false,v22=false,compact25=false,isolated25=false;
struct Counts22 {
    std::atomic<uint64_t> missed{0},direct{0},idChecks{0},pending{0},overlap{0},copies{0},restored{0};
    uint64_t hits=0,winners=0,checked=0,tus=0,samples=0,verified=0;
    double residualMs=0;
    uint64_t saved25=0,restarts25=0;
};
extern Counts22 s22;
struct Plane22 {const int16_t *p,*r,*o;int16_t* dst;ptrdiff_t pp,rp,op,dp;};
bool claim22(Map& m);
bool reconstruct22(const Plane22 planes[3],unsigned side,uint32_t* dist);
bool candidate22(const Map& m);

struct Counts21 {
    std::atomic<uint64_t> quarter{0}, reused{0}, fractional{0}, protectedRD{0}, votes{0}, eligible{0}, verified{0}, fromGpu{0};
    std::atomic<uint64_t> restored{0};
    uint64_t trees=0, tested=0, capacity=0;
};
extern Counts21 s21;
struct Saved21 {
    uint64_t dist;
    bool valid, fractional, gpu, deferred;
    void* source;
};
inline thread_local Saved21* current21=nullptr;
struct Scope21 {
    Saved21* old;
    explicit Scope21(Saved21* next):old(current21){current21=next;}
    ~Scope21(){current21=old;}
};
bool protect21(const Map& m,int x,int y,int size);
inline bool v20=false,fixed20=false;
inline int level20=0;
struct Counts20 {
    std::atomic<uint64_t> bypass{0},frac{0},guided{0},skipped{0},avoided{0},maps{0},leaves{0},quantVeto{0},probes{0};
    uint64_t audited=0;
    std::atomic<double> avgMs{0};
};
extern Counts20 s20;
unsigned bankMask();
bool resident20();
inline bool enabled=false,fast=false,audit=false;
struct Session {
    Session(bool use,bool quick,bool check);
    ~Session();
    Session(const Session&)=delete;
};
std::shared_ptr<Map> prepare(const Planes& org,const Planes* past,const Planes* future,int poc=0,int qp=30);
bool lookup(const Map& map,unsigned direction,int x,int y,const Planes& pred,uint64_t* sse,bool direct=false,int dx=0,int dy=0,uint64_t* coded=nullptr,const uint32_t** pixels=nullptr);
}
