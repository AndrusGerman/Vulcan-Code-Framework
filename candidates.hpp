#pragma once
#include "profile.hpp"
namespace trace {
struct Batches{
    uint64_t single=0,four=0;
};
inline std::vector<std::unique_ptr<Batches>> batches;
// Count only actual SAD kernel invocations from the TZ helper and queue.
inline void sad(bool four){
    if(!active)return;
    static thread_local Batches* data=nullptr;
    static thread_local int gen=-1;
    if(gen!=generation){
        std::lock_guard<std::mutex> lk(guard);
        batches.emplace_back(std::make_unique<Batches>());
        data=batches.back().get();
        gen=generation;
    }
    if(four)++data->four;else ++data->single;
}
inline Batches counts(){
    Batches total;
    for(auto& b:batches){total.single+=b->single;total.four+=b->four;}
    return total;
}
}
