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
    void run(compute::Search& g,unsigned offset,const VkcfTfPic* pic,unsigned refs,unsigned width,unsigned height,
             bool chroma,unsigned* horz,unsigned* vert){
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
