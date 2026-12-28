#pragma once
#include "hooks.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <vector>

namespace vkcf::av2 {
// One instance per encoder. Worker threads touch only requests; the producer
// rotates history and writes the cache under the session's field lock.
struct ReconWindow {
    static constexpr unsigned maxTiles=2*256*256, words=maxTiles/64, slots=6;
    std::array<std::atomic<uint64_t>,words> requests;
    std::array<uint64_t,words> last{},older{};
    struct Entry {
        const uint16_t* data=nullptr;
        unsigned stride=0,view=0;
        uint64_t poc=0,stamp=0;
    };
    Entry cache[slots]{};
    uint64_t clock=0,hits=0,copies=0,potential=0,empty=0,resident=0;
    std::atomic<uint64_t> queries{0};
    std::vector<uint32_t> jobs;
    ReconWindow(){for(auto& w:requests)w.store(0,std::memory_order_relaxed);}
    static unsigned bytes(unsigned w,unsigned h){
        return slots*2*w*h+4*2*(w/32)*(h/32);
    }
    void reset(){
        clock=0;
        for(auto& e:cache)e={};
        last.fill(0);older.fill(0);
        for(auto& w:requests)w.store(0,std::memory_order_relaxed);
    }
    void mark(unsigned start,unsigned pitch,unsigned columns,unsigned rows){
        ++queries;
        for(unsigned r=0;r<rows;r++)for(unsigned c=0;c<columns;c++){
            const unsigned i=start+r*pitch+c;
            if(i<maxTiles)requests[i/64].fetch_or(uint64_t(1)<<(i%64),std::memory_order_relaxed);
        }
    }
    // The picture owns its immutable offset table followed by packed moments.
    // Misses have offset zero and must use SVT's normal predictor.
    unsigned plan(unsigned nx,unsigned ny,unsigned refs,uint32_t* offsets,bool dense){
        ++clock;
        const unsigned plane=nx*ny,total=plane*refs;
        potential+=total;
        jobs.clear();
        jobs.reserve(total);
        std::fill_n(offsets,total,0u);
        for(unsigned k=0;k<(total+63)/64;k++){
            const uint64_t now=requests[k].exchange(0,std::memory_order_relaxed);
            uint64_t mask=dense||clock<=2?~uint64_t(0):now|last[k]|older[k];
            older[k]=last[k];last[k]=now;
            for(unsigned b=0;mask&&b<64;b++,mask>>=1){
                unsigned i=k*64+b;
                if(!(mask&1)||i>=total)continue;
                offsets[i]=total+34*unsigned(jobs.size());
                jobs.push_back(((i/plane)<<16)|(((i%plane)/nx)<<8)|(i%nx));
            }
        }
        if(jobs.empty())++empty;
        return unsigned(jobs.size());
    }
    static void copy(uint16_t* dst,const VkcfCenterPlane& src,unsigned w,unsigned h){
        if(src.stride==w)std::memcpy(dst,src.data,2*w*h);
        else for(unsigned y=0;y<h;y++)std::memcpy(dst+y*w,src.data+y*src.stride,2*w);
    }
    unsigned upload(uint16_t* dst,const VkcfCenterPlane& src,unsigned w,unsigned h){
        // SVT recycles picture buffers. Require frame identity as well as address.
        for(unsigned i=0;i<slots;i++){
            auto& e=cache[i];
            if(e.data==src.data&&e.stride==src.stride&&e.view==src.view&&e.poc==src.poc){
                e.stamp=clock;
                ++hits;
                return i;
            }
        }
        unsigned slot=0;
        for(unsigned i=1;i<slots;i++)if(cache[i].stamp<cache[slot].stamp)slot=i;
        copy(dst+slot*w*h,src,w,h);
        cache[slot]={src.data,src.stride,src.view,src.poc,clock};
        ++copies;
        return slot;
    }
};
}
