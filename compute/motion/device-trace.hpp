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
    // Bounded host history. Marker bits mean "recorded", never "executed".
    // Keep command dimensions, not pixel data or driver pointers.
    struct Sample {
        uint32_t id=0,engine=0,points=0;
        uint32_t mapIndex=0,firstRow=0,rows=0,planes=0,blocks=0,pairs=0;
        uint64_t upload=0,download=0;
        double gapMs=0,waitMs=0,gpuMs=0;
        int64_t gapBegin=0,gapEnd=0;
        bool done=false,timed=false;
    };
    static constexpr unsigned retained=16;
    std::array<Sample,retained> history{};
    Sample slowest{},longestGap{};
    int64_t previousNs=0;
    Sample& current()noexcept{return history[(batch-1u)%retained];}
    template<class Fn> void visit(Fn fn)const{
        const unsigned count=std::min(retained,batch);
        for(unsigned k=0;k<count;++k)fn(history[(batch-count+k)%retained]);
    }
    void mapWork(unsigned number,unsigned first,unsigned rows,unsigned planes,
                 uint64_t upload,uint64_t download)noexcept{
        if(!requested||!batch)return;
        auto& h=current();
        h.mapIndex=number;h.firstRow=first;h.rows=rows;h.planes=planes;
        h.upload=upload;h.download=download;
    }
    void jointWork(unsigned blocks,unsigned pairs)noexcept{
        if(!requested||!batch)return;
        current().blocks=blocks;current().pairs=pairs;
    }
    void starting(int64_t now)noexcept{
        if(!requested||!batch)return;
        host="submit";
        if(previousNs&&now>previousNs){
            current().gapBegin=previousNs;current().gapEnd=now;
            current().gapMs=double(now-previousNs)/1e6;
        }
    }
    void ended(int64_t now,double waited)noexcept{
        if(!requested||!batch)return;
        previousNs=now;
        auto& h=current();
        h.done=true;h.waitMs=waited;
    }
    void finishSample(bool timed,double gpu)noexcept{
        if(!requested||!batch)return;
        auto& h=current();
        h.timed=timed;h.gpuMs=gpu;
        if(!slowest.id||h.waitMs>slowest.waitMs)slowest=h;
        if(!longestGap.id||h.gapMs>longestGap.gapMs)longestGap=h;
        host="idle";
    }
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
    void point(VkCommandBuffer cmd,Point p)noexcept{
        if(!requested||!batch)return;
        current().points|=1u<<p;
        // Opaque 48-bit cookie containing the batch, engine and milestone.
        const uintptr_t key=(uintptr_t(batch)<<16)|(stage<<8)|p;
        if(mark)mark(cmd,reinterpret_cast<const void*>(key));
    }
    void begin(VkCommandBuffer cmd,unsigned engine)noexcept{
        if(!requested)return;
        ++batch;stage=engine;host="record";
        current()=Sample{};
        current().id=batch;current().engine=engine;
        point(cmd,Begin);
    }
    void lost(VkDevice device,VkQueue queue,FILE* stream=stderr)noexcept{
        if(!requested||reported)return;
        reported=true;
        std::fprintf(stream,"VKCF device lost engine=%u batch=%u submitted=%u completed=%u host=%s checkpoints=%d fault=%d\n",
                     stage,batch,submitted,completed,host,int(read!=nullptr),int(fault!=nullptr));
        visit([stream](const Sample& h){
            std::fprintf(stream,"VKCF history batch=%u engine=%u recorded=%x done=%d timed=%d gap_ms=%.3f host_ms=%.3f gpu_ms=%.3f map=%u first=%u rows=%u planes=%u upload=%llu download=%llu blocks=%u pairs=%u\n",
                h.id,h.engine,h.points,int(h.done),int(h.timed),h.gapMs,h.waitMs,h.gpuMs,h.mapIndex,
                h.firstRow,h.rows,h.planes,(unsigned long long)h.upload,(unsigned long long)h.download,h.blocks,h.pairs);
        });
        std::fflush(stream);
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
