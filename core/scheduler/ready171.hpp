#pragma once
#include <atomic>
#include <cstdint>
namespace ready171 {
// Slots never point into a picture owned by another thread. Collisions can
// only invalidate an entry early. A token never grants permission to run.
inline std::atomic<uint32_t> epochs[16384]{};
inline thread_local uint64_t blocked=0;
inline uint32_t bucket(const void* p){
    const auto addr=reinterpret_cast<uintptr_t>(p);
    return uint32_t(((addr>>2)^(addr>>17))&16383);
}
inline bool unchanged(uint64_t token){
    return token && epochs[token&16383].load(std::memory_order_acquire)==uint32_t(token>>32);
}
template<class State,class Phase>
inline bool waiting(const State& state,Phase phase,bool watch){
    if(state.load()>phase)return false;
    if(watch){
        const auto key=bucket(&state);
        const uint64_t epoch=epochs[key].load(std::memory_order_acquire);
        // Ensure the dependency is still blocked after observing its epoch.
        if(state.load()>phase)return false;
        blocked=(epoch<<32)|0x4000u|key;
    }
    return true;
}
struct Notify {
    const void* p;
    ~Notify(){if(p)epochs[bucket(p)].fetch_add(1,std::memory_order_release);}
};
}
