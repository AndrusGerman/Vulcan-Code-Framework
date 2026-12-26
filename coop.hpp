#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <unordered_map>
namespace coop {
inline bool enabled=false;
inline unsigned budget=0;
struct Counts {unsigned dmvr=0,sao=0;};
inline std::unordered_map<int,Counts> pictures;
inline std::mutex gate;
inline std::atomic<uint64_t> tzHelp{0},dmvrHelp{0},tzPark{0},dmvrPark{0},cross{0},lead{0};
inline void reset(bool on,unsigned n){
    pictures.clear();enabled=on;budget=n;
    tzHelp=dmvrHelp=tzPark=dmvrPark=cross=lead=0;
}
inline bool claim(int poc,bool dmvr){
    if(!enabled||!budget)return true;
    std::lock_guard<std::mutex> lock(gate);
    auto& c=pictures[poc];
    unsigned& n=dmvr?c.dmvr:c.sao;
    if(n>=budget)return false;
    ++n;return true;
}
struct Assist {
    void* pool=nullptr;
    int worker=0;
    bool (*step)(void*,int)=nullptr;
    uint64_t region=0;
    bool exhausted=false;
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
