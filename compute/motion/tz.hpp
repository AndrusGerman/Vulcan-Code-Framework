#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>
#include <array>
namespace raster {
struct Region {
    int picture;
    explicit Region(int poc,unsigned address);
    ~Region();
    Region(const Region&)=delete;
};
struct Grid {
    const int16_t* org;
    const int16_t* ref;
    ptrdiff_t srcPitch,refPitch;
    unsigned w,h,columns,lines,step,shift,precision;
    int poc;
    unsigned ctu=0;
    const int16_t* frame=nullptr;
    unsigned fw=0,fh=0;
    int refPOC=0;
    uint32_t seed=UINT32_MAX;
    uint32_t xb[769]{},yb[769]{},price[129]{};
};
struct Stats {
    uint64_t grids=0,candidates=0,inputBytes=0,outputBytes=0,peak=0;
    std::array<uint64_t,2> probes{},better{},correct{};
    uint64_t ahead=0,usedAhead=0;
    uint64_t uploads=0,residentGrids=0;
    uint64_t distinctBatches=0,paddedSaved=0;
    uint64_t planned=0,parallelPictures=0,regional=0;
    uint64_t guesses=0,multi=0,regions=0,bypass=0,frames=0;
    uint64_t pruned=0,parallel=0;
    uint64_t saved=0,hits=0,misses=0;
    uint64_t audited=0,mismatch=0;
    std::array<uint64_t,6> histogram{};
    double waitedMs=0;
    bool timeline=false,wave=false,local=false,failed=false,cached=false;
};
// Immutable while VVenC workers are alive.
inline bool dense=false;
inline bool overlap=false;
inline std::atomic<uint64_t> prefixWork{0};
inline bool fastRaster=false,inter=false,resident=false;
inline bool hierarchical=false;
inline bool active=false,audit=false;
inline unsigned slots=1,batchLimit=16;
inline unsigned threshold=512,limit=4096;
unsigned currentCTU();
void reset();
struct Session { Session();~Session();void finish();Session(const Session&)=delete; };
Stats snapshot();
struct Answer {unsigned index=0,sad=0,total=0; std::vector<uint32_t> costs;};
inline unsigned perPicture=0;
struct History {
    std::atomic<uint64_t> cpu{0},gpu{0},sampled{0},completed{0},routedCPU{0};
    static void update(std::atomic<uint64_t>& value,uint64_t ns){
        auto old=value.load(std::memory_order_relaxed);
        value.store(old?(7*old+ns)/8:ns,std::memory_order_relaxed);
    }
};
inline History latency[5];
inline unsigned band(uint64_t pixels){
    return pixels<262144?0:pixels<1048576?1:pixels<4194304?2:pixels<16777216?3:4;
}
bool fiberPicture(int poc);
bool chooseDevice(unsigned bucket,int poc);
bool eligible(unsigned count,int poc);
struct Request {
    const Grid& g;
    Answer* answer;
    bool done=false,valid=false,pending=false;
    std::atomic<bool> fence{false};
    void* host=nullptr;
    void (*notify)(void*)=nullptr;
    void signal(){
        done=true;
        fence.store(true,std::memory_order_release);
        if(notify)notify(host);
    }
    Request(const Grid& grid,Answer& result):g(grid),answer(&result){}
    Request(const Request&)=delete;
    ~Request();
    bool launch();
    bool consume();
};
struct Plan {
    Grid job;
    Answer answer;
    Request request;
    explicit Plan(const Grid& in):job(in),request(job,answer){}
};
void sample(unsigned kind,bool better,bool correct);
void predicted(bool used);
void checked(unsigned n,unsigned wrong);
}
