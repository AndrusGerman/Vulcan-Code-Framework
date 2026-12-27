#pragma once
#include <atomic>
#include <cstdint>
namespace rd18 {
inline bool enabled=false;
inline unsigned qp=0;
inline std::atomic<uint64_t> prepared{0},reused{0},visits{0};
struct Totals {
    uint64_t grids=0,checks=0,errors=0,changed=0,peak=0,frames=0;
    uint64_t choices[4]{};
};
inline Totals totals;
inline void start(bool use,int baseQP){
    enabled=use;qp=unsigned(baseQP+12);
    totals={};prepared=reused=visits=0;
}
}
