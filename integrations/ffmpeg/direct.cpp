#include "../../core/memory/vram.hpp"
#include "../../compute/kernel.hpp"
#include "direct.hpp"
extern "C" {
#include <libavutil/hwcontext_vulkan.h>
}
#include <array>
#include <limits>
#include <vector>
namespace vkcf {
struct Direct::Impl {
    AVBufferRef* ref=nullptr;
    vk::Device dev;
    vk::Queue queue;
    uint32_t family=0,width=0,height=0;
    bool ten=false;
    memory::Buffer input,output;
    vk::UniqueDescriptorSetLayout dsl;
    vk::UniqueDescriptorPool pool;
    vk::DescriptorSet ds;
    vk::UniquePipelineLayout layout;
    vk::UniquePipeline pipeline;
    vk::UniqueCommandPool commands;
    vk::CommandBuffer cb;
    vk::UniqueFence fence;

    Impl(AVFrame* f,unsigned q){
        auto ctx=reinterpret_cast<AVHWFramesContext*>(f->hw_frames_ctx->data);
        auto hw=static_cast<AVVulkanDeviceContext*>(ctx->device_ctx->hwctx);
        dev=hw->act_dev;family=q;width=f->width;height=f->height;
        ten=ctx->sw_format==AV_PIX_FMT_P010LE;
        VkDeviceQueueInfo2 qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_INFO_2,nullptr,hw->queue_flags,family,0};
        VkQueue raw{};vkGetDeviceQueue2(hw->act_dev,&qi,&raw);queue=raw;
        if(!queue)throw std::runtime_error("FFmpeg Vulkan queue");
        uint32_t bytes=width*height*3;
        input.create(dev,hw->phys_dev,bytes,false,true);
        output.create(dev,hw->phys_dev,bytes,true);
        auto stage=vk::ShaderStageFlagBits::eCompute;
        auto type=vk::DescriptorType::eStorageBuffer;
        vk::DescriptorSetLayoutBinding bindings[]={{0,type,1,stage},{1,type,1,stage}};
        dsl=dev.createDescriptorSetLayoutUnique({{},2,bindings});
        vk::DescriptorPoolSize ps(type,2);
        pool=dev.createDescriptorPoolUnique({{},1,1,&ps});
        ds=dev.allocateDescriptorSets({*pool,1,&*dsl})[0];
        vk::DescriptorBufferInfo info[]={{*input.buf,0,bytes},{*output.buf,0,bytes}};
        vk::WriteDescriptorSet writes[]={{ds,0,0,1,type,nullptr,info},{ds,1,0,1,type,nullptr,info+1}};
        dev.updateDescriptorSets(2,writes,0,nullptr);
        vk::PushConstantRange pc(stage,0,8);
        layout=dev.createPipelineLayoutUnique({{},1,&*dsl,1,&pc});
        static const uint32_t words[]=
#include "unpack.inc"
        ;
        pipeline=compute::kernel(dev,*layout,words,sizeof(words));
        commands=dev.createCommandPoolUnique({{},family});
        cb=dev.allocateCommandBuffers({*commands,vk::CommandBufferLevel::ePrimary,1})[0];
        fence=dev.createFenceUnique({});
        ref=av_buffer_ref(f->hw_frames_ctx);
        if(!ref)throw std::bad_alloc();
    }
};
Direct::Direct()=default;
Direct::~Direct(){
    if(impl){
        auto ref=impl->ref;impl.reset();av_buffer_unref(&ref);
    }
}
bool Direct::unpack(AVFrame* f,uint8_t* dst[3],int stride[3]){
    if(!f||!f->hw_frames_ctx||f->format!=AV_PIX_FMT_VULKAN||f->width%4||f->height%2||
        f->width<4||f->height<2||f->width>8192||f->height>8192)return false;
    auto ctx=reinterpret_cast<AVHWFramesContext*>(f->hw_frames_ctx->data);
    auto hw=static_cast<AVVulkanDeviceContext*>(ctx->device_ctx->hwctx);
    auto frames=static_cast<AVVulkanFramesContext*>(ctx->hwctx);
    auto v=reinterpret_cast<AVVkFrame*>(f->data[0]);
    if(!v||!frames->lock_frame||!frames->unlock_frame||!(frames->usage&VK_IMAGE_USAGE_TRANSFER_SRC_BIT)||
       (ctx->sw_format!=AV_PIX_FMT_P010LE&&ctx->sw_format!=AV_PIX_FMT_NV12))return false;
    for(int i=0;i<3;i++)if(!dst[i]||stride[i]<(i?1:2)*f->width)return false;
    int family=-1;
    for(int i=0;i<hw->nb_qf;i++)if((hw->qf[i].flags&VK_QUEUE_COMPUTE_BIT)&&hw->qf[i].num>0){family=hw->qf[i].idx;break;}
    if(family<0)return false;
    if(!impl)impl=std::make_unique<Impl>(f,family);
    auto& x=*impl;
    if(x.ref->data!=f->hw_frames_ctx->data||int(x.width)!=f->width||int(x.height)!=f->height)return false;
    const unsigned n=v->img[1]?2u:1u;
    auto cb=x.cb;
    auto transfer=vk::PipelineStageFlagBits::eTransfer,compute=vk::PipelineStageFlagBits::eComputeShader;
    vk::Semaphore sems[2];uint64_t wait[2],signal[2];
    vk::PipelineStageFlags stages[2]={transfer,transfer};
    x.dev.resetCommandPool(*x.commands);

    {
        frames->lock_frame(ctx,v);
        struct Unlock {AVVulkanFramesContext* frames;AVHWFramesContext* ctx;AVVkFrame* v;
            ~Unlock(){frames->unlock_frame(ctx,v);}} unlock{frames,ctx,v};
        for(unsigned i=0;i<n;i++){
            if(!v->sem[i]||v->sem_value[i]==UINT64_MAX||
               (v->queue_family[i]!=VK_QUEUE_FAMILY_IGNORED&&v->queue_family[i]!=x.family))return false;
        }
        cb.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        for(unsigned i=0;i<n;i++){
            sems[i]=v->sem[i];wait[i]=v->sem_value[i];signal[i]=wait[i]+1;
            vk::ImageMemoryBarrier b({},vk::AccessFlagBits::eTransferRead,
                vk::ImageLayout(v->layout[i]),vk::ImageLayout::eTransferSrcOptimal,
                VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED,v->img[i],
                {vk::ImageAspectFlagBits::eColor,0,1,0,1});
            cb.pipelineBarrier(transfer,transfer,{},0,nullptr,0,nullptr,1,&b);
        }
        uint32_t count=x.width*x.height;
        for(unsigned i=0;i<2;i++){
            auto aspect=n==2?vk::ImageAspectFlagBits::eColor:
                (i?vk::ImageAspectFlagBits::ePlane1:vk::ImageAspectFlagBits::ePlane0);
            vk::BufferImageCopy copy(i?count*(x.ten?2:1):0,0,0,{aspect,0,0,1},
                {0,0,0},{x.width>>i,x.height>>i,1});
            cb.copyImageToBuffer(v->img[n==2?i:0],vk::ImageLayout::eTransferSrcOptimal,*x.input.buf,1,&copy);
        }
        vk::MemoryBarrier read(vk::AccessFlagBits::eTransferWrite,vk::AccessFlagBits::eShaderRead);
        cb.pipelineBarrier(transfer,compute,{},1,&read,0,nullptr,0,nullptr);
        cb.bindPipeline(vk::PipelineBindPoint::eCompute,*x.pipeline);
        cb.bindDescriptorSets(vk::PipelineBindPoint::eCompute,*x.layout,0,1,&x.ds,0,nullptr);
        uint32_t pc[]={count,uint32_t(x.ten)};
        cb.pushConstants(*x.layout,vk::ShaderStageFlagBits::eCompute,0,8,pc);
        cb.dispatch((count/2+255)/256,1,1);
        vk::MemoryBarrier host(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eHostRead);
        cb.pipelineBarrier(compute,vk::PipelineStageFlagBits::eHost,{},1,&host,0,nullptr,0,nullptr);
        cb.end();
        x.dev.resetFences(*x.fence);
        vk::TimelineSemaphoreSubmitInfo timeline(n,wait,n,signal);
        vk::SubmitInfo submit(n,sems,stages,1,&cb,n,sems,&timeline);
#if FF_API_VULKAN_SYNC_QUEUES
        if(hw->lock_queue)hw->lock_queue(ctx->device_ctx,x.family,0);
#endif
        auto rc=x.queue.submit(1,&submit,*x.fence);
#if FF_API_VULKAN_SYNC_QUEUES
        if(hw->unlock_queue)hw->unlock_queue(ctx->device_ctx,x.family,0);
#endif
        if(rc!=vk::Result::eSuccess)throw std::runtime_error("FFmpeg Vulkan submit");
        for(unsigned i=0;i<n;i++){
            v->sem_value[i]=signal[i];v->access[i]=VK_ACCESS_2_TRANSFER_READ_BIT;
            v->layout[i]=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        }
    }
    if(x.dev.waitForFences(*x.fence,true,UINT64_MAX)!=vk::Result::eSuccess)
        throw std::runtime_error("FFmpeg Vulkan wait");
    auto src=static_cast<uint8_t*>(x.output.ptr);
    for(int i=0;i<3;i++){
        const int row=i?f->width:2*f->width;
        for(int y=0;y<(f->height>>(i!=0));y++,src+=row)std::memcpy(dst[i]+size_t(y)*stride[i],src,row);
    }
    return true;
}
}
