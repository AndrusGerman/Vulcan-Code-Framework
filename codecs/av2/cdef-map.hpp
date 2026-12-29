#pragma once
#include "../../compute/motion/search.hpp"
#include <algorithm>
#include <cstdint>

namespace vkcf::av2 {
// Directions are consumed again by two shaders. Keep them off the
// host readback heap until the complete, immutable map is ready.
struct CdefMap {
    vk::UniqueDeviceMemory memory;
    vk::UniqueBuffer output;
    vk::UniqueDescriptorPool pool;
    vk::DescriptorSet ds;
    vk::UniquePipeline direction,luma,uv,fused;
    unsigned capacity=0,firstRow=0,pendingRows=0,submits=0,bandRows=0,copies=0;
    unsigned fusedBatch=0;
    uint64_t copiedBytes=0,dispatches=0,bands=0;
    const char* phase="setup";

    explicit CdefMap(compute::Search& g,unsigned bytes){
        if(!bytes||bytes>g.outputCapacity)throw std::length_error("CDEF readback capacity");
        capacity=bytes;
        auto dev=*g.device;
        output=dev.createBufferUnique({{},bytes,vk::BufferUsageFlagBits::eStorageBuffer|vk::BufferUsageFlagBits::eTransferSrc});
        auto req=dev.getBufferMemoryRequirements(*output);
        auto props=g.physical.getMemoryProperties();
        unsigned index=0;
        for(;index<props.memoryTypeCount;++index)
            if((req.memoryTypeBits&(1u<<index))&&
               (props.memoryTypes[index].propertyFlags&vk::MemoryPropertyFlagBits::eDeviceLocal))break;
        if(index==props.memoryTypeCount)throw std::runtime_error("CDEF device-local heap");
        memory=dev.allocateMemoryUnique({req.size,index});
        dev.bindBufferMemory(*output,*memory,0);
        auto type=vk::DescriptorType::eStorageBuffer;
        vk::DescriptorPoolSize ps(type,2);
        pool=dev.createDescriptorPoolUnique({{},1,1,&ps});
        ds=dev.allocateDescriptorSets({*pool,1,&*g.dsl})[0];
        vk::DescriptorBufferInfo buffers[]={{*g.input.buf,0,g.inputCapacity},{*output,0,bytes}};
        vk::WriteDescriptorSet writes[]={{ds,0,0,1,type,nullptr,buffers},{ds,1,0,1,type,nullptr,buffers+1}};
        dev.updateDescriptorSets(2,writes,0,nullptr);
        static const uint32_t dirCode[]=
#include "av2_cdef.inc"
        ;
        direction=compute::kernel(dev,*g.layout,dirCode,sizeof(dirCode));
    }
    static unsigned required(unsigned w,unsigned h,bool trial,bool chroma){
        if(!w||!h||((w|h)&7u)||w>8192||h>8192||(chroma&&!trial))
            throw std::invalid_argument("CDEF dimensions");
        return (w/8)*(h/8)*(chroma?124u:trial?44u:4u);
    }
    static unsigned rowsFor(unsigned w,unsigned h,unsigned requested){
        // Above HD, keep each scoring dispatch within 3072 workgroups.
        if(uint64_t(w)*h<=1920u*1088u)return requested;
        unsigned cap=3072u/(w/8);
        return requested?std::min(cap,requested):cap;
    }
    void run(compute::Search& g,unsigned offset,unsigned w,unsigned h,unsigned requested,
             bool trial,bool chroma,unsigned mask,unsigned uvMask,int damping,unsigned pack=0
#ifdef VKCF_SOFTWARE_TEST_ONLY
             ,bool hostReference=false
#endif
             ){
        const unsigned bytes=required(w,h,trial,chroma);
        if(bytes>capacity||(offset&3u)||uint64_t(offset)+(chroma?6u:trial?4u:2u)*w*h>g.inputCapacity)
            throw std::length_error("CDEF bounds");
        if(pack>8)throw std::invalid_argument("CDEF batch size");
        fusedBatch=pack;
        if(pack&&!fused){
            static const uint32_t code[]=
#include "av2_cdef_fused.inc"
            ;
            fused=compute::kernel(*g.device,*g.layout,code,sizeof(code));
        }
        if(!pack&&trial&&!luma){
            static const uint32_t code[]=
#include "av2_cdef_luma.inc"
            ;
            luma=compute::kernel(*g.device,*g.layout,code,sizeof(code));
        }
        if(!pack&&chroma&&!uv){
            static const uint32_t code[]=
#include "av2_cdef_uv.inc"
            ;
            uv=compute::kernel(*g.device,*g.layout,code,sizeof(code));
        }
        auto set=ds;
#ifdef VKCF_SOFTWARE_TEST_ONLY
        if(hostReference)set=g.ds;
#endif
        const unsigned blocks=w*h/64;
        bandRows=rowsFor(w,h,requested);
#ifdef VKCF_SOFTWARE_TEST_ONLY
        if(hostReference)bandRows=0;
#endif
        // Keep halos in full-frame coordinates. Only publish the map
        // once all disjoint bands have completed on this queue.
        const unsigned cols=w/8,rows=h/8;
        const unsigned limit=bandRows?bandRows:rows;
        auto cmd=g.cb;
        const unsigned batchRows=limit*std::max(1u,pack);
        for(unsigned first=0;first<rows;first+=batchRows){
            const unsigned count=std::min(rows-first,batchRows);
            phase="band";
            firstRow=first;pendingRows=count;
            g.device->resetCommandPool(*g.commands);
            cmd.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
            g.startTiming(compute::Search::Cdef);
            auto cp=vk::PipelineBindPoint::eCompute;
            cmd.bindDescriptorSets(cp,*g.layout,0,1,&set,0,nullptr);
            const unsigned bandCount=(count+limit-1)/limit;
            if(pack){
                cmd.bindPipeline(cp,*fused);
                for(unsigned y=first;y<first+count;y+=limit){
                    // Each workgroup owns the direction and all costs for
                    // one block. Bands only share immutable input pixels.
                    const uint32_t args[]={offset/4,w,blocks,h,mask,uvMask,uint32_t(damping),y,
                                           chroma?3u:trial?2u:1u};
                    cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(args),args);
                    g.trace.point(cmd,compute::DeviceTrace::Fused);
                    cmd.dispatch(cols,std::min(limit,first+count-y),1);
                }
            }else{
                cmd.bindPipeline(cp,*direction);
                const uint32_t args[]={offset/4,w,(first+count)*cols,2,first*cols};
                cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(args),args);
                g.trace.point(cmd,compute::DeviceTrace::Direction);
                cmd.dispatch((cols*count+15)/16,1,1);
                if(trial){
                    auto cs=vk::PipelineStageFlagBits::eComputeShader;
                    vk::MemoryBarrier ready(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eShaderRead);
                    cmd.pipelineBarrier(cs,cs,{},1,&ready,0,nullptr,0,nullptr);
                    const uint32_t yArgs[]={offset/4,w,blocks,2,h,mask,uint32_t(damping),first};
                    cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(yArgs),yArgs);
                    cmd.bindPipeline(cp,*luma);
                    g.trace.point(cmd,compute::DeviceTrace::Luma);
                    cmd.dispatch(cols,count,1);
                    if(chroma){
                        const uint32_t uvArgs[]={offset/4+w*h,w/2,blocks,2,h/2,uvMask,uint32_t(damping-1),first};
                        cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(uvArgs),uvArgs);
                        cmd.bindPipeline(cp,*uv);
                        g.trace.point(cmd,compute::DeviceTrace::Chroma);
                        cmd.dispatch(cols,count,1);
                    }
                }
            }
            bool copy=first+count==rows;
#ifdef VKCF_SOFTWARE_TEST_ONLY
            if(hostReference)copy=false;
#endif
            if(copy){
                // The scope includes writes from earlier submissions on this queue.
                vk::MemoryBarrier ready(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eTransferRead);
                cmd.pipelineBarrier(vk::PipelineStageFlagBits::eComputeShader,vk::PipelineStageFlagBits::eTransfer,
                                    {},1,&ready,0,nullptr,0,nullptr);
                vk::BufferCopy region(0,0,bytes);
                g.trace.point(cmd,compute::DeviceTrace::Copy);
                cmd.copyBuffer(*output,*g.output.buf,1,&region);
                phase="last_band_and_copy";
            }
            g.finish(copy);
            if(copy){++copies;copiedBytes+=bytes;}
            bands+=bandCount;
            dispatches+=pack?bandCount:1u+unsigned(trial)+unsigned(chroma);
            ++submits;
            pendingRows=0;
        }
        phase="complete";
    }
};
} // namespace vkcf::av2
