#pragma once
#include <vulkan/vulkan.hpp>
#include <stdexcept>
namespace vkcf::compute {
// Runtime-independent SPIR-V kernel. Descriptor layouts and push constants
// belong to the caller. No VVenC types cross this boundary.
inline vk::UniquePipeline kernel(vk::Device device,vk::PipelineLayout layout,
                                 const uint32_t* words,size_t bytes,
                                 vk::PipelineCreateFlags flags={}){
    if(!words||bytes<20||bytes%4||*words!=0x07230203u)
        throw std::invalid_argument("SPIR-V kernel");
    auto module=device.createShaderModuleUnique({{},bytes,words});
    vk::ComputePipelineCreateInfo ci(flags,{{},vk::ShaderStageFlagBits::eCompute,*module,"main"},layout);
    return device.createComputePipelineUnique({},ci).value;
}
}
