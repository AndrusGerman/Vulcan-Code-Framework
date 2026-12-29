#pragma once
#include "../../compute/motion/search.hpp"
#include <array>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>

namespace vkcf::av2 {
struct Gdf {
    // Align unit starts to 64 bytes for streaming writes into mapped memory.
    static constexpr unsigned capacity=2048,params=4608,words=(2+76*76/2+4096+15)&~15u;
    alignas(64) std::array<uint32_t,words> scratch{};
    static constexpr unsigned inBytes=(params+capacity*words)*4,outBytes=capacity*16*5*4;
    static constexpr unsigned errorBytes=capacity*4096,applyBytes=capacity*4096*2;
    struct Score {
        std::array<int64_t*,5> sums;
        std::array<int64_t,5> expected{};
        uint16_t* recon=nullptr;
        unsigned stride=0,width=0,height=0;
    };
    struct Params {uint32_t start,stride,levels,cacheBase,scale;};
    compute::Search& gpu;
    vk::UniquePipeline pipeline;
    std::array<Score,capacity> units;
    unsigned count=0,batches=0,saved=0,selected=0;
    std::array<uint32_t,capacity> index{};
    uint64_t selectedPixels=0;
    Params pc;
    Gdf(compute::Search& engine,unsigned offset,bool cache=false):
        gpu(engine),pc{offset/4,words,0,cache?(offset+inBytes)/4:0u,0}{
        static const uint32_t code[]=
#include "av2_gdf.inc"
        ;
        pipeline=compute::kernel(*gpu.device,*gpu.layout,code,sizeof(code));
    }
    void begin(bool intra,const int16_t* alpha,const int16_t* weight,const int32_t* bias,
               const int8_t* errors,const int (*coords)[2]){
        auto dest=static_cast<int32_t*>(gpu.input.ptr)+pc.start;
        pc.levels=intra?16:10;
        std::copy_n(alpha,88,dest);std::copy_n(weight,264,dest+88);std::copy_n(bias,12,dest+352);
        for(unsigned i=0;i<18;i++){
            if(std::abs(coords[i][0])>6||std::abs(coords[i][1])>6)
                throw std::invalid_argument("GDF offset");
            dest[364+i]=28*coords[i][0]+coords[i][1];
        }
        std::copy_n(errors,intra?4096:1000,dest+384);
        count=batches=saved=selected=pc.scale=0;
        selectedPixels=0;
    }
    void pack(unsigned w,unsigned h,const uint16_t* guide,unsigned gs,uint16_t* rec,unsigned rs,
              const uint16_t* src,unsigned ss,uint16_t*const* lap,unsigned ls,const uint32_t* cls,unsigned cs,
              std::array<int64_t*,5> sums){
        if(count>=capacity||!w||!h||w>64||h>64||((w|h)&1)||gs<w+12||rs<w||ss<w||ls<w||cs<w/2)
            throw std::invalid_argument("GDF grid");
        (void)lap;(void)cls;
        auto dst=scratch.data();
        dst[0]=w;dst[1]=h;
        auto tile=reinterpret_cast<uint16_t*>(dst+2);
        auto recon=tile+76*76;
        // SVT supplies a stripe with six mirrored samples. Exclude the four
        // corners outside the cross-shaped support when reading the halo.
        for(int y=-6;y<int(h)+6;y++){
            auto row=tile+(y+6)*76+6;
            auto line=guide+ptrdiff_t(y)*gs;
            int margin=(y<0||y>=int(h))?((y>=-2&&y<int(h)+2)?2:0):6;
            std::memcpy(row-margin,line-margin,(w+2*margin)*2);
        }
        for(unsigned y=0;y<h;y++){
            std::memcpy(recon+y*64,rec+y*rs,w*2);
            std::memcpy(recon+4096+y*64,src+y*ss,w*2);
        }
        std::memcpy(static_cast<uint32_t*>(gpu.input.ptr)+pc.start+params+count*words,dst,words*4);
        units[count++]={sums,{},rec,rs,w,h};
    }
    uint64_t execute(bool audit){
        auto& g=gpu;
        g.device->resetCommandPool(*g.commands);
        auto cmd=g.cb;
        cmd.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        g.startTiming(compute::Search::Detail);
        auto cp=vk::PipelineBindPoint::eCompute;
        cmd.bindPipeline(cp,*pipeline);
        cmd.bindDescriptorSets(cp,*g.layout,0,1,&g.ds,0,nullptr);
        cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),&pc);
        cmd.dispatch(4,4,count);
        g.finish();
        auto results=static_cast<const uint32_t*>(g.output.ptr);
        uint64_t diff=0;
        for(unsigned u=0;u<count;u++){
            std::array<int64_t,5> costs{};
            for(unsigned i=0;i<16;i++)for(unsigned j=0;j<5;j++)costs[j]+=*results++;
            if(audit)diff+=costs!=units[u].expected;
            else for(unsigned j=0;j<5;j++)*units[u].sums[j]+=costs[j];
        }
        ++batches;
        saved=count;
        count=0;
        return diff;
    }
    bool apply(unsigned mode,unsigned scale,unsigned blocks,const int* flags,const int64_t* costs){
        // Never read a partial cache or retain a pointer beyond this frame.
        if(!pc.cacheBase||batches!=1||!saved||!blocks||!costs||selected||
           (mode!=1&&mode!=2)||(mode==2&&!flags)||scale<1||scale>4)return false;
        for(unsigned i=0;i<saved;i++){
            auto& unit=units[i];
            // SVT accumulates the contributions of multiple 64x64 units
            // in the same block. The original accumulator identifies it.
            auto block=unit.sums[0]-costs;
            if(block<0||size_t(block)>=blocks)return false;
            if(mode==2&&!flags[block])continue;
            index[selected++]=i;
            selectedPixels+=uint64_t(unit.width)*unit.height;
        }
        if(!selected)return false;
        auto& g=gpu;
        std::memcpy(static_cast<uint32_t*>(g.input.ptr)+pc.start,index.data(),selected*4);
        pc.scale=scale;
        g.device->resetCommandPool(*g.commands);
        auto cmd=g.cb;
        cmd.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        g.startTiming(compute::Search::Detail);
        auto cs=vk::PipelineStageFlagBits::eComputeShader;
        vk::MemoryBarrier read(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eShaderRead|vk::AccessFlagBits::eShaderWrite);
        cmd.pipelineBarrier(cs,cs,{},1,&read,0,nullptr,0,nullptr);
        auto cp=vk::PipelineBindPoint::eCompute;
        cmd.bindPipeline(cp,*pipeline);
        cmd.bindDescriptorSets(cp,*g.layout,0,1,&g.ds,0,nullptr);
        cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),&pc);
        cmd.dispatch(1,4,selected);
        g.finish();
        return true;
    }
    uint64_t publish(bool audit)const{
        auto src=static_cast<const uint16_t*>(gpu.output.ptr);
        uint64_t differences=0;
        for(unsigned i=0;i<selected;i++,src+=4096){
            auto& u=units[index[i]];
            for(unsigned j=0;j<u.height;j++){
                auto out=u.recon+j*u.stride;
                if(audit){
                    for(unsigned x=0;x<u.width;x++)differences+=out[x]!=src[64*j+x];
                }else std::memcpy(out,src+64*j,u.width*2);
            }
        }
        return differences;
    }
};
}
