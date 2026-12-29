#include "../compute/motion/device-trace.hpp"
#include <stdexcept>
#include <cstdio>
using vkcf::compute::DeviceTrace;
namespace {
void check(bool ok){if(!ok)throw std::runtime_error("AV2 device trace test");}
const void* cookie=nullptr;
int faults=0,reads=0;
bool valid=true;
void VKAPI_CALL mark(VkCommandBuffer,const void* p){cookie=p;}
void VKAPI_CALL read(VkQueue,uint32_t* n,VkCheckpointDataNV* data){
    ++reads;
    if(!*n||!data||data[0].sType!=VK_STRUCTURE_TYPE_CHECKPOINT_DATA_NV){valid=false;return;}
    *n=1;data[0].stage=VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    data[0].pCheckpointMarker=const_cast<void*>(cookie);
}
VkResult VKAPI_CALL fault(VkDevice,VkDeviceFaultCountsEXT* n,VkDeviceFaultInfoEXT* d){
    ++faults;
    if(!d){n->addressInfoCount=29;n->vendorInfoCount=17;return VK_SUCCESS;}
    if(n->addressInfoCount!=8||n->vendorInfoCount!=8||d->pVendorBinaryData||n->vendorBinarySize||
       !d->pAddressInfos||!d->pVendorInfos){valid=false;return VK_ERROR_UNKNOWN;}
    n->addressInfoCount=n->vendorInfoCount=1;
    d->pAddressInfos[0].reportedAddress=987654321;
    d->pVendorInfos[0].vendorFaultCode=782;
    std::snprintf(d->description,sizeof(d->description),"mock fault");
    return VK_INCOMPLETE;
}
}
int main(){
    FILE* f=nullptr;
    check(tmpfile_s(&f)==0&&f);
    DeviceTrace t;
    t.mark=mark;t.read=read;t.fault=fault;
    t.begin(nullptr,4);t.lost(nullptr,nullptr,f);
    check(!cookie&&!faults&&!reads);
    t.requested=true;
    t.begin(nullptr,4);t.point(nullptr,DeviceTrace::Chroma);
    t.host="wait";t.submitted=1;
    t.lost(nullptr,nullptr,f);t.lost(nullptr,nullptr,f);
    check(valid&&t.reported&&reads==1&&faults==2);
    DeviceTrace unsupported;
    unsupported.requested=true;
    unsupported.begin(nullptr,3);unsupported.lost(nullptr,nullptr,f);
    std::rewind(f);
    char log[2048]{};
    check(std::fread(log,1,sizeof(log)-1,f)>0);
    std::fclose(f);
    check(std::strstr(log,"batch=1 engine=4 point=chroma"));
    check(std::strstr(log,"host=wait checkpoints=1 fault=1"));
    check(std::strstr(log,"partial=1 description=mock fault"));
    check(std::strstr(log,"vendor code=782"));
    check(std::strstr(log,"checkpoints=0 fault=0"));
    check(!std::strstr(log,"987654321"));
    return 0;
}
