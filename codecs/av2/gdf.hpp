#pragma once
#include "../../compute/motion/search.hpp"
#include <array>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>

namespace vkcf::av2 {
struct Gdf {
    // 64x64 unit, 6-pixel halo, two 16-bit planes, four gradients and classes.
    static constexpr unsigned capacity=1024,params=4608,words=2+76*76/2+4096+4096+1024;
    static constexpr unsigned inBytes=(params+capacity*words)*4,outBytes=capacity*16*5*4;
    struct Score {
        std::array<int64_t*,5> sums;
        std::array<int64_t,5> expected{};
    };
    struct Params {uint32_t start,stride,levels;};
    compute::Search& gpu;
    vk::UniquePipeline pipeline;
    std::array<Score,capacity> units;
    unsigned count=0;
    Params pc;
    Gdf(compute::Search& engine,unsigned offset):gpu(engine),pc{offset/4,words,0}{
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
            dest[364+i]=76*coords[i][0]+coords[i][1];
        }
        std::copy_n(errors,intra?4096:1000,dest+384);
        count=0;
    }
    void pack(unsigned w,unsigned h,const uint16_t* guide,unsigned gs,const uint16_t* rec,unsigned rs,
              const uint16_t* src,unsigned ss,uint16_t*const* lap,unsigned ls,const uint32_t* cls,unsigned cs,
              std::array<int64_t*,5> sums){
        if(count>=capacity||!w||!h||w>64||h>64||((w|h)&1)||gs<w+12||rs<w||ss<w||ls<w||cs<w/2)
            throw std::invalid_argument("GDF grid");
        auto dst=static_cast<uint32_t*>(gpu.input.ptr)+pc.start+params+count*words;
        dst[0]=w;dst[1]=h;
        auto tile=reinterpret_cast<uint16_t*>(dst+2);
        auto recon=tile+76*76;
        auto gradients=recon+8192;
        auto classes=reinterpret_cast<uint32_t*>(gradients+8192);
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
        for(unsigned y=0;y<h/2;y++){
            for(unsigned j=0;j<4;j++)std::memcpy(gradients+j*2048+y*64,lap[j]+y*ls,w*2);
            std::memcpy(classes+y*32,cls+y*cs,w*2);
        }
        units[count++]={sums,{}};
    }
    uint64_t execute(bool audit){
        auto& g=gpu;
        g.device->resetCommandPool(*g.commands);
        auto cmd=g.cb;
        cmd.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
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
        count=0;
        return diff;
    }
};
}
