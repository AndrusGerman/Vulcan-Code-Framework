#include <vkcf/blocks.h>
#include "../motion/search.hpp"
#include <memory>

static_assert(sizeof(vkcf_result8)==194*4 && sizeof(vkcf_quant8)==28);
struct vkcf_blocks {
    vkcf::compute::Search context{true};
    vk::UniquePipeline pipeline;
    vkcf_blocks(){
        static const uint32_t code[]=
#include "blocks.inc"
        ;
        pipeline=vkcf::compute::kernel(*context.device,*context.layout,code,sizeof(code));
    }
};
int vkcf_blocks_open(vkcf_blocks** ptr)try{
    if(!ptr)return VKCF_INVALID;
    *ptr=nullptr;
    *ptr=new vkcf_blocks();
    return VKCF_OK;
}catch(...){return VKCF_GPU_ERROR;}
void vkcf_blocks_close(vkcf_blocks* p){delete p;}
int vkcf_blocks_run(vkcf_blocks* p,const int16_t* data,uint32_t count,const vkcf_quant8* q,vkcf_result8* out)try{
    if(!p||!data||!q||!out||!count||count>1024||q->boost>1)return VKCF_INVALID;
    for(int k=0;k<2;k++)
        if(q->round[k]>65535||q->quant[k]>(1u<<20)||q->dequant[k]>65535)return VKCF_INVALID;
    auto& s=p->context;
    auto ptr=static_cast<int32_t*>(s.input.ptr);
    for(uint32_t i=0;i<64*count;i++){
        if(data[i]<-1023||data[i]>1023)return VKCF_INVALID;
        ptr[i]=data[i];
    }
    s.device->resetCommandPool(*s.commands);
    s.cb.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
    auto bind=vk::PipelineBindPoint::eCompute;
    s.cb.bindPipeline(bind,*p->pipeline);
    s.cb.bindDescriptorSets(bind,*s.layout,0,1,&s.ds,0,nullptr);
    s.cb.pushConstants(*s.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(*q),q);
    s.cb.dispatch(count,1,1);
    s.finish();
    std::memcpy(out,s.output.ptr,count*sizeof(*out));
    return VKCF_OK;
}catch(...){return VKCF_GPU_ERROR;}
