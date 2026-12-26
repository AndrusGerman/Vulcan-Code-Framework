#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
#include <array>
namespace raster {
struct Grid {
    const int16_t* org;
    const int16_t* ref;
    ptrdiff_t srcPitch,refPitch;
    unsigned w,h,columns,lines,step,shift,precision;
};
struct Stats {
    uint64_t grids=0,candidates=0,inputBytes=0,outputBytes=0,peak=0;
    uint64_t audited=0,mismatch=0;
    std::array<uint64_t,6> histogram{};
    double waitedMs=0;
    bool failed=false,cached=false;
};
// Immutable while VVenC workers are alive.
inline bool active=false,audit=false;
inline unsigned threshold=512,limit=4096;
void reset();
Stats snapshot();
bool evaluate(const Grid&,std::vector<uint32_t>&);
void checked(unsigned n,unsigned wrong);
}
