#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <unordered_map>
namespace coop {
inline bool enabled=false,sync15=false;
inline std::atomic<uint64_t> suspended{0},resumed{0},blockedNs{0};
inline unsigned budget=0,mask=15;
inline bool adaptive=false;
inline thread_local bool filterPhase=false;
inline std::atomic<uint64_t> queued{0},attempts{0},shared{0},bytes{0},regions{0};
inline bool stage(unsigned bit){return !adaptive||(mask&bit);}
struct Feedback {
    std::atomic<unsigned> limit{0};
    std::atomic<uint64_t> samples{0},ns{0},changes{0};
    void reset(unsigned n){limit=n;samples=ns=changes=0;}
    void latency(uint64_t elapsed){
        if(!adaptive||!budget)return;
        ns+=elapsed;
        const auto n=++samples;
        if(n%16)return;
        auto mean=ns.exchange(0)/16;
        unsigned old=limit.load(),next=old;
        if(mean>80000)next=(old+1)/2;
        else if(mean<20000&&old<budget)next=old+1;
        if(next!=old){limit=next;++changes;}
    }
};
inline Feedback control[3];
struct Counts {unsigned dmvr=0,sao=0;};
inline std::unordered_map<int,Counts> pictures;
inline std::mutex gate;
inline std::atomic<uint64_t> tzHelp{0},dmvrHelp{0},tzPark{0},dmvrPark{0},cross{0},lead{0};
inline void reset(bool on,unsigned n,bool tune,unsigned stages){
    adaptive=on&&tune;mask=stages;
    for(auto& c:control)c.reset(n);
    suspended=resumed=blockedNs=0;
    queued=attempts=shared=bytes=regions=0;
    pictures.clear();enabled=on;budget=n;
    tzHelp=dmvrHelp=tzPark=dmvrPark=cross=lead=0;
}
inline bool claim(int poc,bool dmvr){
    if(!enabled||!budget)return true;
    std::lock_guard<std::mutex> lock(gate);
    auto& c=pictures[poc];
    unsigned& n=dmvr?c.dmvr:c.sao;
    if(n>=(adaptive?control[dmvr?1:2].limit.load():budget))return false;
    ++n;return true;
}
struct Assist {
    void* pool=nullptr;
    int worker=0;
    bool (*step)(void*,int)=nullptr;
    uint64_t region=0;
    bool exhausted=false;
    void (*notify)(void*)=nullptr;
};
inline thread_local Assist local;
struct Scope {
    Assist before=local;
    ~Scope(){local=before;}
};
inline bool help(bool dmvr){
    if(!local.pool||!local.step||!local.step(local.pool,local.worker))return false;
    ++(dmvr?dmvrHelp:tzHelp);
    return true;
}
}
