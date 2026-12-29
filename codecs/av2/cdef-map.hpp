#pragma once
#include "../../compute/motion/search.hpp"
#include <algorithm>
#include <cstdint>

namespace vkcf::av2 {
// Directions are consumed again by two shaders. Keep them off the
// host readback heap until the complete, immutable map is ready.
struct CdefMap {
    vk::UniqueDeviceMemory memory,pixelMemory;
    vk::UniqueBuffer output,pixels;
    vkcf::memory::Buffer upload,readback;
    unsigned pixelCapacity=0,uploads=0;
    uint64_t uploadedBytes=0;
    vk::UniqueDescriptorPool pool;
    vk::DescriptorSet ds;
    vk::UniquePipeline direction,luma,uv,fused;
    unsigned capacity=0,firstRow=0,pendingRows=0,submits=0,bandRows=0,copies=0;
    unsigned fusedBatch=0,columnsY=0,columnsUV=0,resultBytes=0;
    bool compact=false;
    uint64_t denseBytes=0;
    static unsigned columns(unsigned mask){
        unsigned count=0;
        for(mask&=1023u;mask;mask&=mask-1)++count;
        return count;
    }
    uint64_t copiedBytes=0,dispatches=0,bands=0;
    const char* phase="setup";

    static vk::UniqueDeviceMemory bindLocal(compute::Search& g,vk::Buffer buffer){
        auto dev=*g.device;
        auto req=dev.getBufferMemoryRequirements(buffer);
        auto props=g.physical.getMemoryProperties();
        unsigned index=0;
        for(;index<props.memoryTypeCount;++index)
            if((req.memoryTypeBits&(1u<<index))&&
               (props.memoryTypes[index].propertyFlags&vk::MemoryPropertyFlagBits::eDeviceLocal))break;
        if(index==props.memoryTypeCount)throw std::runtime_error("CDEF device-local heap");
        auto allocation=dev.allocateMemoryUnique({req.size,index});
        dev.bindBufferMemory(buffer,*allocation,0);
        return allocation;
    }
    explicit CdefMap(compute::Search& g,unsigned bytes,unsigned pixelBytes=0,bool reduce=false):compact(reduce){
        if(!bytes||bytes>g.outputCapacity)throw std::length_error("CDEF readback capacity");
        if(pixelBytes>g.physical.getProperties().limits.maxStorageBufferRange||(pixelBytes&3u))
            throw std::length_error("CDEF pixel capacity");
        capacity=bytes;
        pixelCapacity=pixelBytes;
        auto dev=*g.device;
        output=dev.createBufferUnique({{},bytes,vk::BufferUsageFlagBits::eStorageBuffer|vk::BufferUsageFlagBits::eTransferSrc});
        memory=bindLocal(g,*output);
        if(pixelCapacity){
            // Never expose the address range of motion and TPL to a CDEF shader.
            pixels=dev.createBufferUnique({{},pixelCapacity,vk::BufferUsageFlagBits::eStorageBuffer|vk::BufferUsageFlagBits::eTransferDst});
            pixelMemory=bindLocal(g,*pixels);
            upload.create(dev,g.physical,pixelCapacity,true,true);
            readback.create(dev,g.physical,capacity,true,true);
        }
        auto type=vk::DescriptorType::eStorageBuffer;
        vk::DescriptorPoolSize ps(type,2);
        pool=dev.createDescriptorPoolUnique({{},1,1,&ps});
        ds=dev.allocateDescriptorSets({*pool,1,&*g.dsl})[0];
        vk::DescriptorBufferInfo buffers[]={{pixelCapacity?*pixels:*g.input.buf,0,
            pixelCapacity?pixelCapacity:g.inputCapacity},{*output,0,bytes}};
        vk::WriteDescriptorSet writes[]={{ds,0,0,1,type,nullptr,buffers},{ds,1,0,1,type,nullptr,buffers+1}};
        dev.updateDescriptorSets(2,writes,0,nullptr);
        static const uint32_t dirCode[]=
#include "av2_cdef.inc"
        ;
        direction=compute::kernel(dev,*g.layout,dirCode,sizeof(dirCode));
    }
    uint16_t* source(compute::Search& g,unsigned offset,unsigned size){
        const unsigned limit=pixelCapacity?pixelCapacity:g.inputCapacity;
        if((offset&3u)||!size||uint64_t(offset)+size>limit)throw std::length_error("CDEF source range");
        auto base=pixelCapacity?upload.ptr:g.input.ptr;
        return reinterpret_cast<uint16_t*>(static_cast<uint8_t*>(base)+offset);
    }
    void* result(compute::Search& g){return pixelCapacity?readback.ptr:g.output.ptr;}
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
        const unsigned dense=required(w,h,trial,chroma);
        if(compact&&(!pack||mask>1023u||uvMask>1023u||(trial&&!mask)||(chroma&&!(uvMask&1u))))
            throw std::invalid_argument("CDEF compact layout");
        columnsY=trial?(compact?columns(mask):10u):0;
        columnsUV=chroma?(compact?columns(uvMask):10u):0;
        const unsigned bytes=(w/8)*(h/8)*4u*(1+columnsY+2*columnsUV);
        resultBytes=bytes;
        const unsigned size=(chroma?6u:trial?4u:2u)*w*h;
        if(bytes>capacity)throw std::length_error("CDEF bounds");
        source(g,offset,size);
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
        if(hostReference&&pixelCapacity)throw std::invalid_argument("CDEF oracle requires shared input");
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
            if(pixelCapacity&&!first){
                phase="upload_and_band";
                g.trace.point(cmd,compute::DeviceTrace::Upload);
                vk::BufferCopy region(offset,offset,size);
                cmd.copyBuffer(*upload.buf,*pixels,1,&region);
                vk::MemoryBarrier ready(vk::AccessFlagBits::eTransferWrite,vk::AccessFlagBits::eShaderRead);
                cmd.pipelineBarrier(vk::PipelineStageFlagBits::eTransfer,vk::PipelineStageFlagBits::eComputeShader,
                                    {},1,&ready,0,nullptr,0,nullptr);
            }
            auto cp=vk::PipelineBindPoint::eCompute;
            cmd.bindDescriptorSets(cp,*g.layout,0,1,&set,0,nullptr);
            const unsigned bandCount=(count+limit-1)/limit;
            if(pack){
                cmd.bindPipeline(cp,*fused);
                for(unsigned y=first;y<first+count;y+=limit){
                    // Each workgroup owns the direction and all costs for
                    // one block. Bands only share immutable input pixels.
                    const uint32_t args[]={offset/4,w,blocks,h,mask,uvMask,uint32_t(damping),y,
                                           (chroma?3u:trial?2u:1u)|(columnsY<<8)|(columnsUV<<16)};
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
                cmd.copyBuffer(*output,pixelCapacity?*readback.buf:*g.output.buf,1,&region);
                phase="last_band_and_copy";
            }
            g.trace.mapWork(copies+1,first,count,chroma?3u:trial?2u:1u,
                            pixelCapacity&&!first?size:0u,copy?bytes:0u);
            g.finish(copy);
            if(pixelCapacity&&!first){++uploads;uploadedBytes+=size;}
            if(copy){++copies;copiedBytes+=bytes;denseBytes+=dense;}
            bands+=bandCount;
            dispatches+=pack?bandCount:1u+unsigned(trial)+unsigned(chroma);
            ++submits;
            pendingRows=0;
        }
        phase="complete";
    }
};
} // namespace vkcf::av2
