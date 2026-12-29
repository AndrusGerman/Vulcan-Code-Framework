#pragma once
#include <cstdint>
namespace vkcf::av2 {
// Every grid word represents four 8x8 motion tests and two confidence
// flags. Truncated 64x64 edge tiles do not carry reliable local flags.
inline unsigned gateRank(unsigned policy,const uint32_t* cells,unsigned pitch,unsigned rows,
                         unsigned x,unsigned y,unsigned w,unsigned h,unsigned layer,bool last){
    const bool rapid=policy>=3;
    if(!policy||policy>4||!cells||pitch>512||rows>512||
       (!last&&layer<(rapid?2u:3u))||w<8||h<8||w>256||h>256||((x|y|w|h)&7u)||
       x>pitch*16||y>rows*16||x+w>(pitch&~3u)*16||y+h>(rows&~3u)*16)return 0;
    unsigned total=0,stable=0,inter=0,clear=0;
    for(unsigned j=y/16;j<=(y+h-1)/16;j++)for(unsigned i=x/16;i<=(x+w-1)/16;i++){
        const unsigned bits=(cells[j*pitch+i]>>10)&63u;
        unsigned mask=15;
        if(i==x/16 && (x&8))mask&=10;
        if(i==(x+w-1)/16 && ((x+w)&8))mask&=5;
        if(j==y/16 && (y&8))mask&=12;
        if(j==(y+h-1)/16 && ((y+h)&8))mask&=3;
        // A tile with no motion support vetoes any shortcut.
        if(!(bits&mask))return 0;
        ++total;
        stable+=(bits&mask)==mask;
        inter+=(bits&16u)!=0;
        clear+=(bits&32u)!=0;
    }
    if(stable*8<total*(rapid?6u:7u)||inter*4<total*(rapid?1u:2u))return 0;
    const bool clean=clear*2>=total;
    const bool pair=clean||(rapid&&inter*4>=3*total);
    const unsigned limit=rapid?(clean?32:16):(clean?8:4);
    return (limit<<8)|(pair?4u:0u)|((policy&1u)?1u:2u);
}
}
