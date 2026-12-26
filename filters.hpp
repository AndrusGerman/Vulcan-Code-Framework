#pragma once
#include <atomic>
#include <cstdint>
#include <vector>
#include <cstring>
namespace filters {
enum Kind { Fraction=1, Dmvr=2, Transform=3, Sao=4, Tr16, Tr32, Alf, Offset, Size };
struct Meter {
    std::atomic<unsigned> issued{0};
    std::atomic<uint64_t> values{0},checked{0},errors{0};
    unsigned limit=0;
    double ms=0;
    bool take(){return limit && issued.fetch_add(1,std::memory_order_relaxed)<limit;}
    void reset(unsigned n){limit=n;issued=0;values=0;checked=0;errors=0;ms=0;}
    void check(int a,int b){++checked;if(a!=b)++errors;}
};
inline Meter meters[Size];
inline bool audit=false;
inline unsigned dispatches[Size]{};
struct Planes {
    const int16_t* data[8]{};
    ptrdiff_t stride[8]{};
    unsigned count=0,w=0,h=0;
    uint64_t generation=0;
};
inline std::atomic<uint64_t> serial{0};
inline bool resident=false;
inline uint64_t uploaded=0,reused=0;
bool run(Kind k,const std::vector<int16_t>& src,unsigned x,unsigned y,unsigned groups,std::vector<int>& dst,const Planes* refs=nullptr);
inline void pack(std::vector<int16_t>& data,const int16_t* p,ptrdiff_t pitch,int w,int h){
    auto off=data.size();data.resize(off+w*h);
    for(int i=0;i<h;i++)std::memcpy(data.data()+off+i*w,p+i*pitch,w*2);
}
}
