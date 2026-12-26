#pragma once
#include <atomic>
#include <chrono>
#include <mutex>
#include <cstdint>
#include <vector>
#include <cstring>
namespace filters {
enum Kind { Fraction=1, Dmvr=2, Transform=3, Sao=4, Tr16, Tr32, Alf, Offset, Size };
inline bool dynamicMode=false;
struct Meter {
    std::atomic<unsigned> eligible{0},samples{0};
    std::atomic<bool> preferGpu{true};
    std::mutex gate;
    double cpuNs=0,gpuNs=0;
    unsigned period=32768;
    void observe(double gpu,double cpu){
        std::lock_guard<std::mutex> lock(gate);
        auto n=samples.load();
        // Exclude first-use initialization. Use an EWMA so later probes
        // can change the decision when contention or block size changes.
        if(n){
            double weight=n<8?1.0/n:0.25;
            cpuNs+=weight*(cpu-cpuNs);
            gpuNs+=weight*(gpu-gpuNs);
            if(n>=7)preferGpu.store(gpuNs<cpuNs*0.95);
        }
        samples.store(n+1);
    }
    std::atomic<unsigned> issued{0};
    std::atomic<uint64_t> values{0},checked{0},errors{0};
    unsigned limit=0;
    double ms=0;
    void reset(unsigned n){limit=n;eligible=0;preferGpu=true;samples=0;cpuNs=gpuNs=0;issued=0;values=0;checked=0;errors=0;ms=0;}
    void check(int a,int b){++checked;if(a!=b)++errors;}
};
inline Meter meters[Size];
inline bool audit=false;
struct Probe {
    using Clock=std::chrono::steady_clock;
    Meter* target=nullptr;
    Clock::time_point start;
    double cpu=0,gpu=0;
    bool take(Meter& m){
        if(!m.limit)return false;
        unsigned i=m.eligible.fetch_add(1,std::memory_order_relaxed);
        bool sample=false;
        if(dynamicMode){
            sample=m.samples.load()<8 || i%m.period==0;
            if(!sample&&!m.preferGpu.load())return false;
        }
        if(m.issued.fetch_add(1,std::memory_order_relaxed)>=m.limit)return false;
        if(sample){target=&m;start=Clock::now();}
        return true;
    }
    bool compare()const{return audit||target;}
    void finish(){
        if(target)gpu=std::chrono::duration<double,std::nano>(Clock::now()-start).count();
    }
    ~Probe(){if(target&&cpu>0&&gpu>0)target->observe(gpu,cpu);}
};
struct CpuTime {
    Probe& p;
    Probe::Clock::time_point begin;
    explicit CpuTime(Probe& q):p(q){if(p.target)begin=Probe::Clock::now();}
    ~CpuTime(){if(p.target)p.cpu+=std::chrono::duration<double,std::nano>(Probe::Clock::now()-begin).count();}
};
inline unsigned dispatches[Size]{};
struct Planes {
    const int16_t* data[8]{};
    ptrdiff_t stride[8]{};
    unsigned count=0,w=0,h=0;
    uint64_t generation=0;
};
inline std::atomic<uint64_t> serial{0};
inline bool resident=false;
inline unsigned pyramidLimit=0;
inline std::atomic<unsigned> pyramidJobs{0},pyramidFailures{0};
inline std::atomic<uint64_t> pyramidValues{0},pyramidChecks{0};
inline uint64_t uploaded=0,reused=0;
bool run(Kind k,const std::vector<int16_t>& src,unsigned x,unsigned y,unsigned groups,std::vector<int>& dst,const Planes* refs=nullptr);
inline void pack(std::vector<int16_t>& data,const int16_t* p,ptrdiff_t pitch,int w,int h){
    auto off=data.size();data.resize(off+w*h);
    for(int i=0;i<h;i++)std::memcpy(data.data()+off+i*w,p+i*pitch,w*2);
}
}
