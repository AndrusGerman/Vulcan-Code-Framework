#pragma once
#include <stdint.h>

// Eight fractional units per luma level. Compare a reconstructed-reference
// variance plus MV cost with an estimate from nine spatial SADs. The margin
// is a ranking heuristic, never a lower bound on reconstructed intra RD.
static inline unsigned vkcf_spatial_margin(const uint32_t* map,unsigned capacity,
    unsigned pitch16,unsigned rows16,unsigned x,unsigned y,unsigned width,unsigned height,uint32_t cost){
    if(!map || !pitch16 || !rows16 || pitch16>512 || rows16>512 || cost>=INT32_MAX ||
       width<8 || height<8 || width>256 || height>256 || !x || !y ||
       x>=pitch16*16 || y>=rows16*16 || width>pitch16*16-x || height>rows16*16-y)return 0;
    const unsigned stride=(pitch16+3)/4,tiles=stride*((rows16+3)/4);
    if(capacity<2*pitch16*rows16 || 14*tiles>=pitch16*rows16)return 0;
    unsigned low=255;
    for(unsigned j=y/32;j<=(y+height-1)/32;++j)for(unsigned i=x/32;i<=(x+width-1)/32;++i){
        const unsigned word=map[11*tiles+(j/2)*stride+i/2];
        const unsigned code=(word>>(8*((i&1)+2*(j&1))))&255u;
        if(!code)return 0;
        if(code<low)low=code;
    }
    const uint64_t pixels=(uint64_t)width*height;
    const uint64_t spatial=pixels*low*low;
    const uint64_t inter=(uint64_t)cost*64+16*pixels;
    return inter*4<=spatial?3u:inter*2<=spatial?2u:inter<=spatial?1u:0u;
}

// Once SVT has a valid intra result, require both its real error and a
// spatial estimate for every 32x32 region to beat the motion cost.
// A zero code is valid only when the whole 64x64 tile exists.
static inline unsigned vkcf_motion_margin(const uint32_t* map,unsigned capacity,
    unsigned pitch16,unsigned rows16,unsigned x,unsigned y,unsigned width,unsigned height,
    uint32_t cost,uint64_t dist){
    if(!map || !pitch16 || !rows16 || pitch16>512 || rows16>512 || cost>=INT32_MAX || dist>=INT32_MAX ||
       width<8 || height<8 || width>256 || height>256 || x<32 || y<32 ||
       x>=pitch16*16 || y>=rows16*16 || width>pitch16*16-x || height>rows16*16-y)return 0;
    const unsigned stride=(pitch16+3)/4,tiles=stride*((rows16+3)/4);
    if(capacity<2*pitch16*rows16 || 14*tiles>=pitch16*rows16)return 0;
    unsigned peak=0;
    for(unsigned j=y/32;j<=(y+height-1)/32;++j)for(unsigned i=x/32;i<=(x+width-1)/32;++i){
        const unsigned word=map[11*tiles+(j/2)*stride+i/2];
        const unsigned code=(word>>(8*((i&1)+2*(j&1))))&255u;
        if(code==255)return 0;
        if(code>peak)peak=code;
    }
    const uint64_t pixels=(uint64_t)width*height;
    const uint64_t estimate=pixels*(peak+1)*(peak+1);
    const uint64_t actual=dist*256+pixels*64;
    const uint64_t intra=actual>estimate?actual:estimate;
    const uint64_t motion=(uint64_t)cost*256;
    return motion>=4*intra?6u:motion>=2*intra?5u:2*motion>=3*intra?4u:0u;
}
