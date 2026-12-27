#pragma once
#include <vulkan/vulkan.hpp>
#include <atomic>
#include <cstring>
#include <cstdio>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>
namespace diag28 {
inline bool compact29=false;
inline std::string mode="off";
inline std::atomic<unsigned> manifestIssues{0},errors{0},warnings{0},owners{0},children{0},callbacks{0};
inline std::atomic<uint64_t> poolResets{0},submits{0},copies{0},bands{0},faults{0};
inline std::atomic<bool> tracing{false};
bool nvtxAvailable();
void push(const char*);
void pop();
struct Scope {
    bool active;
    explicit Scope(const char* label):active(tracing.load(std::memory_order_relaxed)&&mode=="trace"){
        if(active)push(label);
    }
    ~Scope(){if(active)pop();}
    Scope(const Scope&)=delete;
};
inline bool validate(){return mode=="core"||mode=="sync"||mode=="gpu";}
inline VKAPI_ATTR VkBool32 VKAPI_CALL notify(VkDebugUtilsMessageSeverityFlagBitsEXT sev,
    VkDebugUtilsMessageTypeFlagsEXT,const VkDebugUtilsMessengerCallbackDataEXT* p,void*){
    ++callbacks;
    // A missing third-party implicit overlay manifest is a loader diagnostic.
    // Preserve it separately. All validation errors still fail the run.
    if(p->pMessageIdName && std::strcmp(p->pMessageIdName,"Loader Message")==0 &&
       p->pMessage && std::strstr(p->pMessage,"loader_get_json: Failed to open JSON file") &&
       std::strstr(p->pMessage,"EOSOverlayVkLayer-Win64.json")){
        ++manifestIssues;
        std::fprintf(stderr,"[vk28:loader] %s\n",p->pMessage);
        return VK_FALSE;
    }
    if(sev>=VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT){
        if(sev>=VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)++errors;else ++warnings;
        if(errors+warnings<50)std::fprintf(stderr,"[vk28:%s] %s %s\n",sev>=VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT?"error":"warning",p->pMessageIdName?p->pMessageIdName:"?",p->pMessage);
    }else if(p->pMessage && std::strstr(p->pMessage,"Validation Layer Active"))
        std::fprintf(stderr,"[vk28:active] %s\n",p->pMessage);
    return VK_FALSE;
}
struct Debug {
    VkInstance host{};
    VkDebugUtilsMessengerEXT messenger{};
    PFN_vkDestroyDebugUtilsMessengerEXT release{};
    PFN_vkCmdBeginDebugUtilsLabelEXT begin{};
    PFN_vkCmdEndDebugUtilsLabelEXT end{};
    ~Debug(){if(messenger&&release)release(host,messenger,nullptr);}
    vk::UniqueInstance create(vk::ApplicationInfo& app){
        vk::InstanceCreateInfo info({},&app);
        if(!tracing)return vk::createInstanceUnique(info);
        const char* layer="VK_LAYER_KHRONOS_validation";
        const char* ext[]={VK_EXT_DEBUG_UTILS_EXTENSION_NAME,VK_EXT_LAYER_SETTINGS_EXTENSION_NAME};
        VkDebugUtilsMessengerCreateInfoEXT msg{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
        msg.messageSeverity=VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT|VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT|VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT;
        msg.messageType=VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT|VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT|VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        msg.pfnUserCallback=notify;
        const VkBool32 yes=VK_TRUE,no=VK_FALSE;
        std::vector<VkLayerSettingEXT> opts;
        auto enable=[&](const char* key){opts.push_back({layer,key,VK_LAYER_SETTING_TYPE_BOOL32_EXT,1,&yes});};
        auto disable=[&](const char* key){opts.push_back({layer,key,VK_LAYER_SETTING_TYPE_BOOL32_EXT,1,&no});};
        if(mode=="sync"){enable("validate_sync");enable("syncval_full_validation");enable("syncval_record_time_validation");}
        if(mode=="gpu"){
            disable("validate_core");disable("gpuav_mesh_shading");disable("gpuav_validate_trace_ray");
            enable("gpuav_enable");enable("gpuav_shader_instrumentation");enable("gpuav_descriptor_checks");
            enable("gpuav_buffer_address_oob");enable("gpuav_force_on_robustness");
        }
        VkLayerSettingsCreateInfoEXT settings{VK_STRUCTURE_TYPE_LAYER_SETTINGS_CREATE_INFO_EXT,&msg,uint32_t(opts.size()),opts.data()};
        info.enabledExtensionCount=1;info.ppEnabledExtensionNames=ext;
        if(validate()){
            info.enabledLayerCount=1;info.ppEnabledLayerNames=&layer;info.enabledExtensionCount=2;
            info.pNext=opts.empty()?static_cast<const void*>(&msg):static_cast<const void*>(&settings);
        }
        auto instance=vk::createInstanceUnique(info);
        host=VkInstance(*instance);
        begin=reinterpret_cast<PFN_vkCmdBeginDebugUtilsLabelEXT>(vkGetInstanceProcAddr(host,"vkCmdBeginDebugUtilsLabelEXT"));
        end=reinterpret_cast<PFN_vkCmdEndDebugUtilsLabelEXT>(vkGetInstanceProcAddr(host,"vkCmdEndDebugUtilsLabelEXT"));
        if(validate()){
            release=reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(host,"vkDestroyDebugUtilsMessengerEXT"));
            auto attach=reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(host,"vkCreateDebugUtilsMessengerEXT"));
            if(!release||!attach||attach(host,&msg,nullptr,&messenger)!=VK_SUCCESS)throw std::runtime_error("VK_EXT_debug_utils");
        }
        std::fprintf(stderr,"[vk28] mode=%s settings=%zu labels=%d\n",mode.c_str(),opts.size(),int(begin&&end));
        return instance;
    }
    void start(vk::CommandBuffer cmd,const char* name)const{
        VkDebugUtilsLabelEXT label{VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT,nullptr,name,{0.1f,0.75f,0.65f,1.f}};
        if(begin&&end)begin(VkCommandBuffer(cmd),&label);
    }
    void finish(vk::CommandBuffer cmd)const{if(begin&&end)end(VkCommandBuffer(cmd));}
};
inline void closeStatus(VkResult rc){
    if(rc!=VK_SUCCESS){++faults;std::fprintf(stderr,"[vk28] queue close %d\n",int(rc));}
}
}
