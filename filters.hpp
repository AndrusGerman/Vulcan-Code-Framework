#pragma once
#include <atomic>
#include <cstdint>
#include <vector>
#include <cstring>
namespace filters {
enum Kind { Fraction=1, Dmvr=2, Transform=3, Sao=4, Size };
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
bool run(Kind k,const std::vector<int16_t>& src,unsigned x,unsigned y,unsigned groups,std::vector<int>& dst);
inline void pack(std::vector<int16_t>& data,const int16_t* p,ptrdiff_t pitch,int w,int h){
    auto off=data.size();data.resize(off+w*h);
    for(int i=0;i<h;i++)std::memcpy(data.data()+off+i*w,p+i*pitch,w*2);
}
}
