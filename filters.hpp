#pragma once
#include <atomic>
#include <array>
#include <algorithm>
#include <memory>
#include <chrono>
#include <mutex>
#include <cstdint>
#include <vector>
#include <cstring>
namespace filters {
enum Kind { Fraction=1, Dmvr=2, Transform=3, Sao=4, Tr16, Tr32, Alf, Offset, Subpel, SaoAll, Cov17, Size };
struct StripeStats {
    uint64_t batches=0,blocks=0,candidates=0,peak=0,uploaded=0,read=0,legacy=0;
    bool local=false;
    double dispatchMs=0;
};
struct StripePolicy {
    std::mutex mutex;
    std::atomic<unsigned> pending{0},stride{1},busy{0};
    unsigned samples=0;
    double cpu=0,gpu=0;
    void reset(){pending=0;stride=1;busy=0;samples=0;cpu=gpu=0;}
    void observe(double host,double device){
        std::lock_guard<std::mutex> lk(mutex);
        // Ignore the first pipeline creation. Hysteresis limits oscillation.
        if(samples++){
            double weight=samples==2?1.:0.25;
            cpu+=weight*(host-cpu);gpu+=weight*(device-gpu);
            if(samples>=4){
                if(gpu>cpu*3)stride=16384;
                else if(gpu>cpu*1.1)stride=1024;
                else if(gpu<cpu*0.93)stride=1;
            }
        }
    }
};
inline StripePolicy stripePolicy;
inline bool narrowStripe=false;
inline StripeStats stripes;
inline std::atomic<unsigned> stripeLimit{0},stripeIssued{0},stripeErrors{0};
inline std::atomic<uint64_t> stripeChecked{0};
bool refine(const std::vector<int16_t>&,unsigned,std::vector<int>&);
inline bool dynamicMode=false;
inline bool classic=false;
inline bool fuse=false;
inline std::atomic<uint64_t> quantLevels{0},quantUsed{0},quantErrors{0};
struct QuantBlock {
    int scale=0,shift=0,bias=0;
    bool nonzero=false;
    std::vector<int> coeff;
};
inline thread_local QuantBlock* quant=nullptr;
struct QuantScope {
    QuantBlock block;
    QuantBlock* previous=quant;
    QuantScope(){quant=nullptr;}
    ~QuantScope(){quant=previous;}
};
// Worker-private counters are reduced only after all encoder threads join.
struct alignas(64) Counts { std::array<uint64_t,((Size+7)/8)*8> total{}; };
inline std::mutex countsMutex;
inline std::vector<std::unique_ptr<Counts>> counts;
inline uint64_t pass=0;
inline void beginPass(){counts.clear();++pass;}
inline uint64_t localCount(unsigned kind){
    thread_local uint64_t last=0;
    thread_local Counts* local=nullptr;
    if(!local||last!=pass){
        std::lock_guard<std::mutex> lk(countsMutex);
        counts.emplace_back(std::make_unique<Counts>());
        local=counts.back().get();last=pass;
    }
    return ++local->total[kind];
}
inline uint64_t totalCount(unsigned kind){
    uint64_t sum=0;
    for(auto& worker:counts)sum+=worker->total[kind];
    return sum;
}
struct Meter {
    std::atomic<unsigned> eligible{0},samples{0};
    std::atomic<bool> preferGpu{true};
    std::mutex gate;
    double cpuNs=0,gpuNs=0;
    unsigned period=32768;
    std::atomic<unsigned> cooldown{1};
    void observe(double gpu,double cpu){
        std::lock_guard<std::mutex> lock(gate);
        auto n=samples.load();
        // Exclude first-use initialization. Use an EWMA so later probes
        // can change the decision when contention or block size changes.
        if(n){
            double weight=n<8?1.0/n:0.25;
            cpuNs+=weight*(cpu-cpuNs);
            gpuNs+=weight*(gpu-gpuNs);
            if(n>=7){
                cooldown.store(gpuNs>cpuNs*8?16u:gpuNs>cpuNs*2?4u:1u,std::memory_order_relaxed);
                preferGpu.store(gpuNs<cpuNs*0.95);
            }
        }
        samples.store(n+1);
    }
    std::atomic<unsigned> issued{0};
    std::atomic<uint64_t> values{0},checked{0},errors{0};
    unsigned limit=0;
    double ms=0,shaderMs=0;
    std::atomic<uint64_t> waitNs{0};
    void reset(unsigned n){limit=n;waitNs=0;shaderMs=0;cooldown=1;eligible=0;preferGpu=true;samples=0;cpuNs=gpuNs=0;issued=0;values=0;checked=0;errors=0;ms=0;}
    void check(int a,int b){++checked;if(a!=b)++errors;}
};
inline Meter meters[Size];
inline bool audit=false,group173=false,defer173=false;
void verify173(Kind k,std::vector<int16_t> data,unsigned x,unsigned y,const int* coeff,unsigned size);
inline std::atomic<uint64_t> dmvrWinners{0},dmvrVerified{0};
struct Probe {
    using Clock=std::chrono::steady_clock;
    Meter* target=nullptr;
    Clock::time_point start;
    double cpu=0,gpu=0;
    bool take(Meter& m){
        if(!m.limit || m.issued.load(std::memory_order_relaxed)>=m.limit)return false;
        // Preserve the original schedule as a paired benchmark control.
        auto i=classic?m.eligible.fetch_add(1,std::memory_order_relaxed):localCount(unsigned(&m-meters));
        bool sample=false;
        if(dynamicMode){
            unsigned stride=m.period;
            if(!classic){
                // Each worker probes independently. Cap the per-worker stride
                // so a change in device availability can still be detected.
                stride=std::max(1u,stride/8)*m.cooldown.load(std::memory_order_relaxed);
            }
            sample=m.samples.load(std::memory_order_relaxed)<8 || i%stride==0;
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
void prepareFilters();
bool run(Kind k,const std::vector<int16_t>& src,unsigned x,unsigned y,unsigned groups,std::vector<int>& dst,const Planes* refs=nullptr);
inline void pack(std::vector<int16_t>& data,const int16_t* p,ptrdiff_t pitch,int w,int h){
    auto off=data.size();data.resize(off+w*h);
    for(int i=0;i<h;i++)std::memcpy(data.data()+off+i*w,p+i*pitch,w*2);
}
}

#include "flow.hpp"
