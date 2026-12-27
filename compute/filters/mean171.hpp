#pragma once
#include <emmintrin.h>
#include <cstdint>
#include <cstddef>
namespace mean171 {
// Default biprediction of two integer positions at the same bit depth.
// avg_epu16 rounds odd sums up, as does the final VVC average.
inline bool apply(const int16_t* a,int as,const int16_t* b,int bs,
                  int16_t* dst,ptrdiff_t pitch,int width,int height,bool check){
    for(int y=0;y<height;y++){
        int x=0;
        for(;x+8<=width;x+=8){
            const auto u=_mm_loadu_si128(reinterpret_cast<const __m128i*>(a+x));
            const auto v=_mm_loadu_si128(reinterpret_cast<const __m128i*>(b+x));
            const auto avg=_mm_avg_epu16(u,v);
            auto* d=reinterpret_cast<__m128i*>(dst+x);
            if(check){
                if(_mm_movemask_epi8(_mm_cmpeq_epi16(avg,_mm_loadu_si128(d)))!=65535)return false;
            }else _mm_storeu_si128(d,avg);
        }
        for(;x<width;x++){
            const int16_t val=int16_t((a[x]+b[x]+1)>>1);
            if(check){if(dst[x]!=val)return false;}
            else dst[x]=val;
        }
        if(y+1<height){a+=as;b+=bs;dst+=pitch;}
    }
    return true;
}
}
