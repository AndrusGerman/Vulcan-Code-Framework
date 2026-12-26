#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <chrono>
#include <mutex>
#include <vector>
#include <string>
namespace trace {
using Clock=std::chrono::steady_clock;
inline double elapsed(Clock::time_point t){return std::chrono::duration<double,std::milli>(Clock::now()-t).count();}
enum Step {
#include "stages.inc"
    Count
};
struct Meter {uint64_t calls=0;int64_t ns=0;};
using Table=std::array<Meter,Count>;
inline std::mutex guard;
inline std::vector<std::unique_ptr<Table>> registry;
inline bool active=false;
inline int generation=0;
inline void start(bool on){
    // Only reset after the preceding encoder and its workers have closed.
    registry.clear();++generation;active=on;
}
struct Thread {
    int gen=-1;
    Table *data=nullptr;
    Step stage=P_IGNORE;
    Clock::time_point last{};
    Step change(Step s){
        if(gen!=generation){
            std::lock_guard<std::mutex> lk(guard);
            registry.emplace_back(std::make_unique<Table>());
            data=registry.back().get();gen=generation;stage=P_IGNORE;
        }
        auto now=Clock::now();
        auto old=stage;
        if(old!=P_IGNORE)(*data)[old].ns+=std::chrono::duration_cast<std::chrono::nanoseconds>(now-last).count();
        last=now;stage=s;
        return old;
    }
};
inline thread_local Thread local;
inline Step enter(Step s){
    auto old=local.change(s);
    ++(*local.data)[s].calls;return old;
}
struct Scope{
    Step prev;
    Scope(Step s):prev(active?enter(s):P_IGNORE){}
    ~Scope(){if(active)local.change(prev);}
};
inline Table totals(){
    Table t{};
    for(auto& worker:registry)for(int i=0;i<Count;i++){
        t[i].calls+=(*worker)[i].calls;t[i].ns+=(*worker)[i].ns;
    }
    return t;
}
struct Vulkan {
    double setup=0,upload=0,submitWait=0,download=0,device=0;
    uint64_t calls=0,blocks=0,queries=0;
    std::string gpu;
    bool enabled=false,failed=false;
};
inline Vulkan vkdata;
}
#define VV_JOIN2(a,b) a##b
#define VV_JOIN(a,b) VV_JOIN2(a,b)
#define VV_TRACE(stage) ::trace::Scope VV_JOIN(trace_scope_,__LINE__)(::trace::stage)

