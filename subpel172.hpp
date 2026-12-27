#pragma once
#include <cstdint>
#include <vector>
#include <deque>
#include <mutex>
namespace subpel172 {
// Encoder runs are serialized. Keep counters alive after VVenC destroys
// its workers. Only register once per worker, never lock per block.
struct alignas(64) Counts {
    uint64_t dmvr=0, interior=0, zero=0, grid=0, dc=0, savedMctf=0, transforms=0;
    int64_t savedTr=0;
    uint64_t rdVisits=0,rdPrepared=0,rdReused=0,rdSingle=0;
    uint64_t rdShape[4]{}; // <=4, 8, 16, 32+ (longer side)
};
inline bool active=false, audit=false;
inline unsigned generation=0;
inline std::deque<Counts> workers;
inline std::mutex registry;
inline void begin(bool enable,bool verify){
    workers.clear(); ++generation; active=enable; audit=verify;
}
inline Counts& local(){
    static thread_local unsigned seen=0;
    static thread_local Counts* ptr=nullptr;
    if(seen!=generation || !ptr){
        std::lock_guard<std::mutex> lock(registry);
        workers.emplace_back(); ptr=&workers.back(); seen=generation;
    }
    return *ptr;
}
inline Counts totals(){
    Counts sum{};
    for(auto& c:workers){
        sum.rdVisits+=c.rdVisits;sum.rdPrepared+=c.rdPrepared;sum.rdReused+=c.rdReused;sum.rdSingle+=c.rdSingle;
        for(int k=0;k<4;k++)sum.rdShape[k]+=c.rdShape[k];
        sum.dmvr+=c.dmvr; sum.interior+=c.interior; sum.zero+=c.zero;
        sum.transforms+=c.transforms; sum.grid+=c.grid; sum.dc+=c.dc; sum.savedMctf+=c.savedMctf; sum.savedTr+=c.savedTr;
    }
    return sum;
}
// Center is a minimum. For 10-bit DMVR blocks of at most 16x16,
// 8*abs(a-b) fits in 32 bits. Division truncates toward zero.
// A one-sided tie gives +/-8, two ties give zero.
inline int axis(int a,int c,int b){
    int den=a+b-2*c;
    return den ? (8*(a-b))/den : 0;
}
}
