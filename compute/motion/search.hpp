#pragma once
#include "../../core/memory/vram.hpp"
#include "../kernel.hpp"
#include "device-trace.hpp"
#include <array>
#include <chrono>
#include <string>

namespace vkcf::compute {
struct Region {
    const uint8_t *source,*reference;
    uint32_t sourceStride,rowStride,width,height,step,nx,ny,skip;
    uint32_t cost=UINT32_MAX,index=0;
    bool valid()const{
        return width && width<=64 && width%4==0 && height && height<=64 &&
            nx && ny && nx<=256 && ny<=256 && (!skip||ny>1) && (step==1||step==2)
            && sourceStride>=width && rowStride>=width+nx-1;
    }
};
struct Search {
    static constexpr unsigned capacity=8, bytes=128*1024, groups=1024;
    struct Push {uint32_t src,ref,w,h,pitch,step,nx,ny,skip,out;};
    struct Minimum {uint32_t cost,index;};
    vk::UniqueInstance instance;
    vk::UniqueDevice device;
    vk::Queue queue;
    DeviceTrace trace;
    vk::PhysicalDevice physical;
    unsigned inputCapacity=0,outputCapacity=0;
    memory::Buffer input,output;
    vk::UniqueDescriptorSetLayout dsl;
    vk::UniqueDescriptorPool pool;
    vk::DescriptorSet ds;
    vk::UniquePipelineLayout layout;
    vk::UniquePipeline pipeline;
    vk::UniqueCommandPool commands;
    vk::CommandBuffer cb;
    vk::UniqueFence fence;
    // Optional queue timestamps for the frame engines. A single command
    // buffer is in flight here, so the pool is reusable after its fence.
    vk::UniqueQueryPool timestamps;
    unsigned timestampBits=0,activeTimer=StageCount;
    void* waitOwner=nullptr;
    void (*observeWait)(void*,uint64_t,uint64_t) noexcept=nullptr;
    double nsPerTick=0;
    struct Measurement {
        uint64_t samples=0;
        double gpuMs=0,submitMs=0,maxMs=0;
    };
    enum Stage : unsigned { Adjacent, OpenME, Filter, Detail, Cdef, Center, Tip, Restoration, Tpl, StageCount };
    std::array<Measurement,StageCount> times{};
    void enableTiming(){
        if(!timestampBits||timestampBits>64||nsPerTick<=0||timestamps)return;
        timestamps=device->createQueryPoolUnique({{},vk::QueryType::eTimestamp,2});
    }
    void startTiming(Stage kind){
        trace.begin(cb,unsigned(kind));
        if(!timestamps)return;
        cb.resetQueryPool(*timestamps,0,2);
        cb.writeTimestamp(vk::PipelineStageFlagBits::eTopOfPipe,*timestamps,0);
        activeTimer=kind;
    }
    std::string name;
    uint32_t vendor=0;
    unsigned residentBase=0,residentSlots=0;
    explicit Search(bool blocks=false,unsigned inputBytes=0,unsigned outputBytes=0,unsigned residentStride=0,bool diagnose=false){
        vk::ApplicationInfo app("VKCF search",1,"VKCF",2,VK_API_VERSION_1_1);
        instance=vk::createInstanceUnique({{},&app});
        vk::PhysicalDevice phys;
        uint32_t family=0;
        int rank=-1;
        for(auto p:instance->enumeratePhysicalDevices()){
            auto prop=p.getProperties();
#if defined(VKCF_SOFTWARE_TEST_ONLY)
            if(prop.apiVersion<VK_API_VERSION_1_1 || prop.deviceType!=vk::PhysicalDeviceType::eCpu)continue;
#else
            if(prop.apiVersion<VK_API_VERSION_1_1 || prop.deviceType==vk::PhysicalDeviceType::eCpu)continue;
#endif
            auto q=p.getQueueFamilyProperties();
            for(uint32_t i=0;i<q.size();i++)if(q[i].queueFlags&vk::QueueFlagBits::eCompute){
                int score=(prop.vendorID==0x10de)*2+(prop.deviceType==vk::PhysicalDeviceType::eDiscreteGpu);
                if(score>rank){phys=p;rank=score;family=i;name=prop.deviceName.data();vendor=prop.vendorID;}
                break;
            }
        }
        if(!phys)throw std::runtime_error("no compute device");
        physical=phys;
        float priority=1;
        vk::DeviceQueueCreateInfo qi({},family,1,&priority);
        device=trace.create(phys,qi,diagnose);
        auto dev=*device;
        queue=dev.getQueue(family,0);
        timestampBits=phys.getQueueFamilyProperties()[family].timestampValidBits;
        nsPerTick=phys.getProperties().limits.timestampPeriod;
        unsigned ins=inputBytes?inputBytes:(blocks?256*1024:bytes*capacity);
        const unsigned outs=outputBytes?outputBytes:(blocks?1024*1024:unsigned(sizeof(Minimum))*groups*capacity);
        if(ins>phys.getProperties().limits.maxStorageBufferRange||outs>phys.getProperties().limits.maxStorageBufferRange)
            throw std::length_error("storage buffer size");
        memory::Budget budget;
        budget.probe(phys,VK_API_VERSION_1_1);
        // Reserve optional persistent slots only when both the heap budget
        // and the storage buffer range allow it. The original scratch layout
        // remains valid if the optional allocation cannot be satisfied.
        const auto available=budget.available(phys);
        if(available<uint64_t(ins)+outs+(32u<<20))throw std::runtime_error("VRAM pressure");
        if(residentStride&&!(ins&3u)&&!(residentStride&3u)){
            const auto plan=memory::Budget::plan(available,phys.getProperties().limits.maxStorageBufferRange,
                                                residentStride,ins,uint64_t(outs)+(128u<<20),16);
            if(plan.slots){
                try{
                    input.create(dev,phys,plan.bytes);
                    if(!input.local)input.release();
                    else {
                        residentBase=ins;
                        residentSlots=plan.slots+1;
                        ins=unsigned(plan.bytes);
                    }
                }catch(const vk::SystemError&){input.release();}
            }
        }
        if(!residentSlots)input.create(dev,phys,ins);
        inputCapacity=ins;
        outputCapacity=outs;
        output.create(dev,phys,outs,true,true);
        auto stage=vk::ShaderStageFlagBits::eCompute;
        auto type=vk::DescriptorType::eStorageBuffer;
        vk::DescriptorSetLayoutBinding bindings[]={{0,type,1,stage},{1,type,1,stage}};
        dsl=dev.createDescriptorSetLayoutUnique({{},2,bindings});
        vk::DescriptorPoolSize ps(type,2);
        pool=dev.createDescriptorPoolUnique({{},1,1,&ps});
        ds=dev.allocateDescriptorSets({*pool,1,&*dsl})[0];
        vk::DescriptorBufferInfo info[]={{*input.buf,0,ins},{*output.buf,0,outs}};
        vk::WriteDescriptorSet writes[]={{ds,0,0,1,type,nullptr,info},{ds,1,0,1,type,nullptr,info+1}};
        dev.updateDescriptorSets(2,writes,0,nullptr);
        vk::PushConstantRange pc(stage,0,sizeof(Push));
        layout=dev.createPipelineLayoutUnique({{},1,&*dsl,1,&pc});
        static const uint32_t words[]=
#include "search.inc"
        ;
        if(!blocks)pipeline=kernel(dev,*layout,words,sizeof(words));
        commands=dev.createCommandPoolUnique({{},family});
        cb=dev.allocateCommandBuffers({*commands,vk::CommandBufferLevel::ePrimary,1})[0];
        fence=dev.createFenceUnique({});
    }
    void run(Region** regions,size_t count){
        if(!count||count>capacity)throw std::invalid_argument("region count");
        device->resetCommandPool(*commands);
        cb.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        auto compute=vk::PipelineBindPoint::eCompute;
        cb.bindPipeline(compute,*pipeline);
        cb.bindDescriptorSets(compute,*layout,0,1,&ds,0,nullptr);
        for(unsigned i=0;i<count;i++){
            auto& r=*regions[i];
            if(!r.valid())throw std::invalid_argument("region shape");
            uint32_t cols=r.width+r.nx-1,rows=(r.height-1)*r.step+r.ny;
            uint32_t aligned=(cols+3)&~3u,base=i*bytes,size=r.width*r.height;
            if(size+aligned*rows+4>bytes)throw std::length_error("region bytes");
            auto ptr=static_cast<uint8_t*>(input.ptr)+base;
            for(unsigned y=0;y<r.height;y++)
                std::memcpy(ptr+y*r.width,r.source+y*r.sourceStride,r.width);
            for(unsigned y=0;y<rows;y++)
                std::memcpy(ptr+size+y*aligned,r.reference+y*r.rowStride,cols);
            Push p{base/4,(base+size)/4,r.width,r.height,aligned/4,r.step,r.nx,r.ny,r.skip,i*groups};
            cb.pushConstants(*layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(p),&p);
            cb.dispatch((r.nx*r.ny+63)/64,1,1);
        }
        finish();
        collect(regions,count);
    }
    void finish(bool readbackCopy=false)try{
        const bool timing=activeTimer<times.size();
        if(timing)cb.writeTimestamp(vk::PipelineStageFlagBits::eBottomOfPipe,*timestamps,1);
        vk::MemoryBarrier read(readbackCopy?vk::AccessFlagBits::eTransferWrite:vk::AccessFlagBits::eShaderWrite,
                               vk::AccessFlagBits::eHostRead);
        cb.pipelineBarrier(readbackCopy?vk::PipelineStageFlagBits::eTransfer:vk::PipelineStageFlagBits::eComputeShader,
                           vk::PipelineStageFlagBits::eHost,{},1,&read,0,nullptr,0,nullptr);
        trace.point(cb,DeviceTrace::End);
        cb.end();
        if(trace.requested)trace.host="reset";
        device->resetFences(*fence);
        vk::SubmitInfo submit(0,nullptr,nullptr,1,&cb);
        using Clock=std::chrono::steady_clock;
        auto started=(timing||observeWait||trace.requested)?Clock::now():Clock::time_point{};
        if(trace.requested)trace.starting(std::chrono::duration_cast<std::chrono::nanoseconds>(started.time_since_epoch()).count());
        queue.submit(submit,*fence);
        if(trace.requested){trace.submitted=trace.batch;trace.host="wait";}
        if(device->waitForFences(*fence,true,UINT64_MAX)!=vk::Result::eSuccess)
            throw std::runtime_error("search fence");
        if(trace.requested){trace.completed=trace.batch;trace.host="timestamp";}
        auto completed=(timing||observeWait||trace.requested)?Clock::now():Clock::time_point{};
        double traceGpuMs=0;
        if(trace.requested)trace.ended(std::chrono::duration_cast<std::chrono::nanoseconds>(completed.time_since_epoch()).count(),
                                       std::chrono::duration<double,std::milli>(completed-started).count());
        if(observeWait){
            using Ns=std::chrono::nanoseconds;
            observeWait(waitOwner,std::chrono::duration_cast<Ns>(started.time_since_epoch()).count(),
                        std::chrono::duration_cast<Ns>(completed.time_since_epoch()).count());
        }
        if(timing){
            const double waited=std::chrono::duration<double,std::milli>(completed-started).count();
            uint64_t values[2]{};
            auto result=device->getQueryPoolResults(*timestamps,0,2,sizeof(values),values,sizeof(uint64_t),
                                                     vk::QueryResultFlagBits::e64);
            if(result!=vk::Result::eSuccess)throw std::runtime_error("Vulkan timestamp read");
            const uint64_t mask=timestampBits==64 ? UINT64_MAX : (uint64_t(1)<<timestampBits)-1;
            const double ms=double((values[1]-values[0])&mask)*nsPerTick/1e6;
            traceGpuMs=ms;
            auto& item=times[activeTimer];
            ++item.samples;item.gpuMs+=ms;item.submitMs+=waited;
            if(ms>item.maxMs)item.maxMs=ms;
            activeTimer=StageCount;
        }
        if(trace.requested)trace.finishSample(timing,traceGpuMs);
    }catch(const vk::DeviceLostError&){
        trace.lost(*device,queue);
        throw;
    }
    void collect(Region** regions,size_t count){
        for(unsigned i=0;i<count;i++){
            auto& r=*regions[i];
            auto results=static_cast<const Minimum*>(output.ptr)+i*groups;
            for(unsigned g=0;g<(r.nx*r.ny+63)/64;g++){
                auto m=results[g];
                if(m.cost<r.cost){r.cost=m.cost;r.index=m.index;}
            }
            if(r.index>=r.nx*r.ny||r.cost>255*r.width*r.height)throw std::runtime_error("invalid search result");
        }
    }
};
}
