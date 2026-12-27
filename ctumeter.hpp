#pragma once
#include "profile.hpp"
#include "rd30.hpp"
#include <algorithm>
namespace ctumeter {
struct Sample {int poc,addr,reason;unsigned polls;double wait,encode;};
inline std::mutex lock;
inline std::vector<Sample> records;
inline unsigned long long total=0;
inline double waited=0,encoded=0;
inline uint64_t reasons[4]{};
inline void reset(){
    records.clear();total=0;waited=encoded=0;
    for(auto& n:reasons)n=0;
}
struct Task {
    rd30::Wait dep;
    trace::Clock::time_point first{};
    unsigned polls=0;
    int reason=-1;
    bool blocked(int why){
        dep.block(why);
        if(trace::active){
            if(!polls++){first=trace::Clock::now();reason=why;}
        }
        return false;
    }
    void finish(int poc,int addr,trace::Clock::time_point start){
        auto t=trace::elapsed(start);
        double w=polls?std::chrono::duration<double,std::milli>(start-first).count():0;
        std::lock_guard<std::mutex> hold(lock);
        ++total;waited+=w;encoded+=t;
        if(reason>=0)++reasons[reason];
        // Cap retained examples on long encodes; the totals cover every CTU.
        if(records.size()<131072)records.push_back({poc,addr,reason,polls,w,t});
        polls=0;reason=-1;
    }
};
}
