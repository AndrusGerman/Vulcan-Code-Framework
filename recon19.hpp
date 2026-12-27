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
bool lookup(const Map& map,unsigned direction,int x,int y,const Planes& pred,uint64_t* sse,bool direct=false,int dx=0,int dy=0,uint64_t* coded=nullptr);
}
