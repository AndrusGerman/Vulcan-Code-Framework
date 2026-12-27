#pragma once
#include "subpel172.hpp"
#include <cstdint>
namespace rd18 {
inline bool enabled=false;
inline unsigned qp=0;

struct Totals {
    uint64_t grids=0,checks=0,errors=0,changed=0,peak=0,frames=0;
    uint64_t choices[4]{};
    bool local=false;
};
inline Totals totals;
inline void start(bool use,int baseQP){
    enabled=use;qp=unsigned(baseQP+12);
    totals={};
}
}
