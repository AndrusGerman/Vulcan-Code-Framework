#pragma once
#include <stdint.h>
#include <string.h>

// The TIP shader publishes [sum A, SSE A, sum B, SSE B] for each 8x8.
// Identity includes stride because pooled images may have different padding.
static inline int vkcf_origin_query(const uint32_t* map,unsigned capacity,unsigned width,unsigned height,
        unsigned x,unsigned y,unsigned w,unsigned h,const uint16_t* src,unsigned ss,
        const uint16_t* rec,unsigned rs,unsigned mode,VkcfCenterQuery* q){
    if(!map||!q||!src||!rec||!mode||mode>2||!width||!height||width>8192||height>8192||
       ((width|height)&15u)||ss<width||rs<width||!w||!h||w>256||h>256||
       ((x|y|w|h)&7u)||x>=width||y>=height||w>width-x||h>height-y)return 0;
    const unsigned cells=(width/16)*(height/16);
    if(capacity<1+VKCF_MOMENT_WORDS+19*cells)return 0;
    const uint32_t* header=map+2*cells;
    if((header[0]&0xffffff40u)!=(VKCF_RECON_TAG|VKCF_MOMENTS_PRESENT))return 0;
    VkcfMomentSource id;
    memcpy(&id,header+1+cells,sizeof(id));
    if(id.plane[0]!=(uintptr_t)src || id.stride[0]!=ss)return 0;
    unsigned k=1;
    while(k<=2 && (id.plane[k]!=(uintptr_t)rec || id.stride[k]!=rs))++k;
    if(k>2)return 0;
    q->index=NULL;
    q->stride=width/8;
    q->step=4;
    q->base=header+1+cells+VKCF_MOMENT_WORDS+4*((y/8)*q->stride+x/8)+2*(k-1);
    q->columns=w/8;
    q->rows=h/8;
    q->taps=0;
    q->audit=mode==2;
    return 1;
}

// Keep both moments unrounded until the entire prediction is covered.
static inline unsigned vkcf_origin_cost(const VkcfCenterQuery* q,unsigned* sse){
    int64_t sum=0;
    uint64_t squares=0;
    for(unsigned j=0;j<q->rows;j++){
        const uint32_t* row=q->base+j*q->stride*4;
        for(unsigned i=0;i<q->columns;i++){
            sum+=(int32_t)row[4*i];
            squares+=row[4*i+1];
        }
    }
    sum=(sum+2)>>2;
    *sse=(unsigned)((squares+8)>>4);
    const int64_t variance=(int64_t)*sse-sum*sum/(64*q->columns*q->rows);
    return variance>0?(unsigned)variance:0;
}
