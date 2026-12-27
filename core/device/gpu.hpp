#pragma once
#include "profile.hpp"
#include "diagnostic28.hpp"
#include <vulkan/vulkan.hpp>
#include <mutex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>

namespace motionvk {
struct Plane { const int16_t* p; ptrdiff_t pitch; };
struct Match { uint32_t index,cost; };
struct Params { uint32_t w,h,block,step; };
struct Buffer {
    vk::UniqueDeviceMemory mem;
    vk::UniqueBuffer buf;
    void *ptr=nullptr;
    bool local=false,cached=false;
    void create(vk::Device dev, vk::PhysicalDevice phys, size_t n, bool readback=false,bool migrate=false){
        vk::BufferUsageFlags usage=vk::BufferUsageFlagBits::eStorageBuffer;
        if(migrate)usage|=vk::BufferUsageFlagBits::eTransferSrc|vk::BufferUsageFlagBits::eTransferDst;
        buf=dev.createBufferUnique({{},n,usage});
        auto req=dev.getBufferMemoryRequirements(*buf);
        auto props=phys.getMemoryProperties();
        auto mask=vk::MemoryPropertyFlagBits::eHostVisible|vk::MemoryPropertyFlagBits::eHostCoherent;
        int best=-1;
        for(uint32_t i=0;i<props.memoryTypeCount;i++){
            auto f=props.memoryTypes[i].propertyFlags;
            if((req.memoryTypeBits&(1u<<i)) && (f&mask)==mask){
                best=int(i);
                if(f & (readback ? vk::MemoryPropertyFlagBits::eHostCached :
                                    vk::MemoryPropertyFlagBits::eDeviceLocal)) break;
            }
        }
        if(best<0)throw std::runtime_error("memory type");
        local=bool(props.memoryTypes[best].propertyFlags&vk::MemoryPropertyFlagBits::eDeviceLocal);
        cached=bool(props.memoryTypes[best].propertyFlags&vk::MemoryPropertyFlagBits::eHostCached);
        mem=dev.allocateMemoryUnique({req.size,uint32_t(best)});
        dev.bindBufferMemory(*buf,*mem,0);
        ptr=dev.mapMemory(*mem,0,n);
    }
};
struct Engine {
    vk::UniqueInstance instance;
    diag28::Debug debug;
    diag28::Debug* labels=&debug;
    std::mutex secondarySubmit;
    vk::PhysicalDevice phys;
    vk::UniqueDevice owner;
    vk::Device handle;
    vk::Device* dev=&handle;
    std::mutex submitLock;
    std::mutex* queueLock=&submitLock;
    bool borrowed=false,linked=false;
    unsigned queues=1;
    uint32_t family=0;
    vk::Queue queue;
    Buffer input,output,stageInput,stageOutput;
    // One output bank on the active device. Each pipeline gets a disjoint
    // descriptor range, and retains the parent until its last fence signals.
    Buffer bank20,cached20;
    vk::Buffer target20{};
    size_t offset20=0;
    unsigned lane20=0;
    std::atomic<unsigned> clients20{0};
    vk::Queue copyQueue;
    vk::CommandBuffer copyCB;
    vk::UniqueSemaphore copyReady;
    bool copyPending=false;
    vk::UniqueDescriptorSetLayout dsl;
    vk::UniqueDescriptorPool pool;
    vk::DescriptorSet ds;
    vk::UniquePipelineLayout layout;
    vk::UniquePipeline pipeline,tree21,residual22;
    void addResidual22(const uint32_t* program,size_t bytes){
        auto module=dev->createShaderModuleUnique({{},bytes,program});
        auto stage=vk::ShaderStageFlagBits::eCompute;
        auto ci=vk::ComputePipelineCreateInfo({},{{},stage,*module,"main"},*layout);
        residual22=dev->createComputePipelineUnique({},ci).value;
    }
    void addTree21(const uint32_t* program,size_t bytes){
        auto module=dev->createShaderModuleUnique({{},bytes,program});
        auto stage=vk::ShaderStageFlagBits::eCompute;
        auto ci=vk::ComputePipelineCreateInfo({},{{},stage,*module,"main"},*layout);
        tree21=dev->createComputePipelineUnique({},ci).value;
    }
    vk::UniqueCommandPool cmdPool;
    vk::UniqueQueryPool timestamps;
    vk::UniqueFence fence;
    vk::UniqueSemaphore timeline;
    uint64_t sequence=0;
    std::vector<vk::CommandBuffer> batch29;
    bool separate30=false,pending30=false;
    bool resetGroup=false;
    bool omitTree29=false,timelineCapable29=false;
    void enableBands29(Engine& parent){
        if(!parent.timelineCapable29)return;
        const char* experiment=std::getenv("VKCF_RESET_POOL");
        resetGroup=experiment && std::strcmp(experiment,"1")==0;
        vk::SemaphoreTypeCreateInfo type(vk::SemaphoreType::eTimeline,0);
        vk::SemaphoreCreateInfo info;
        info.pNext=&type;
        timeline=dev->createSemaphoreUnique(info);
        batch29=dev->allocateCommandBuffers({*cmdPool,vk::CommandBufferLevel::ePrimary,4});
    }
    bool wave=false;
    double setupMs=0;
    double startup[8]{};
    uint32_t validBits=0;
    double period=0;
    std::string name;
    vk::CommandBuffer defaultCmd;
    static constexpr size_t IN=32u<<20,OUT=8u<<20;
    size_t calls=0,blocks=0;
    uint64_t heapBytes=0,budgetBytes=0,usageBytes=0,storageBytes=0;
    unsigned cacheSlots=0,budgetHeap=0;
    double ms=0;
    explicit Engine(bool raster=false,const uint32_t* custom=nullptr,size_t bytes=0,bool narrow=false,bool frames=false,const uint32_t* bw=nullptr,size_t bwBytes=0,Engine* parent=nullptr,size_t slotBytes=0,unsigned requested=0,bool shared15=false,bool localScores=false,bool readback19=false,unsigned range20=0){
        auto start=trace::Clock::now();
        auto prev=start;
        auto stamp=[&](unsigned phase){
            auto now=trace::Clock::now();
            startup[phase]=std::chrono::duration<double,std::milli>(now-prev).count();
            prev=now;
        };
        vk::ApplicationInfo app;
        if(raster||bw||slotBytes)app.apiVersion=std::min(uint32_t(VK_API_VERSION_1_2),vk::enumerateInstanceVersion());
        if(parent){
            labels=parent->labels;++diag28::children;
            borrowed=true;phys=parent->phys;family=parent->family;
            handle=parent->handle;queueLock=parent->queueLock;
            if(shared15){linked=true;queues=parent->queues;if(queues>1)queueLock=&parent->secondarySubmit;}
        }
        vk::PhysicalDevicePipelineExecutablePropertiesFeaturesKHR execFeature;
        if(!parent){
        stamp(0);
        instance=debug.create(app);
        stamp(1);
        int rank=-1;
        for(auto p:instance->enumeratePhysicalDevices()){
            auto info=p.getProperties();
            int score=info.vendorID==0x10de ? 3 : info.deviceType==vk::PhysicalDeviceType::eDiscreteGpu ? 2:1;
            auto fam=p.getQueueFamilyProperties();
            for(uint32_t i=0;i<fam.size();i++)if((fam[i].queueFlags&vk::QueueFlagBits::eCompute)&&score>rank){
                phys=p;family=i;rank=score;
            }
        }
        if(rank<0)throw std::runtime_error("no compute device");
        float priorities[]={0.5f,0.7f,0.5f};
        if(shared15)queues=std::min(3u,phys.getQueueFamilyProperties()[family].queueCount);
        vk::DeviceQueueCreateInfo qi({},family,queues,priorities);
        vk::DeviceCreateInfo info({},1,&qi);
        vk::PhysicalDeviceFeatures enabled;
        if(shared15 && phys.getFeatures().robustBufferAccess){
            enabled.robustBufferAccess=true;info.pEnabledFeatures=&enabled;
        }
        // The combined temporal filter borrows this device and queue.
        if(slotBytes&&shared15&&phys.getFeatures().shaderInt64&&phys.getFeatures().shaderFloat64){
            enabled.shaderInt64=enabled.shaderFloat64=true;info.pEnabledFeatures=&enabled;
        }
        if(narrow){
            if(!phys.getFeatures().shaderInt16)throw std::runtime_error("shaderInt16 unavailable");
            enabled.shaderInt16=true;info.pEnabledFeatures=&enabled;
        }
        vk::PhysicalDeviceTimelineSemaphoreFeatures feature;
        if((raster||(diag28::compact29&&slotBytes)) && app.apiVersion>=VK_API_VERSION_1_2 && phys.getProperties().apiVersion>=VK_API_VERSION_1_2 && !std::getenv("VV_TZ_FENCE")){
            vk::PhysicalDeviceFeatures2 supported;
            supported.pNext=&feature;
            phys.getFeatures2(&supported);
            if(feature.timelineSemaphore)info.pNext=&feature;
        }
        const char* ext=VK_KHR_PIPELINE_EXECUTABLE_PROPERTIES_EXTENSION_NAME;
        if(raster && app.apiVersion>=VK_API_VERSION_1_1 && std::getenv("VV_PIPELINE_STATS")){
            for(auto& x:phys.enumerateDeviceExtensionProperties())if(!std::strcmp(x.extensionName.data(),ext)){
                vk::PhysicalDeviceFeatures2 supported;
                supported.pNext=&execFeature;
                phys.getFeatures2(&supported);
                if(execFeature.pipelineExecutableInfo){
                    execFeature.pNext=const_cast<void*>(info.pNext);
                    info.pNext=&execFeature;
                    info.enabledExtensionCount=1;
                    info.ppEnabledExtensionNames=&ext;
                }
            }
        }
        stamp(2);
        owner=phys.createDeviceUnique(info);handle=*owner;++diag28::owners;
        timelineCapable29=feature.timelineSemaphore;
        if(feature.timelineSemaphore&&raster){
            vk::SemaphoreTypeCreateInfo typeInfo(vk::SemaphoreType::eTimeline,0);
            vk::SemaphoreCreateInfo sem;
            sem.pNext=&typeInfo;
            timeline=dev->createSemaphoreUnique(sem);
        }
        }
        queue=dev->getQueue(family,linked&&queues>1?1:0);
        name=phys.getProperties().deviceName.data();
        validBits=phys.getQueueFamilyProperties()[family].timestampValidBits;
        period=phys.getProperties().limits.timestampPeriod;
        if(validBits) timestamps=dev->createQueryPoolUnique({{},vk::QueryType::eTimestamp,2});
        stamp(3);
        storageBytes=raster?(frames?(128u<<20):IN):(custom?128u:32u)<<20;
        if(slotBytes){
            auto props=phys.getMemoryProperties();
            unsigned heap=0;
            for(unsigned i=0;i<props.memoryHeapCount;i++)
                if((props.memoryHeaps[i].flags&vk::MemoryHeapFlagBits::eDeviceLocal)&&props.memoryHeaps[i].size>heapBytes){
                    heapBytes=props.memoryHeaps[i].size;heap=i;
                }
            if(app.apiVersion>=VK_API_VERSION_1_1&&phys.getProperties().apiVersion>=VK_API_VERSION_1_1){
                for(auto& x:phys.enumerateDeviceExtensionProperties())if(!std::strcmp(x.extensionName.data(),VK_EXT_MEMORY_BUDGET_EXTENSION_NAME)){
                    vk::PhysicalDeviceMemoryBudgetPropertiesEXT b;
                    vk::PhysicalDeviceMemoryProperties2 p2;
                    p2.pNext=&b;phys.getMemoryProperties2(&p2);
                    budgetHeap=heap;budgetBytes=b.heapBudget[heap];usageBytes=b.heapUsage[heap];break;
                }
            }
            const auto available=budgetBytes?budgetBytes-std::min(budgetBytes,usageBytes):heapBytes/2;
            cacheSlots=requested?requested:(available>=(2ull<<30)?8u:available>=(1ull<<30)?6u:4u);
            while(cacheSlots>=4){
                storageBytes=256+slotBytes*(cacheSlots+1);
                if(storageBytes<=phys.getProperties().limits.maxStorageBufferRange&&storageBytes+OUT<=available/2)break;
                cacheSlots-=2;
            }
            if(cacheSlots<4)throw std::runtime_error("Insufficient Vulkan cache budget");
        }
        input.create(*dev,phys,storageBytes,false,slotBytes!=0);
        lane20=range20;
        if(range20){
            // The analysis owns the storage. RD, TZ, filters and lattice
            // never write one another's ranges, even when queues overlap.
            if(range20>5 || ((range20==1)!=(parent==nullptr)))throw std::logic_error("Vulkan output range");
            if(!parent)bank20.create(*dev,phys,2*OUT,false,true);
            auto& root=parent?*parent:*this;
            if(!root.bank20.ptr)throw std::logic_error("Vulkan parent has no output bank");
            // Read-heavy consumers use a second cacheable bank.
            auto& bank=range20<=2?root.bank20:root.cached20;
            if(!parent)cached20.create(*dev,phys,3*OUT,true,true);
            offset20=(range20<=2?range20-1:range20-3)*OUT;
            target20=*bank.buf;output.ptr=static_cast<char*>(bank.ptr)+offset20;
            output.local=bank.local;output.cached=bank.cached;
            root.clients20.fetch_or(1u<<(range20-1));
            if(parent&&range20!=3){queue=parent->queue;queueLock=parent->queueLock;}
        }else{
            output.create(*dev,phys,OUT,(raster||custom)&&!localScores,readback19);target20=*output.buf;
        }
        if(readback19)stageOutput.create(*dev,phys,OUT,true,true);
        stamp(4);
        auto stage=vk::ShaderStageFlagBits::eCompute;
        auto type=vk::DescriptorType::eStorageBuffer;
        vk::DescriptorSetLayoutBinding bindings[]={{0,type,1,stage},{1,type,1,stage},{2,type,1,stage}};
        dsl=dev->createDescriptorSetLayoutUnique({{},3,bindings});
        vk::DescriptorPoolSize ps(type,3);
        pool=dev->createDescriptorPoolUnique({{},1,1,&ps});
        ds=dev->allocateDescriptorSets({*pool,1,&*dsl})[0];
        vk::DescriptorBufferInfo bi[]={{*input.buf,0,storageBytes},{target20,offset20,OUT},
            {parent&&!linked?*parent->input.buf:*input.buf,0,parent&&!linked?(128u<<20):std::min<uint64_t>(IN,storageBytes)}};
        vk::WriteDescriptorSet writes[]={{ds,0,0,1,type,nullptr,&bi[0]},{ds,1,0,1,type,nullptr,&bi[1]},{ds,2,0,1,type,nullptr,&bi[2]}};
        dev->updateDescriptorSets(3,writes,0,nullptr);
        vk::PushConstantRange pc(stage,0,sizeof(Params));
        layout=dev->createPipelineLayoutUnique({{},1,&*dsl,1,&pc});
        static const uint32_t code[]=
#include "motion.inc"
        ;
        static const uint32_t tzCode[]=
#include "tz.inc"
        ;
        static const uint32_t waveCode[]=
#include "wave.inc"
        ;
        if((raster||bw) && app.apiVersion>=VK_API_VERSION_1_1 && phys.getProperties().apiVersion>=VK_API_VERSION_1_1){
            vk::PhysicalDeviceSubgroupProperties sub;
            vk::PhysicalDeviceProperties2 props;
            props.pNext=&sub;phys.getProperties2(&props);
            wave=sub.subgroupSize==32 && bool(sub.supportedStages&vk::ShaderStageFlagBits::eCompute)
                 && bool(sub.supportedOperations&vk::SubgroupFeatureFlagBits::eArithmetic)
                 && !std::getenv("VV_TZ_PORTABLE");
            if(bw){
                wave=wave&&phys.getProperties().vendorID==0x10de&&name.find("RTX 50")!=std::string::npos;
                if(wave){custom=bw;bytes=bwBytes;}
            }else if(wave){custom=waveCode;bytes=sizeof(waveCode);}
        }
        auto shader=dev->createShaderModuleUnique({{},custom?bytes:(raster?sizeof(tzCode):sizeof(code)),custom?custom:(raster?tzCode:code)});
        auto ci=vk::ComputePipelineCreateInfo({},{{},stage,*shader,"main"},*layout);
        if(execFeature.pipelineExecutableInfo)ci.flags|=vk::PipelineCreateFlagBits::eCaptureStatisticsKHR;
        stamp(5);
        pipeline=dev->createComputePipelineUnique({},ci).value;
        if(execFeature.pipelineExecutableInfo){
            auto properties=reinterpret_cast<PFN_vkGetPipelineExecutablePropertiesKHR>(
                vkGetDeviceProcAddr(*dev,"vkGetPipelineExecutablePropertiesKHR"));
            auto query=reinterpret_cast<PFN_vkGetPipelineExecutableStatisticsKHR>(
                vkGetDeviceProcAddr(*dev,"vkGetPipelineExecutableStatisticsKHR"));
            VkPipelineInfoKHR pi{VK_STRUCTURE_TYPE_PIPELINE_INFO_KHR,nullptr,*pipeline};
            uint32_t n=0;
            if(properties&&query&&properties(*dev,&pi,&n,nullptr)==VK_SUCCESS){
                for(uint32_t i=0;i<n;i++){
                    VkPipelineExecutableInfoKHR ei{VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_INFO_KHR,nullptr,*pipeline,i};
                    uint32_t k=0;
                    if(query(*dev,&ei,&k,nullptr)!=VK_SUCCESS||!k)continue;
                    std::vector<VkPipelineExecutableStatisticKHR> items(k);
                    for(auto& a:items)a.sType=VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_STATISTIC_KHR;
                    if(query(*dev,&ei,&k,items.data())!=VK_SUCCESS)continue;
                    for(auto& a:items){
                        double value=a.format==VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_FLOAT64_KHR?a.value.f64:
                          a.format==VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_INT64_KHR?double(a.value.i64):
                          a.format==VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_BOOL32_KHR?double(a.value.b32):double(a.value.u64);
                        std::fprintf(stderr,"[TZ shader %u] %s = %.10g (%s)\n",i,a.name,value,a.description);
                    }
                }
            }
        }
        stamp(6);
        cmdPool=dev->createCommandPoolUnique({vk::CommandPoolCreateFlagBits::eResetCommandBuffer,family});
        defaultCmd=dev->allocateCommandBuffers({*cmdPool,vk::CommandBufferLevel::ePrimary,1})[0];
        fence=dev->createFenceUnique({});
        if(shared15&&!parent&&queues>=3&&slotBytes){
            copyQueue=dev->getQueue(family,2);
            copyCB=dev->allocateCommandBuffers({*cmdPool,vk::CommandBufferLevel::ePrimary,1})[0];
            copyReady=dev->createSemaphoreUnique({});
            stageInput.create(*dev,phys,slotBytes,true,true);
        }
        stamp(7);
        setupMs=trace::elapsed(start);
        if(!raster&&!custom)trace::vkdata.setup=setupMs;
    }
    // Called only by the owner after dispatch has completed. Never replace
    // a descriptor while command buffers are pending.
    uint64_t availableNow(){
        if(!budgetBytes)return heapBytes/2;
        vk::PhysicalDeviceMemoryBudgetPropertiesEXT b;
        vk::PhysicalDeviceMemoryProperties2 p;
        p.pNext=&b;phys.getMemoryProperties2(&p);
        return b.heapBudget[budgetHeap]-std::min(b.heapBudget[budgetHeap],b.heapUsage[budgetHeap]);
    }
    bool resizeCache(unsigned slots,size_t stride){
        const size_t bytes=256+stride*(slots+1);
        if(bytes>phys.getProperties().limits.maxStorageBufferRange)return false;
        Buffer next;
        try{next.create(*dev,phys,bytes,false,true);}catch(const std::exception&){return false;}
        if(!next.local&&input.local){dev->unmapMemory(*next.mem);return false;}
        // Slot offsets stay identical. Only migrate the common resident range.
        // Host reads from uncached BAR memory can stall the frame worker.
        const auto compute=vk::PipelineStageFlagBits::eComputeShader;
        const auto transfer=vk::PipelineStageFlagBits::eTransfer;
        vk::MemoryBarrier before(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eTransferRead);
        vk::MemoryBarrier after(vk::AccessFlagBits::eTransferWrite,vk::AccessFlagBits::eShaderRead|vk::AccessFlagBits::eShaderWrite);
        vk::BufferCopy region(256+stride,256+stride,std::min(slots,cacheSlots)*stride);
        auto cb=defaultCmd;
        cb.reset();cb.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        cb.pipelineBarrier(compute,transfer,{},1,&before,0,nullptr,0,nullptr);
        cb.copyBuffer(*input.buf,*next.buf,1,&region);
        cb.pipelineBarrier(transfer,compute,{},1,&after,0,nullptr,0,nullptr);
        cb.end();
        dev->resetFences(*fence);
        vk::SubmitInfo copy(0,nullptr,nullptr,1,&cb);
        {std::lock_guard<std::mutex> lock(*queueLock);queue.submit(copy,*fence);}
        if(dev->waitForFences(*fence,true,UINT64_MAX)!=vk::Result::eSuccess)
            throw std::runtime_error("Vulkan cache copy");
        vk::DescriptorBufferInfo bi[]={{*next.buf,0,bytes},{*next.buf,0,std::min<uint64_t>(IN,bytes)}};
        vk::WriteDescriptorSet w[]={{ds,0,0,1,vk::DescriptorType::eStorageBuffer,nullptr,&bi[0]},
            {ds,2,0,1,vk::DescriptorType::eStorageBuffer,nullptr,&bi[1]}};
        dev->updateDescriptorSets(2,w,0,nullptr);
        if(input.ptr)dev->unmapMemory(*input.mem);
        auto old=std::move(input);
        input=std::move(next);
        storageBytes=bytes;cacheSlots=slots;
        return true;
    }
    // The compute fence from the previous frame guarantees that both this
    // command buffer and its binary semaphore are available for reuse.
    void stageOriginal(size_t bytes){
        diag28::Scope scope("Copy submit");
        copyCB.reset();copyCB.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        vk::BufferCopy region(0,256,(bytes+3)&~size_t(3));
        // Slot zero is reused across copy submissions on this queue.
        vk::MemoryBarrier overwrite(vk::AccessFlagBits::eTransferWrite,vk::AccessFlagBits::eTransferWrite);
        copyCB.pipelineBarrier(vk::PipelineStageFlagBits::eTransfer,vk::PipelineStageFlagBits::eTransfer,{},1,&overwrite,0,nullptr,0,nullptr);
        copyCB.copyBuffer(*stageInput.buf,*input.buf,1,&region);
        copyCB.end();
        vk::SubmitInfo job(0,nullptr,nullptr,1,&copyCB,1,&*copyReady);
        copyQueue.submit(job,vk::Fence{});copyPending=true;++diag28::copies;
    }
    ~Engine(){
        // A failed submit/wait can leave a command buffer in flight.
        // A borrowed device may still have other users. Serialize only this queue.
        if(owner){
            const auto rc=vkDeviceWaitIdle(VkDevice(handle));
            diag28::closeStatus(rc);
        }else if(queue){
            std::lock_guard<std::mutex> lock(*queueLock);
            diag28::closeStatus(vkQueueWaitIdle(VkQueue(queue)));
        }
        if(stageInput.ptr)dev->unmapMemory(*stageInput.mem);
        if(stageOutput.ptr)dev->unmapMemory(*stageOutput.mem);
        std::fprintf(stderr,"[motion-vk] calls=%zu blocks=%zu total_ms=%.3f\n",calls,blocks,ms);
        dev->unmapMemory(*input.mem);
        if(!lane20&&output.ptr)dev->unmapMemory(*output.mem);
        if(bank20.ptr)dev->unmapMemory(*bank20.mem);
        if(cached20.ptr)dev->unmapMemory(*cached20.mem);
    }
    void run(const std::vector<Plane>& planes,Params p,uint32_t nx,uint32_t ny,std::vector<Match>& result){
        auto start=std::chrono::steady_clock::now();
        auto& v=trace::vkdata;
        v.gpu=name;
        const size_t size=size_t(p.w)*p.h;
        size_t count=size_t(nx)*ny*(planes.size()-1);
        if(size*planes.size()*2>(32u<<20)||count*sizeof(Match)>OUT)throw std::runtime_error("batch too large");
        auto dst=static_cast<int16_t*>(input.ptr);
        for(auto plane:planes)for(uint32_t y=0;y<p.h;y++){
            std::memcpy(dst,plane.p+y*plane.pitch,p.w*2);
            dst+=p.w;
        }
        v.upload+=trace::elapsed(start);
        dispatch(nx,ny,uint32_t(planes.size()-1),p);
        auto read=trace::Clock::now();
        result.resize(count);
        std::memcpy(result.data(),output.ptr,count*sizeof(Match));
        v.download+=trace::elapsed(read);
        v.blocks+=count;++v.calls;
        ++calls;blocks+=count;
        ms+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    }
    void dispatch(uint32_t nx,uint32_t ny,uint32_t nz,Params p={},trace::Vulkan& v=trace::vkdata,uint32_t flat=0,size_t readback=0,unsigned index29=0,bool defer29=false){
        // Each band owns its command buffer up to the final timeline value.
        // The caller finalizes every group before reusing any buffer or input.
        if(pending30||(separate30&&timeline))throw std::runtime_error("Pending RD30 source");
        if((index29||defer29) && (!timeline||copyPending||index29>=batch29.size()||(defer29&&readback)))
            throw std::runtime_error("RD29 timeline group");
        auto cb=batch29.empty()?defaultCmd:batch29.at(index29);
        diag28::Scope scope(lane20==1?"Source submit + wait":lane20==2?(p.block==65527?"TU submit + wait":"Map band submit + wait"):lane20==3?"TZ submit + wait":lane20==4?"Filter submit + wait":"Subpel submit + wait");
        auto submit=trace::Clock::now();
        // Experimental: this reconstruction-only pool has no independent
        // copy buffer. Index zero follows a completed timeline group.
        if(resetGroup && !batch29.empty() && !copyCB){
            if(!index29){dev->resetCommandPool(*cmdPool);++diag28::poolResets;}
        }else cb.reset();
        cb.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        labels->start(cb,lane20==1?"RD source":lane20==2?(p.block==65527?"Residual TU":"RD reconstructed"):lane20==3?"TZ":lane20==4?"Filters":lane20==5?"Subpel":"Compute");
        cb.bindPipeline(vk::PipelineBindPoint::eCompute,*pipeline);
        cb.bindDescriptorSets(vk::PipelineBindPoint::eCompute,*layout,0,1,&ds,0,nullptr);
        cb.pushConstants(*layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(p),&p);
        if(timestamps&&!index29){
            cb.resetQueryPool(*timestamps,0,2);
            cb.writeTimestamp(vk::PipelineStageFlagBits::eTopOfPipe,*timestamps,0);
        }
        if(p.block==65531||p.block==65530||p.block==65529){
            const auto stage=vk::PipelineStageFlagBits::eComputeShader;
            vk::MemoryBarrier dep(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eShaderRead|vk::AccessFlagBits::eShaderWrite);
            cb.pipelineBarrier(stage,stage,{},1,&dep,0,nullptr,0,nullptr);
            cb.dispatch((p.w/2+63)/64,p.h/2,nz+1);
            cb.pipelineBarrier(stage,stage,{},1,&dep,0,nullptr,0,nullptr);
            p.step=1;
            cb.pushConstants(*layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(p),&p);
            if(p.block==65530||p.block==65529){
                cb.dispatch(256,((p.w/16)*(p.h/16)+255)/256,nz);
                cb.pipelineBarrier(stage,stage,{},1,&dep,0,nullptr,0,nullptr);
                if(p.block==65529){
                    // The primary reference and all motion maps are now resident.
                    p.step=3;
                    cb.pushConstants(*layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(p),&p);
                    cb.dispatch(256,((p.w/16)*(p.h/16)+255)/256,1);
                    cb.pipelineBarrier(stage,stage,{},1,&dep,0,nullptr,0,nullptr);
                }
                p.step=2;
                cb.pushConstants(*layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(p),&p);
            }
        }
        if(p.block==65532){
            const auto stage=vk::PipelineStageFlagBits::eComputeShader;
            vk::MemoryBarrier dep(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eShaderRead|vk::AccessFlagBits::eShaderWrite);
            // step = 4*slot + phase. Cached SAT reads also depend on the previous submission.
            cb.pipelineBarrier(stage,stage,{},1,&dep,0,nullptr,0,nullptr);
            while((p.step&3u)<2){
                cb.dispatch((((p.step&1u)?p.w:p.h)+63)/64,1,1);
                cb.pipelineBarrier(stage,stage,{},1,&dep,0,nullptr,0,nullptr);
                ++p.step;
                cb.pushConstants(*layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(p),&p);
            }
        }
        if(p.block==65533){
            const auto stage=vk::PipelineStageFlagBits::eComputeShader;
            vk::MemoryBarrier dep(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eShaderRead|vk::AccessFlagBits::eShaderWrite);
            for(p.step=0;p.step<2;++p.step){
                cb.pushConstants(*layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(p),&p);
                cb.dispatch(((p.step?p.w:p.h)+63)/64,1,1);
                cb.pipelineBarrier(stage,stage,{},1,&dep,0,nullptr,0,nullptr);
            }
            cb.pushConstants(*layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(p),&p);
        }
        if(p.block==65534){
            auto levels=p;levels.block=65533;
            cb.pushConstants(*layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(levels),&levels);
            cb.dispatch(nx,ny,nz+1);
            vk::MemoryBarrier ready(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eShaderRead);
            const auto stage=vk::PipelineStageFlagBits::eComputeShader;
            cb.pipelineBarrier(stage,stage,{},1,&ready,0,nullptr,0,nullptr);
            cb.pushConstants(*layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(p),&p);
        }
        // Pack heterogeneous TZ grids in one dimension, then reduce by CTU.
        if(residual22 && p.block==65527){
            cb.bindPipeline(vk::PipelineBindPoint::eCompute,*residual22);
            cb.dispatch(1,1,1);
        }else if(residual22){
            ++diag28::bands;
            // Disjoint bands; no host waits between bands and the tree.
            for(uint32_t row=0;row<(ny+1)/2;row+=4){
                auto sp=p;sp.block=row+(p.step>>24);
                cb.pushConstants(*layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(sp),&sp);
                cb.dispatch((nx+1)/2,std::min(4u,(ny+1)/2-row),1);
            }
            if(!omitTree29){
            cb.bindPipeline(vk::PipelineBindPoint::eCompute,*tree21);
            cb.pushConstants(*layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(p),&p);
            if(ny>=2)cb.dispatch(nx/2,ny/2,1);
            }
        }else if(tree21){
            // One queue submission, disjoint output ranges. Limit each dense
            // dispatch to two modes. The tree has its own workgroup layout.
            for(uint32_t mode=0;mode<nz;mode+=2){
                auto sp=p;sp.block=mode;
                cb.pushConstants(*layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(sp),&sp);
                cb.dispatch((nx+7)/8,(ny+3)/4,std::min(2u,nz-mode));
            }
            cb.bindPipeline(vk::PipelineBindPoint::eCompute,*tree21);
            cb.pushConstants(*layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(p),&p);
            cb.dispatch(nx/2,ny/2,1);
        }else if(flat){
            p.step=ny;
            cb.pushConstants(*layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(p),&p);
            cb.dispatch(flat,1,1);
        }else
        cb.dispatch(!p.block && p.h && p.step ? p.step : nx,ny,nz);
        if(p.block==3 && wave){
            vk::MemoryBarrier visible(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eShaderRead);
            cb.pipelineBarrier(vk::PipelineStageFlagBits::eComputeShader,vk::PipelineStageFlagBits::eComputeShader,{},1,&visible,0,nullptr,0,nullptr);
        }
        if(p.block==65535){
            const auto stage=vk::PipelineStageFlagBits::eComputeShader;
            vk::MemoryBarrier dependency(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eShaderRead|vk::AccessFlagBits::eShaderWrite);
            for(p.step=1;p.step<6;++p.step){
                cb.pipelineBarrier(stage,stage,{},1,&dependency,0,nullptr,0,nullptr);
                cb.pushConstants(*layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(p),&p);
                cb.dispatch((p.step&1)?1:8,ny,1);
            }
        }
        if(p.block==0){
            vk::MemoryBarrier compute(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eShaderRead);
            cb.pipelineBarrier(vk::PipelineStageFlagBits::eComputeShader,vk::PipelineStageFlagBits::eComputeShader,{},1,&compute,0,nullptr,0,nullptr);
            if(p.h){
                p.block=2;
                cb.pushConstants(*layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(p),&p);
                cb.dispatch(nx,ny,1);
                cb.pipelineBarrier(vk::PipelineStageFlagBits::eComputeShader,vk::PipelineStageFlagBits::eComputeShader,{},1,&compute,0,nullptr,0,nullptr);
            }
            p.block=1;
            cb.pushConstants(*layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(p),&p);
            cb.dispatch(1,ny,1);
        }
        if(timestamps&&!defer29)cb.writeTimestamp(vk::PipelineStageFlagBits::eBottomOfPipe,*timestamps,1);
        const auto compute=vk::PipelineStageFlagBits::eComputeShader;
        const auto transfer=vk::PipelineStageFlagBits::eTransfer;
        if(readback){
            if(readback>OUT||!stageOutput.ptr)throw std::runtime_error("Invalid staged Vulkan readback");
            vk::MemoryBarrier visible(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eTransferRead);
            cb.pipelineBarrier(compute,transfer,{},1,&visible,0,nullptr,0,nullptr);
            vk::BufferCopy region(offset20,0,readback);
            cb.copyBuffer(target20,*stageOutput.buf,1,&region);
        }
        vk::MemoryBarrier barrier(readback?vk::AccessFlagBits::eTransferWrite:vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eHostRead);
        if(!defer29)cb.pipelineBarrier(readback?transfer:compute,vk::PipelineStageFlagBits::eHost,{},1,&barrier,0,nullptr,0,nullptr);
        labels->finish(cb);cb.end();
        ++diag28::submits;
        vk::SubmitInfo sub(0,nullptr,nullptr,1,&cb);
        vk::PipelineStageFlags waitStage=vk::PipelineStageFlagBits::eComputeShader;
        if(copyPending){
            sub.waitSemaphoreCount=1;sub.pWaitSemaphores=&*copyReady;sub.pWaitDstStageMask=&waitStage;
        }
        if(timeline){
            ++sequence;
            vk::TimelineSemaphoreSubmitInfo value(0,nullptr,1,&sequence);
            sub.pNext=&value;sub.signalSemaphoreCount=1;sub.pSignalSemaphores=&*timeline;
            {std::lock_guard<std::mutex> lock(*queueLock);queue.submit(sub,vk::Fence{});}
            if(defer29){v.submitWait+=trace::elapsed(submit);return;}
            vk::SemaphoreWaitInfo wait({},1,&*timeline,&sequence);
            if(dev->waitSemaphores(wait,UINT64_MAX)!=vk::Result::eSuccess)
                throw std::runtime_error("Vulkan timeline");
        }else{
            dev->resetFences(*fence);
            {std::lock_guard<std::mutex> lock(*queueLock);queue.submit(sub,*fence);}
            if(separate30){
                pending30=true;v.submitWait+=trace::elapsed(submit);return;
            }
            if(dev->waitForFences(*fence,true,UINT64_MAX)!=vk::Result::eSuccess)
                throw std::runtime_error("Vulkan fence");
        }
        copyPending=false;
        v.submitWait+=trace::elapsed(submit);
        collect30(v);
    }
    bool busy30()const{
        return pending30&&dev->getFenceStatus(*fence)==vk::Result::eNotReady;
    }
    void complete30(trace::Vulkan& v){
        if(!pending30)return;
        auto since=trace::Clock::now();
        if(dev->waitForFences(*fence,true,UINT64_MAX)!=vk::Result::eSuccess)
            throw std::runtime_error("RD30 source fence");
        v.submitWait+=trace::elapsed(since);
        pending30=copyPending=false;
        collect30(v);
    }
    void collect30(trace::Vulkan& v){
        if(timestamps){
            uint64_t ticks[2]{};
            if(vkGetQueryPoolResults(VkDevice(*dev),VkQueryPool(*timestamps),0,2,sizeof(ticks),ticks,sizeof(uint64_t),VK_QUERY_RESULT_64_BIT|VK_QUERY_RESULT_WAIT_BIT)==VK_SUCCESS){
                uint64_t mask=~uint64_t(0)>>(64-validBits);
                v.device+=double((ticks[1]-ticks[0])&mask)*period/1e6;
                ++v.queries;
            }
        }
    }
};
inline bool search(const std::vector<Plane>& planes,Params p,uint32_t nx,uint32_t ny,std::vector<Match>& result){
    static std::mutex mutex;
    std::lock_guard<std::mutex> lock(mutex);
    static bool failed=false;
    if(failed)return false;
    try{static Engine engine;engine.run(planes,p,nx,ny,result);return true;}
    catch(const std::exception& e){
        failed=true;trace::vkdata.failed=true;
        std::fprintf(stderr,"[motion-vk] CPU fallback: %s\n",e.what());
        return false;
    }
}
}
