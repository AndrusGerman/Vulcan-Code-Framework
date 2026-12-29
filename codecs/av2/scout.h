#pragma once
#include <stdint.h>

// A zero nibble or a change of class vetoes the whole block. For a flat
// response, also require agreement with the actual inherited ME vector.
static inline unsigned vkcf_scout_grade(const uint32_t *map,unsigned capacity,unsigned pitch,unsigned rows,
        unsigned x,unsigned y,unsigned w,unsigned h,unsigned ref,int vx,int vy){
    if(!map||!pitch||!rows||pitch>512||rows>512||ref>=7||w<16||h<16||w>256||h>256||w*h<=1024||
       x>=pitch*16||y>=rows*16||w>pitch*16-x||h>rows*16-y)return 0;
    const unsigned nx=(pitch+3)/4,nt=nx*((rows+3)/4);
    if(pitch*rows<=15*nt||capacity<2*pitch*rows)return 0;
    unsigned grade=0;
    for(unsigned j=y/64;j<=(y+h-1)/64;j++)for(unsigned i=x/64;i<=(x+w-1)/64;i++){
        unsigned t=j*nx+i;
        unsigned g=(map[14*nt+t]>>(4*ref))&15;
        if(!g||g>6||(grade&&((grade>3)!=(g>3))))return 0;
        const uint32_t anchor=map[nt+7*t+ref];
        if(anchor==UINT32_MAX)return 0;
        if(g>3){
            const int ax=(int)(anchor&511)-256,ay=(int)((anchor>>9)&511)-256;
            if(vx<ax-8||vx>ax+8||vy<ay-8||vy>ay+8)return 0;
        }
        if(!grade||g<grade)grade=g;
    }
    return grade;
}
static inline unsigned vkcf_scout_select(unsigned mode,unsigned grade,unsigned layer,unsigned ref){
    if(!mode||mode>6||!grade||grade>6||!layer||layer>7||ref>=7)return 0;
    const unsigned width=(mode-1)/2;
    if(grade<=3)return grade>=3-width && (width>=1 || ref>=2);
    return grade>=6-width && layer>=3-width;
}
