#pragma once
#include "hooks.h"
#include "../../compute/motion/search.hpp"
#include <array>
#include <algorithm>
#include <cstring>
#include <cstdint>

namespace vkcf::av2 {
struct Dip {
    static constexpr unsigned matrixBytes=6*11*64*sizeof(uint16_t);
    vk::UniquePipeline pipe;
    std::array<uint16_t,6*11*64> weights{};
    explicit Dip(compute::Search& g,const void* matrix){
        static const uint32_t shader[]=
#include "av2_dip.inc"
        ;
        pipe=compute::kernel(*g.device,*g.layout,shader,sizeof(shader));
        std::memcpy(weights.data(),matrix,matrixBytes);
    }
    static unsigned words(unsigned w,unsigned h){
        unsigned count=0,bw,bh;
        for(unsigned i=0;vkcf_dip_shape(i,&bw,&bh);i++)count+=(w/bw)*(h/bh);
        return count;
    }
    // Input is the existing PA surface. The ME results and the new
    // rankings never overlap in the output storage buffer.
    void record(compute::Search& g,unsigned src,unsigned w,unsigned h,unsigned matrix,unsigned dest){
        std::memcpy(static_cast<uint8_t*>(g.input.ptr)+matrix,weights.data(),matrixBytes);
        auto stage=vk::PipelineBindPoint::eCompute;
        g.cb.bindPipeline(stage,*pipe);
        g.cb.bindDescriptorSets(stage,*g.layout,0,1,&g.ds,0,nullptr);
        unsigned bw,bh;
        for(unsigned i=0;vkcf_dip_shape(i,&bw,&bh);i++){
            unsigned nx=w/bw,ny=h/bh;
            if(!nx||!ny)continue;
            const uint32_t pc[]={src/4,w,h,matrix/4,dest,bw,bh};
            g.cb.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),pc);
            g.cb.dispatch(nx,ny,1);
            dest+=nx*ny;
        }
    }
    // Scalar reference in the original fixed point convention. Output
    // positions are transposed explicitly, independently of the GPU code.
    unsigned reference(const VkcfMePlane& p,unsigned w,unsigned h,unsigned x,unsigned y,
                       unsigned bw,unsigned bh)const{
        if(!x||!y)return 0;
        auto sample=[&](unsigned u,unsigned v){return int(p.data[std::min(v,h-1)*p.stride+std::min(u,w-1)]);};
        int features[2][11]={};
        for(unsigned flip=0;flip<2;flip++){
            auto f=features[flip];
            f[0]=sample(x-1,y-1);
            for(unsigned axis=0;axis<2;axis++){
                bool left=(axis!=flip);
                unsigned n=(left?bh:bw)/4;
                for(unsigned r=0;r<5;r++){
                    int acc=n/2;
                    for(unsigned j=0;j<n;j++){
                        unsigned t=n*r+j;
                        acc+=left?sample(x-1,y+t):sample(x+t,y-1);
                    }
                    f[r<4?1+axis*4+r:9+axis]=acc/int(n);
                }
            }
        }
        int mean=4;
        for(int i=1;i<=8;i++)mean+=features[0][i];
        unsigned dc=0;
        std::array<unsigned,12> order{};
        for(unsigned i=0;i<64;i++){
            int pixel=sample(x+(i%8+1)*(bw/8)-1,y+(i/8+1)*(bh/8)-1);
            dc+=std::abs(pixel-mean/8);
            for(unsigned m=0;m<12;m++){
                unsigned row=m<6?i:(i%8)*8+i/8;
                int acc=2048,sum=0;
                for(unsigned k=0;k<11;k++){
                    int f=features[m/6][k];
                    acc+=4*weights[((m%6)*11+k)*64+row]*f;sum+=f;
                }
                order[m]+=16*std::abs(pixel-std::clamp((acc>>12)-sum,0,255));
            }
        }
        for(unsigned i=0;i<12;i++)order[i]+=i;
        std::partial_sort(order.begin(),order.begin()+4,order.end());
        unsigned v=(order[0]&15)<<24;
        if(dc<=order[0]/16)v|=1u<<28;
        for(unsigned i=0;i<4;i++)v|=(i<2?4097u:4096u)<<(order[i]&15);
        return v;
    }
    unsigned verify(const VkcfMePlane& p,unsigned w,unsigned h,const uint32_t* votes)const{
        unsigned bad=0,bw,bh;
        for(unsigned i=0;vkcf_dip_shape(i,&bw,&bh);i++)
            for(unsigned y=0;y+bh<=h;y+=bh)for(unsigned x=0;x+bw<=w;x+=bw)
                bad+=*votes++!=reference(p,w,h,x,y,bw,bh);
        return bad;
    }
};
}
