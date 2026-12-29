#pragma once
#include <stdint.h>

// Reject partially covered regions and unavailable references. Every
// overlapping tile must agree that a finer search is optional.
static inline unsigned vkcf_response_steps(const uint32_t* map,unsigned capacity,unsigned pitch16,unsigned rows16,
        unsigned x,unsigned y,unsigned width,unsigned height,unsigned ref,unsigned layer){
    if(!map || !pitch16 || !rows16 || pitch16>512 || rows16>512 || ref>=7 ||
       width<16 || height<16 || width>256 || height>256 || width*height<=1024 ||
       x>=pitch16*16 || y>=rows16*16 || width>pitch16*16-x || height>rows16*16-y)return 0;
    const unsigned stride=(pitch16+3)/4,tiles=stride*((rows16+3)/4);
    if(capacity<2*pitch16*rows16 || 14*tiles>=pitch16*rows16)return 0;
    unsigned level=3;
    for(unsigned j=y/64;j<=(y+height-1)/64;++j)for(unsigned i=x/64;i<=(x+width-1)/64;++i){
        const unsigned word=map[11*tiles+j*stride+i];
        if(word>>14)return 0;
        const unsigned vote=(word>>(2*ref))&3;
        if(vote<level)level=vote;
    }
    if(!level || (!layer && level<3))return 0;
    return layer && level>=2 ? 1 : 2;
}

// Packed anchors produced by av2_open_me.comp. The values are signed
// eighth-pixel coordinates biased by 256 and a sampled SAD in the high bits.
static inline int vkcf_phase_pick(const uint32_t* map,unsigned capacity,unsigned pitch16,unsigned rows16,
        unsigned x,unsigned y,unsigned width,unsigned height,unsigned ref,unsigned mode,
        int start_x,int start_y,int* step_x,int* step_y){
    if(!map || ref>=7 || !mode || mode>6 || !pitch16 || !rows16 || pitch16>512 || rows16>512 ||
       width<16 || height<16 || width>256 || height>256 || width*height<=1024 ||
       x>=pitch16*16 || y>=rows16*16 || width>pitch16*16-x || height>rows16*16-y ||
       start_x < -512 || start_y < -512 || start_x>512 || start_y>512)return 0;
    const unsigned stride=(pitch16+3)/4,tiles=stride*((rows16+3)/4);
    if(capacity<2*pitch16*rows16 || 8*tiles>pitch16*rows16)return 0;
    const int radius=mode<=2?4:mode<=4?8:12;
    const unsigned limit=mode<=2?768:mode<=4?1536:3072;
    int sum_x=0,sum_y=0,n=0;
    int min_x=32,max_x=-32,min_y=32,max_y=-32;
    for(unsigned j=y/64;j<=(y+height-1)/64;++j)for(unsigned i=x/64;i<=(x+width-1)/64;++i){
        const uint32_t v=map[tiles+7*(j*stride+i)+ref];
        if((v>>18)>limit || (v & (3u | (3u<<9))))return 0;
        const int dx=(int)(v&511)-256-start_x,dy=(int)((v>>9)&511)-256-start_y;
        if(dx < -radius || dx>radius || dy < -radius || dy>radius)return 0;
        if(dx<min_x)min_x=dx;
        if(dx>max_x)max_x=dx;
        if(dy<min_y)min_y=dy;
        if(dy>max_y)max_y=dy;
        sum_x+=dx;sum_y+=dy;++n;
    }
    if(!n || max_x-min_x>radius-4 || max_y-min_y>radius-4)return 0;
    // Project onto the actual grid, including the phase of the predictor.
    *step_x=sum_x>2*n?4:sum_x < -2*n?-4:0;
    *step_y=sum_y>2*n?4:sum_y < -2*n?-4:0;
    return 1;
}
