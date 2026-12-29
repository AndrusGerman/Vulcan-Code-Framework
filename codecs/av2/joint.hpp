#pragma once
#include "../../compute/motion/search.hpp"
#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace vkcf::av2 {
struct Joint {
    static constexpr unsigned metadata=80+8*2048;
    static constexpr unsigned outputBytes=(metadata+8)*4;
    static constexpr unsigned exhaustive=180,scheduled=148;
    static unsigned run(compute::Search& g,vk::UniquePipeline& pipe,unsigned offset,
                        const uint32_t* columns,unsigned blocks,unsigned ny,unsigned nu){
        if(!columns||!blocks||blocks>4096||!ny||ny>32||!nu||nu>32||
           uint64_t(offset)+(ny+nu+8)*blocks>g.inputCapacity/4||outputBytes>g.outputCapacity)
            throw std::length_error("CDEF joint dimensions");
        if(!pipe){
            static const uint32_t code[]=
#include "av2_joint.inc"
            ;
            pipe=compute::kernel(*g.device,*g.layout,code,sizeof(code));
        }
        std::memcpy(static_cast<uint32_t*>(g.input.ptr)+offset,columns,(ny+nu)*blocks*4);
        g.device->resetCommandPool(*g.commands);
        auto cmd=g.cb;
        cmd.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        g.startTiming(compute::Search::Cdef);
        g.trace.point(cmd,compute::DeviceTrace::Joint);
        g.trace.jointWork(blocks,ny*nu);
        auto cp=vk::PipelineBindPoint::eCompute;
        cmd.bindPipeline(cp,*pipe);
        cmd.bindDescriptorSets(cp,*g.layout,0,1,&g.ds,0,nullptr);
        auto cs=vk::PipelineStageFlagBits::eComputeShader;
        const auto access=vk::AccessFlagBits::eShaderRead|vk::AccessFlagBits::eShaderWrite;
        vk::MemoryBarrier ready(access,access);
        for(unsigned step=0;step<40;step++)for(unsigned select=0;select<2;select++){
            // Slot zero is final immediately. Larger histories consume
            // the prefix copied by this step's greedy winner.
            const unsigned first=step?std::max(1u,step/5):0;
            const unsigned active=std::min(7u,step)+1-first;
            if(step&&select==0&&ny*nu>128){
                uint32_t prep[]={offset,blocks,ny,nu,step,2};
                cmd.pipelineBarrier(cs,cs,{},1,&ready,0,nullptr,0,nullptr);
                cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(prep),prep);
                cmd.dispatch((blocks+127)/128,active,1);
            }
            uint32_t args[]={offset,blocks,ny,nu,step,select};
            if(step||select)cmd.pipelineBarrier(cs,cs,{},1,&ready,0,nullptr,0,nullptr);
            cmd.pushConstants(*g.layout,vk::ShaderStageFlagBits::eCompute,0,sizeof(args),args);
            cmd.dispatch(select?1:ny*nu,active,1);
        }
        g.finish();
        auto state=static_cast<const uint32_t*>(g.output.ptr)+metadata;
        unsigned rounds=0;
        for(unsigned slot=0;slot<8;++slot){
            const unsigned last=state[slot]>>8,unchanged=state[slot]&255u;
            const unsigned n=slot+1;
            if(last<slot||last>=5*n||unchanged>n||unchanged>last-slot||
               (!slot&&last)||(slot&&last+1<5*n&&unchanged!=n))
                throw std::runtime_error("CDEF joint history");
            rounds+=last+1-slot;
        }
        return rounds;
    }
};
} // namespace vkcf::av2
