#pragma once
#include <vulkan/vulkan.hpp>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace vkcf::memory {
struct Plan { unsigned slots; uint64_t bytes; };
struct Budget {
    uint64_t heapBytes=0,budgetBytes=0,usageBytes=0;
    unsigned budgetHeap=0;
    static uint64_t remaining(uint64_t total,uint64_t used,uint64_t heap){
        return total?total-std::min(total,used):heap/2;
    }
    void probe(vk::PhysicalDevice phys,uint32_t apiVersion){
        *this={};
        auto props=phys.getMemoryProperties();
        unsigned heap=0;
        for(unsigned i=0;i<props.memoryHeapCount;i++)
            if((props.memoryHeaps[i].flags&vk::MemoryHeapFlagBits::eDeviceLocal)&&props.memoryHeaps[i].size>heapBytes){
                heapBytes=props.memoryHeaps[i].size;heap=i;
            }
        if(apiVersion>=VK_API_VERSION_1_1&&phys.getProperties().apiVersion>=VK_API_VERSION_1_1){
            for(auto& x:phys.enumerateDeviceExtensionProperties())if(!std::strcmp(x.extensionName.data(),VK_EXT_MEMORY_BUDGET_EXTENSION_NAME)){
                vk::PhysicalDeviceMemoryBudgetPropertiesEXT b;
                vk::PhysicalDeviceMemoryProperties2 p2;
                p2.pNext=&b;phys.getMemoryProperties2(&p2);
                budgetHeap=heap;budgetBytes=b.heapBudget[heap];usageBytes=b.heapUsage[heap];break;
            }
        }
    }
    uint64_t available(vk::PhysicalDevice phys)const{
        if(!budgetBytes)return heapBytes/2;
        vk::PhysicalDeviceMemoryBudgetPropertiesEXT b;
        vk::PhysicalDeviceMemoryProperties2 p;
        p.pNext=&b;phys.getMemoryProperties2(&p);
        return remaining(b.heapBudget[budgetHeap],b.heapUsage[budgetHeap],heapBytes);
    }
    // Stride, prefix, reserve and storage limit belong to the consumer.
    static Plan plan(uint64_t free,uint64_t limit,uint64_t stride,uint64_t prefix,
                     uint64_t reserve,unsigned requested=0){
        unsigned slots=requested?requested:(free>=(2ull<<30)?8u:free>=(1ull<<30)?6u:4u);
        const auto cap=std::min(limit,free/2-std::min(free/2,reserve));
        if(!stride || cap<prefix || slots>32) return {};
        for(;slots>=4;slots-=2)
            if(stride<=(cap-prefix)/(slots+1))return {slots,prefix+stride*(slots+1)};
        return {};
    }
    static unsigned adapt(uint64_t free,unsigned current,unsigned live,uint64_t misses,unsigned ceiling){
        if(free<(512ull<<20)&&current>4)return current>16?16:current>8?8:4;
        if(live==current&&misses>=2&&current<ceiling)
            return std::min(ceiling,current>=16?32u:current>=8?16u:8u);
        return current;
    }
};
struct Buffer {
    vk::UniqueDeviceMemory mem;
    vk::UniqueBuffer buf;
    void *ptr=nullptr;
    bool local=false,cached=false;
    vk::Device device{};
    Buffer()=default;
    Buffer(const Buffer&)=delete;
    Buffer& operator=(const Buffer&)=delete;
    Buffer(Buffer&& other) noexcept { *this=std::move(other); }
    Buffer& operator=(Buffer&& other) noexcept {
        if(this!=&other){
            release();
            device=other.device;
            mem=std::move(other.mem);buf=std::move(other.buf);
            ptr=std::exchange(other.ptr,nullptr);
            local=other.local;cached=other.cached;
        }
        return *this;
    }
    void release() noexcept {
        // A borrowed subrange has a ptr but never owns the mapped memory.
        if(mem && ptr)device.unmapMemory(*mem);
        ptr=nullptr;buf.reset();mem.reset();
    }
    ~Buffer(){release();}
    void create(vk::Device dev, vk::PhysicalDevice phys, size_t n, bool readback=false,bool migrate=false){
        if(mem||buf||ptr||!n)throw std::invalid_argument("Vulkan buffer state");
        device=dev;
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

} // namespace vkcf::memory
