#pragma once
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <chrono>
#include <algorithm>
#include <emmintrin.h>

namespace rd30 {
using Clock=std::chrono::steady_clock;
inline bool enabled=false,measure=false,rotate=false;
inline uint64_t pairs=0,peerBytes=0,peerJobs=0,dualPending=0;
inline std::atomic<uint64_t> ctus{0},stalled{0},polls[4]{},elapsed[4]{},changes{0},encodeNs{0},slowest{0};
inline std::atomic<uint64_t> planNs{0},planWaits{0},reuse{0},tiles{0},related{0},hints{0},same{0},mismatch{0};
inline uint64_t ns(Clock::time_point since,Clock::time_point until){
    return std::chrono::duration_cast<std::chrono::nanoseconds>(until-since).count();
}
inline void reset(bool active,bool profile){
    enabled=active;measure=profile;rotate=active&&!std::getenv("VVC_STRICT30");
    pairs=peerBytes=peerJobs=dualPending=0;
    ctus=stalled=changes=encodeNs=slowest=planNs=planWaits=reuse=tiles=related=hints=same=mismatch=0;
    for(int i=0;i<4;i++)polls[i]=elapsed[i]=0;
}
// A CTU is claimed exclusively by the pool before its ready callback runs.
// These intervals include scheduling delay, not time spent asleep by a worker.
struct Wait {
    Clock::time_point since{},first{},start{};
    int last=-1;
    unsigned counts[4]{};
    void block(int reason){
        if(!measure||start!=Clock::time_point{})return;
        ++counts[reason];
        if(last==reason)return;
        const auto now=Clock::now();
        if(last>=0){elapsed[last]+=ns(since,now);++changes;}
        else first=now;
        last=reason;since=now;
    }
    void begin(){
        if(!measure)return;
        start=Clock::now();
        if(last<0)return;
        elapsed[last]+=ns(since,start);
        auto delay=ns(first,start),old=slowest.load();
        while(old<delay&&!slowest.compare_exchange_weak(old,delay)){}
        ++stalled;
        for(int i=0;i<4;i++)if(counts[i])polls[i]+=counts[i];
    }
    void end(){
        if(!measure)return;
        encodeNs+=ns(start,Clock::now());++ctus;
        *this=Wait{};
    }
};
// One worker-local entry per aligned 16x16 tile for each reference list.
// The key includes the absolute picture position and the owning CTU epoch.
// Only reference zero, integer zero displacement, ordinary unweighted inter.
struct Tile {uint64_t epoch;int x,y,w,h;uint32_t sse[3];};
struct Scratch {
    uint64_t epoch=0,hits=0,misses=0,cross=0,visits=0,repeated=0;
    Tile tile[2][64]{};
    const uint16_t* decisions=nullptr;
    int owner=-1,poc=-1,pitch=0,rows=0,prev=-1;
    unsigned packed=0;
    void begin(int id){
        owner=id;++epoch;hits=misses=cross=visits=repeated=0;prev=-1;poc=-1;decisions=nullptr;
    }
    void flush(){
        if(hits)reuse+=hits;
        if(misses)tiles+=misses;
        if(cross)related+=cross;
        if(visits)hints+=visits;
        if(repeated)same+=repeated;
        decisions=nullptr;poc=-1;owner=-1;
    }
};
inline thread_local Scratch scratch{};
template<class Buffer>
inline uint32_t square(const Buffer& p,int x,int y,int n){
    __m128i sum=_mm_setzero_si128();
    for(int j=0;j<n;j++){
        const auto* row=p.buf+(y+j)*p.stride+x;
        for(int i=0;i<n;i+=8){
            const auto a=_mm_loadu_si128(reinterpret_cast<const __m128i*>(row+i));
            sum=_mm_add_epi32(sum,_mm_madd_epi16(a,a));
        }
    }
    sum=_mm_add_epi32(sum,_mm_srli_si128(sum,8));
    return uint32_t(_mm_cvtsi128_si32(_mm_add_epi32(sum,_mm_srli_si128(sum,4))));
}
template<class Buffers>
inline void distortion(int list,int x,int y,int w,int h,const Buffers& p,uint64_t sums[3]){
    auto& s=scratch;
    for(int j=0;j<h;j+=16)for(int i=0;i<w;i+=16){
        auto& t=s.tile[list][(((y+j)>>4)&7)*8+(((x+i)>>4)&7)];
        if(t.epoch==s.epoch&&t.x==x+i&&t.y==y+j){
            ++s.hits;
            if(t.w!=w||t.h!=h)++s.cross;
        }else{
            ++s.misses;
            t={s.epoch,x+i,y+j,w,h,{square(p[0],i,j,16),square(p[1],i/2,j/2,8),square(p[2],i/2,j/2,8)}};
        }
        for(int c=0;c<3;c++)sums[c]+=t.sse[c];
    }
}
}
