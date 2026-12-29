#pragma once
#include <vulkan/vulkan.hpp>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace vkcf::compute {
// Optional per-device crash diagnostics. No vendor binary dump, pointer
// dereference or pixel data. Query driver reports only after DEVICE_LOST.
struct DeviceTrace {
    enum Point : unsigned { Begin=1,Direction,Luma,Chroma,Copy,Joint,End,Fused,Upload };
    PFN_vkCmdSetCheckpointNV mark=nullptr;
    PFN_vkGetQueueCheckpointDataNV read=nullptr;
    PFN_vkGetDeviceFaultInfoEXT fault=nullptr;
    bool requested=false,reported=false;
    uint32_t batch=0,submitted=0,completed=0;
    unsigned stage=0;
    const char* host="idle";
    static const char* label(unsigned id) noexcept{
        switch(id){
        case Begin:return "begin"; case Direction:return "direction";
        case Luma:return "luma"; case Chroma:return "chroma";
        case Copy:return "copy"; case Joint:return "joint"; case End:return "end";
        case Fused:return "cdef_fused"; case Upload:return "cdef_upload";
        default:return "unknown";
        }
    }
    vk::UniqueDevice create(vk::PhysicalDevice phys,const vk::DeviceQueueCreateInfo& qi,bool enabled){
        requested=enabled;
        vk::DeviceCreateInfo info({},1,&qi);
        if(!enabled)return phys.createDeviceUnique(info);
        const char* names[2]{};
        bool nv=false,ext=false;
        for(const auto& p:phys.enumerateDeviceExtensionProperties()){
            nv|=!std::strcmp(p.extensionName.data(),VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME);
            ext|=!std::strcmp(p.extensionName.data(),VK_EXT_DEVICE_FAULT_EXTENSION_NAME);
        }
        if(nv)names[info.enabledExtensionCount++]=VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME;
        VkPhysicalDeviceFaultFeaturesEXT features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FAULT_FEATURES_EXT};
        if(ext){
            VkPhysicalDeviceFeatures2 caps{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
            caps.pNext=&features;
            vkGetPhysicalDeviceFeatures2(phys,&caps);
            if(features.deviceFault){
                features.deviceFaultVendorBinary=VK_FALSE;
                info.pNext=&features;
                names[info.enabledExtensionCount++]=VK_EXT_DEVICE_FAULT_EXTENSION_NAME;
            }
        }
        info.ppEnabledExtensionNames=names;
        auto d=phys.createDeviceUnique(info);
        if(nv){
            mark=reinterpret_cast<PFN_vkCmdSetCheckpointNV>(vkGetDeviceProcAddr(*d,"vkCmdSetCheckpointNV"));
            read=reinterpret_cast<PFN_vkGetQueueCheckpointDataNV>(vkGetDeviceProcAddr(*d,"vkGetQueueCheckpointDataNV"));
            if(!read||!mark){mark=nullptr;read=nullptr;}
        }
        if(features.deviceFault)
            fault=reinterpret_cast<PFN_vkGetDeviceFaultInfoEXT>(vkGetDeviceProcAddr(*d,"vkGetDeviceFaultInfoEXT"));
        return d;
    }
    void point(VkCommandBuffer cmd,Point p)const noexcept{
        // Opaque 48-bit cookie containing the batch, engine and milestone.
        const uintptr_t key=(uintptr_t(batch)<<16)|(stage<<8)|p;
        if(mark)mark(cmd,reinterpret_cast<const void*>(key));
    }
    void begin(VkCommandBuffer cmd,unsigned engine)noexcept{
        if(!requested)return;
        ++batch;stage=engine;host="record";
        point(cmd,Begin);
    }
    void lost(VkDevice device,VkQueue queue,FILE* stream=stderr)noexcept{
        if(!requested||reported)return;
        reported=true;
        std::fprintf(stream,"VKCF device lost engine=%u batch=%u submitted=%u completed=%u host=%s checkpoints=%d fault=%d\n",
                     stage,batch,submitted,completed,host,int(read!=nullptr),int(fault!=nullptr));
        if(read){
            std::array<VkCheckpointDataNV,16> points{};
            for(auto& p:points)p.sType=VK_STRUCTURE_TYPE_CHECKPOINT_DATA_NV;
            uint32_t count=uint32_t(points.size());
            read(queue,&count,points.data());
            for(size_t i=0;i<std::min<size_t>(count,points.size());++i){
                auto key=reinterpret_cast<uintptr_t>(points[i].pCheckpointMarker);
                std::fprintf(stream,"VKCF checkpoint pipe=%u batch=%u engine=%u point=%s\n",
                    unsigned(points[i].stage),unsigned(key>>16),unsigned(key>>8)&255u,label(unsigned(key)&255u));
            }
        }
        if(fault){
            VkDeviceFaultCountsEXT counts{VK_STRUCTURE_TYPE_DEVICE_FAULT_COUNTS_EXT};
            VkDeviceFaultInfoEXT info{VK_STRUCTURE_TYPE_DEVICE_FAULT_INFO_EXT};
            if(fault(device,&counts,nullptr)==VK_SUCCESS){
                std::array<VkDeviceFaultAddressInfoEXT,8> addresses{};
                std::array<VkDeviceFaultVendorInfoEXT,8> vendors{};
                counts.addressInfoCount=std::min(counts.addressInfoCount,uint32_t(addresses.size()));
                counts.vendorInfoCount=std::min(counts.vendorInfoCount,uint32_t(vendors.size()));
                counts.vendorBinarySize=0;
                info.pAddressInfos=addresses.data();info.pVendorInfos=vendors.data();
                auto result=fault(device,&counts,&info);
                if(result==VK_SUCCESS||result==VK_INCOMPLETE){
                    std::fprintf(stream,"VKCF fault partial=%d description=%.*s\n",int(result==VK_INCOMPLETE),
                                 int(sizeof(info.description)),info.description);
                    for(size_t i=0;i<std::min<size_t>(counts.addressInfoCount,addresses.size());++i)
                        std::fprintf(stream,"VKCF address kind=%u\n",unsigned(addresses[i].addressType));
                    for(size_t i=0;i<std::min<size_t>(counts.vendorInfoCount,vendors.size());++i)
                        std::fprintf(stream,"VKCF vendor code=%llu\n",(unsigned long long)vendors[i].vendorFaultCode);
                }else std::fprintf(stream,"VKCF fault read result=%d\n",int(result));
            }else std::fputs("VKCF fault query failed\n",stream);
        }
        std::fflush(stream);
    }
};
} // namespace vkcf::compute
