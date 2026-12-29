#pragma once
#include "../../compute/motion/search.hpp"
#include <algorithm>
#include <cstdint>
#include <cstring>

namespace vkcf::av2 {
struct Field {
    unsigned w,h,pitch,plane;
    compute::Search engine;
    bool ready=false;
    unsigned slot=0;
    uint64_t previous=0;
    std::vector<uint8_t> auditReference;
    Field(unsigned width,unsigned height,unsigned extra=0,unsigned minOut=0,bool adjacent=true,unsigned residentStride=0,bool diagnose=false):
        w(width),h(height),pitch((w+3u)&~3u),plane(adjacent?pitch*h:0),
        engine(true,2*plane+extra,std::max(minOut,8*((w+15)/16)*((h+15)/16)),residentStride,diagnose){
        if(!adjacent)return;
        static const uint32_t shader[] =
#include "av2_field.inc"
        ;
        engine.pipeline=compute::kernel(*engine.device,*engine.layout,shader,sizeof(shader));
    }
    static uint32_t scalar(const uint8_t* cur,unsigned stride,const uint8_t* ref,
                           int w,int h,int x,int y){
        int tile[64],gradient=0;
        auto sample=[&](const uint8_t* image,int step,int i,int dx,int dy){
            int row=std::clamp(y+2*(i/8)+dy,0,h-1),col=std::clamp(x+2*(i%8)+dx,0,w-1);
            return int(image[row*step+col]);
        };
        for(int i=0;i<64;i++){
            tile[i]=sample(cur,stride,i,0,0);
            if(i%8)gradient+=std::abs(tile[i]-tile[i-1]);
            if(i>=8)gradient+=std::abs(tile[i]-tile[i-8]);
        }
        unsigned best=ref?UINT32_MAX:0;
        if(ref)for(int c=0;c<64;c++){
            unsigned sad=0;
            for(int i=0;i<64;i++)
                sad+=std::abs(tile[i]-sample(ref,w,i,2*(c%8-4),2*(c/8-4)));
            best=std::min(best,(sad<<6)|(unsigned(c)^36u));
        }
        return (unsigned(std::min(gradient,4095))<<20)|best;
    }
    uint64_t run(const uint8_t* data,unsigned stride,uint64_t frame,uint32_t* out,bool audit,bool& temporal,unsigned treePass){
        auto& g=engine;
        temporal=ready && (frame==previous+1 || previous==frame+1);
        auto dst=static_cast<uint8_t*>(g.input.ptr)+slot*plane;
        for(unsigned y=0;y<h;y++)std::memcpy(dst+y*pitch,data+y*stride,w);
        unsigned nx=(w+15)/16,ny=(h+15)/16;
        struct {uint32_t w,h,pitch,src,ref,temporal,tree;} pc{w,h,pitch/4,slot*plane/4,(slot^1u)*plane/4,temporal,0};
        g.device->resetCommandPool(*g.commands);
        auto cmd=g.cb;
        cmd.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        g.startTiming(compute::Search::Adjacent);
        auto cp=vk::PipelineBindPoint::eCompute;
        cmd.bindPipeline(cp,*g.pipeline);
        cmd.bindDescriptorSets(cp,*g.layout,0,1,&g.ds,0,nullptr);
        cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),&pc);
        cmd.dispatch(nx,ny,1);
        auto stage=vk::PipelineStageFlagBits::eComputeShader;
        vk::MemoryBarrier dependency(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eShaderRead);
        cmd.pipelineBarrier(stage,stage,{},1,&dependency,0,nullptr,0,nullptr);
        pc.tree=1;
        cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),&pc);
        cmd.dispatch((nx+255)/256,(ny+3)/4,1);
        if(treePass>1){
            vk::MemoryBarrier reuse(vk::AccessFlagBits::eShaderWrite,
                                   vk::AccessFlagBits::eShaderRead|vk::AccessFlagBits::eShaderWrite);
            cmd.pipelineBarrier(stage,stage,{},1,&reuse,0,nullptr,0,nullptr);
            pc.tree=treePass;
            cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),&pc);
            cmd.dispatch((nx+511)/512,(ny+7)/8,1);
        }
        g.finish();
        std::memcpy(out,g.output.ptr,nx*ny*8);
        uint64_t mismatches=0;
        if(audit){
            for(unsigned y=0;y<ny;y++)for(unsigned x=0;x<nx;x++)
                mismatches+=out[y*nx+x]!=scalar(data,stride,temporal?auditReference.data():nullptr,w,h,x*16,y*16);
            for(unsigned y=0;y<ny;y++)for(unsigned x=0;x<nx;x++){
                int score=0,quad=0;
                for(unsigned j=y&~3u;j<std::min(ny,(y&~3u)+4);j++)
                    for(unsigned i=x&~3u;i<std::min(nx,(x&~3u)+4);i++){
                        unsigned v=out[j*nx+i];
                        int sad=(v>>6)&16383,grad=v>>20;
                        int m=(v&63)^36,first=(out[(j&~1u)*nx+(i&~1u)]&63)^36;
                        int d=std::abs(m/8-first/8)+std::abs(m%8-first%8);
                        int cost=sad*2+std::min(grad,2048)/3+std::min(d*60,sad);
                        score=std::max(score,cost);
                        if(j/2==y/2&&i/2==x/2)quad=std::max(quad,cost);
                    }
                mismatches+=out[nx*ny+y*nx+x]!=(score<580?64u:quad>1280?16u:32u);
            }
            auditReference.resize(w*h);
            for(unsigned y=0;y<h;y++)std::memcpy(auditReference.data()+y*w,data+y*stride,w);
        }
        ready=true;previous=frame;slot^=1;
        return mismatches;
    }
};
}
