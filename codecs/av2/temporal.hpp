#pragma once
#include "hooks.h"
#include "../../compute/motion/search.hpp"
#include <cstring>
#include <algorithm>

namespace vkcf::av2 {
struct Temporal {
    static constexpr unsigned limit=4;
    static unsigned samples(unsigned w,unsigned h){return w*h*3/2;}
    static unsigned inputBytes(unsigned w,unsigned h){return (limit+1)*(samples(w,h)/16*20);}
    static unsigned outputBytes(unsigned w,unsigned h){
        return samples(w,h)*2+((w+15)/16)*((h+15)/16)*limit*4;
    }
    vk::UniquePipeline pipeline;
    explicit Temporal(compute::Search& g){
        static const uint32_t shader[]=
#include "av2_temporal.inc"
        ;
        pipeline=compute::kernel(*g.device,*g.layout,shader,sizeof(shader));
    }
    uint64_t verified=0,differences=0;
    // Scalar oracle directly on SVT's split planes, independent of our packing.
    void verify(const void* buffer,const VkcfTfPic* pic,unsigned refs,int w,int h,bool chroma){
        auto data=static_cast<const uint16_t*>(buffer);
        auto vectors=static_cast<const uint32_t*>(buffer)+samples(w,h)/2;
        auto read=[&](unsigned f,int c,int x,int y){
            int sub=c!=0;
            x=std::clamp(x,0,(w>>sub)-1);y=std::clamp(y,0,(h>>sub)-1);
            unsigned i=y*pic[f].stride[c]+x;
            return 4*pic[f].hi[c][i]+((pic[f].lo[c][i/4]>>(6-2*(x%4)))&3);
        };
        for(int y=0;y<h;y+=16)for(int x=0;x<w;x+=16){
            const int tile=(y/16)*((w+15)/16)+x/16;
            if(w*h>512*512 && x && y && x+16<w && y+16<h && tile%61)continue;
            int dx[limit],dy[limit],wt[limit];
            for(unsigned r=0;r<refs;r++){
                unsigned best=UINT32_MAX;
                for(int k=0;k<64;k++){
                    int a=2*(k%8-4),b=2*(k/8-4);
                    int sad=std::abs(a)+std::abs(b);
                    for(int j=0;j<16;j+=2)for(int i=0;i<16;i+=2)
                        sad+=std::abs((read(0,0,x+i,y+j)>>2)-(read(r+1,0,x+i+a,y+j+b)>>2));
                    unsigned score=sad*64+(k^36);
                    if(score<best){best=score;dx[r]=a;dy[r]=b;wt[r]=std::max(0,48-sad/8);}
                }
                ++verified;differences+=best!=vectors[tile*refs+r];
            }
            for(int c=0;c<(chroma?3:1);c++){
                int sub=c!=0;
                int base=c?w*h+(c-1)*w*h/4:0;
                for(int j=y>>sub;j<(std::min(y+16,h)>>sub);j++)
                    for(int i=x>>sub;i<(std::min(x+16,w)>>sub);i++){
                        int v=read(0,c,i,j),sum=64*v,den=64;
                        for(unsigned r=0;r<refs;r++){
                            int a=read(r+1,c,i+(dx[r]>>sub),j+(dy[r]>>sub));
                            int weight=wt[r]*std::max(0,32-std::abs(v-a))/32;
                            sum+=a*weight;den+=weight;
                        }
                        ++verified;differences+=(sum+den/2)/den!=data[base+j*(w>>sub)+i];
                    }
            }
        }
    }
    void run(compute::Search& g,unsigned offset,const VkcfTfPic* pic,unsigned refs,unsigned width,unsigned height,
             bool chroma,unsigned* horz,unsigned* vert,bool audit){
        const unsigned size=samples(width,height),nx=(width+15)/16,ny=(height+15)/16;
        struct {uint32_t base,w,h,size,refs,chroma,stage,tiles;} pc{offset/4,width,height,size,refs,chroma,0,nx*ny};
        for(unsigned i=0;i<=refs;i++){
            auto base=static_cast<uint8_t*>(g.input.ptr)+offset+i*(size/16*20);
            unsigned start=0;
            for(unsigned c=0;c<(chroma?3u:1u);c++){
                auto& in=pic[i];
                unsigned w=width>>unsigned(c!=0),h=height>>unsigned(c!=0);
                for(unsigned r=0;r<h;r++){
                    std::memcpy(base+start+r*w,in.hi[c]+r*in.stride[c],w);
                    std::memcpy(base+size+(start+r*w)/4,in.lo[c]+r*(in.stride[c]/4),w/4);
                }
                start+=w*h;
            }
        }
        g.device->resetCommandPool(*g.commands);
        auto cmd=g.cb;
        cmd.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        auto cp=vk::PipelineBindPoint::eCompute;
        cmd.bindPipeline(cp,*pipeline);
        cmd.bindDescriptorSets(cp,*g.layout,0,1,&g.ds,0,nullptr);
        cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),&pc);
        cmd.dispatch(nx,ny,refs);
        auto stage=vk::PipelineStageFlagBits::eComputeShader;
        vk::MemoryBarrier dep(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eShaderRead);
        cmd.pipelineBarrier(stage,stage,{},1,&dep,0,nullptr,0,nullptr);
        pc.stage=1;
        cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),&pc);
        cmd.dispatch(nx,ny,1);
        g.finish();
        if(audit){verify(g.output.ptr,pic,refs,width,height,chroma);return;}
        auto data=static_cast<const uint16_t*>(g.output.ptr);
        for(unsigned c=0;c<(chroma?3u:1u);c++){
            unsigned w=width>>unsigned(c!=0),h=height>>unsigned(c!=0);
            for(unsigned r=0;r<h;r++)std::memcpy(pic->dst[c]+r*pic->stride[c],data+r*w,w*2);
            data+=w*h;
        }
        auto scores=static_cast<const uint32_t*>(g.output.ptr)+size/2;
        for(unsigned i=0;i<nx*ny*refs;i++){
            unsigned code=(scores[i]&63)^36;
            int x=std::abs(int(code%8)-4),y=std::abs(int(code/8)-4);
            *horz+=x>y;*vert+=x<y;
        }
    }
};
}
