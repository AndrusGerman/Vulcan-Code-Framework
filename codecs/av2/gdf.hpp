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
    struct Params {
        uint32_t start,stride,levels,cacheBase,scale;
        uint32_t pitch=0,guide=0,rec=0,src=0,borders=0;
    };
    // Frame planes and the two pairs of boundary rows per stripe share the
    // legacy upload allocation. Offsets in Params are in 16-bit samples.
    const uint16_t *frameRec=nullptr,*frameSrc=nullptr;
    unsigned frameHeight=0,recPitch=0,srcPitch=0;
    static constexpr unsigned directory=capacity*2;
    compute::Search& gpu;
    vk::UniquePipeline pipeline,applyPipeline;
    memory::Buffer filtered;
    vk::UniqueDescriptorPool applyPool;
    vk::DescriptorSet applySet;
    uint64_t stagedUnits=0;
    std::array<Score,capacity> units;
    unsigned count=0,batches=0,saved=0,selected=0;
    std::array<uint32_t,capacity> index{};
    uint64_t selectedPixels=0;
    Params pc;
    // Avoid scattered shader writes directly into the host readback heap.
    // Never alias the planes, the error cache or another engine's descriptors.
    void prepareReadback(){
        auto dev=*gpu.device;
        memory::Budget budget;
        budget.probe(gpu.physical,VK_API_VERSION_1_1);
        if(budget.available(gpu.physical)<applyBytes+(128u<<20))return;
        try{
            filtered.create(dev,gpu.physical,applyBytes,false,true);
            if(!filtered.local){filtered.release();return;}
            vk::DescriptorPoolSize ps(vk::DescriptorType::eStorageBuffer,2);
            applyPool=dev.createDescriptorPoolUnique({{},1,1,&ps});
            applySet=dev.allocateDescriptorSets({*applyPool,1,&*gpu.dsl})[0];
            vk::DescriptorBufferInfo in(*gpu.input.buf,0,gpu.inputCapacity),out(*filtered.buf,0,applyBytes);
            auto type=vk::DescriptorType::eStorageBuffer;
            vk::WriteDescriptorSet writes[]={{applySet,0,0,1,type,nullptr,&in},{applySet,1,0,1,type,nullptr,&out}};
            dev.updateDescriptorSets(2,writes,0,nullptr);
        }catch(const vk::OutOfDeviceMemoryError&){
            applyPool.reset();filtered.release();
        }
    }
    Gdf(compute::Search& engine,unsigned offset,bool cache=false):
        gpu(engine),pc{offset/4,words,0,cache?(offset+inBytes)/4:0u,0}{
        static const uint32_t code[]=
#include "av2_gdf.inc"
        ;
        pipeline=compute::kernel(*gpu.device,*gpu.layout,code,sizeof(code));
        if(cache){
            static const uint32_t applyCode[]=
#include "av2_gdf_apply.inc"
            ;
            applyPipeline=compute::kernel(*gpu.device,*gpu.layout,applyCode,sizeof(applyCode));
            prepareReadback();
        }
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
        pc.pitch=0;
        frameRec=frameSrc=nullptr;
    }
    unsigned frame(unsigned w,unsigned h,const uint16_t* guide,unsigned gs,uint16_t* rec,unsigned rs,
                   const uint16_t* src,unsigned ss,const uint16_t* above,const uint16_t* below,
                   unsigned bs,unsigned n){
        if(!w||!h||w>65535||h>65535||((w|h)&1)||count||batches||pc.pitch||
           !guide||!rec||!src||!above||!below||gs<w||rs<w||ss<w||bs<w)return 0;
        const unsigned stripes=(h+8+63)/64;
        if(stripes>n||((w+63)/64)*stripes>capacity)return 0;
        const unsigned samples=w*h,edgeSamples=4*w*stripes;
        // Loop restoration can modify the current reconstruction after
        // taking the guide snapshot. Compare the complete visible planes.
        bool same=true;
        for(unsigned y=0;y<h&&same;y++)
            same=std::memcmp(guide+size_t(y)*gs,rec+size_t(y)*rs,w*2)==0;
        const unsigned bytes=((same?2u:3u)*samples+edgeSamples)*2;
        if(params*4+directory*4+bytes>inBytes)return 0;
        pc.pitch=w;
        pc.guide=2*(pc.start+params+directory);
        pc.rec=pc.guide+(same?0:samples);
        pc.src=pc.rec+samples;
        pc.borders=pc.src+samples;
        auto base=static_cast<uint16_t*>(gpu.input.ptr);
        auto rows=[&](unsigned at,const uint16_t* plane,unsigned stride,unsigned lines){
            for(unsigned y=0;y<lines;y++)
                std::memcpy(base+at+y*w,plane+size_t(y)*stride,w*2);
        };
        if(!same)rows(pc.guide,guide,gs,h);
        rows(pc.rec,rec,rs,h);
        rows(pc.src,src,ss,h);
        for(unsigned i=0;i<stripes;i++){
            rows(pc.borders+4*w*i,above+size_t(2*i)*bs,bs,2);
            rows(pc.borders+4*w*i+2*w,below+size_t(2*i)*bs,bs,2);
        }
        frameRec=rec;frameSrc=src;frameHeight=h;recPitch=rs;srcPitch=ss;
        return bytes;
    }
    void pack(unsigned w,unsigned h,const uint16_t* guide,unsigned gs,uint16_t* rec,unsigned rs,
              const uint16_t* src,unsigned ss,uint16_t*const* lap,unsigned ls,const uint32_t* cls,unsigned cs,
              std::array<int64_t*,5> sums){
        if(count>=capacity||!w||!h||w>64||h>64||((w|h)&1)||gs<w+12||rs<w||ss<w||ls<w||cs<w/2)
            throw std::invalid_argument("GDF grid");
        (void)lap;(void)cls;
        if(pc.pitch){
            const auto delta=rec-frameRec;
            if(rs!=recPitch||ss!=srcPitch||delta<0||size_t(delta)>=size_t(rs)*frameHeight)
                throw std::invalid_argument("GDF frame origin");
            unsigned x=unsigned(delta%rs),y=unsigned(delta/rs);
            if(x%64||(y&&(y+8)%64)||x+w>pc.pitch||y+h>frameHeight||
               w!=std::min(64u,pc.pitch-x)||h!=std::min(y?64u:56u,frameHeight-y)||
               src!=frameSrc+size_t(y)*ss+x)throw std::invalid_argument("GDF frame geometry");
            auto hdr=static_cast<uint32_t*>(gpu.input.ptr)+pc.start+params+2*count;
            hdr[0]=x|(y<<16);
            hdr[1]=w|(h<<16);
            units[count++]={sums,{},rec,rs,w,h};
            return;
        }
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
        const bool stage=bool(applyPool);
        cmd.bindPipeline(cp,*applyPipeline);
        cmd.bindDescriptorSets(cp,*g.layout,0,1,stage?&applySet:&g.ds,0,nullptr);
        cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(pc),&pc);
        cmd.dispatch(1,4,selected);
        if(stage){
            vk::MemoryBarrier ready(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eTransferRead);
            cmd.pipelineBarrier(cs,vk::PipelineStageFlagBits::eTransfer,{},1,&ready,0,nullptr,0,nullptr);
            vk::BufferCopy region(0,0,selected*8192u);
            cmd.copyBuffer(*filtered.buf,*g.output.buf,1,&region);
        }
        g.finish(stage);
        if(stage)stagedUnits+=selected;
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
