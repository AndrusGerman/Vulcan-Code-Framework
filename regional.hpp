#pragma once
#include "bounds.hpp"
#include "resident.hpp"
#include "multi.hpp"
#include <atomic>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <vector>
namespace regional {
struct Pixels {
    uint64_t pairs=0,full=0,calls=0,early=0;
};
inline thread_local Pixels* meter=nullptr;
inline void measured(int w,int y,int rows,int step){
    if(auto* m=meter){
        unsigned n=(y+step-1)/step,all=(rows+step-1)/step;
        m->pairs+=4ull*w*n;m->full+=4ull*w*all;m->calls++;m->early+=n<all;
    }
}
struct Counts {
    std::atomic<uint64_t> pairs{0},full{0},calls{0},early{0};
    void add(const Pixels& p){pairs+=p.pairs;full+=p.full;calls+=p.calls;early+=p.early;}
    void clear(){pairs=full=calls=early=0;}
};
inline Counts actual,control;
inline bool pixels=false;
using Clock=std::chrono::steady_clock;
inline int64_t ns(Clock::time_point t){
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-t).count();
}
inline bool active=false,device=false,audit=false,study=false,retain=false;
struct alignas(64) Variant {
    std::atomic<uint64_t> count{0},tight{0},time{0},faster{0},quartets{0},exact{0};
    std::atomic<uint64_t> idealGroups{0},improvable{0};
    void clear(){count=tight=time=faster=quartets=exact=idealGroups=improvable=0;}
};
inline Variant trials[3][5];
inline uint64_t epoch=0;
inline std::atomic<uint64_t> samples{0},wins{0},misses{0},hits{0},pairedErrors{0},snapshots{0},bound{0},peak{0};
inline std::atomic<int64_t> plain{0},seeded{0},host{0},dispatch{0};
inline unsigned period=8,changes=0;
inline void reset(bool on,bool gpu,bool verify){
    ++epoch;actual.clear();control.clear();
    for(auto& group:trials)for(auto& v:group)v.clear();
    active=on;device=gpu;audit=verify;
    samples=wins=misses=hits=pairedErrors=snapshots=bound=peak=0;
    plain=seeded=host=dispatch=0;period=8;changes=0;
}
struct Schedule {
    std::vector<int16_t> previous;
    int next=0;
    int64_t lastCost=0,lastGain=0;
    uint64_t measured=0;
    template<class Plane,class Send>void feed(int poc,const Plane& p,Send send){
        if(!device||poc<next||uint64_t(p.width)*p.height>(1u<<23))return;
        auto t=Clock::now();
        if(poc==next){
            previous.resize(size_t(p.width)*p.height);
            for(int j=0;j<p.height;j++)std::copy_n(p.ptr+j*p.stride,p.width,previous.data()+j*p.width);
        }else{
            send(previous.data());
            ++snapshots;
            // One producer owns the interval. Compare paired search savings
            // with upload and worker time, throttling instead of waiting.
            uint64_t n=samples.load();
            if(!audit&&n>=measured+8){
                int64_t cost=host.load()+dispatch.load();
                int64_t gain=(plain.load()-seeded.load())*64;
                unsigned prior=period;
                if(gain-lastGain>cost-lastCost)period=std::max(4u,period/2);
                else period=std::min(64u,period*2);
                changes+=prior!=period;measured=n;lastCost=cost;lastGain=gain;
            }
            next+=period;
        }
        host+=ns(t);
    }
};
}
