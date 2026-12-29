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
    t.mapWork(7,0,24,3,49766400,0);
    t.starting(1000);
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
    check(std::strstr(log,"map=7 first=0 rows=24 planes=3 upload=49766400 download=0"));
    check(std::strstr(log,"done=0 timed=0"));
    DeviceTrace seq;
    seq.requested=true;
    int64_t tick=0;
    for(unsigned k=1;k<=34;++k){
        seq.begin(nullptr,k%9);
        tick+=k==5?9000000:1000000;
        seq.starting(tick);
        if(k==31)seq.jointWork(100,900);
        const unsigned us=k==4?7000:125;
        tick+=us*1000;
        seq.ended(tick,us/1000.0);
        seq.finishSample(true,0.1);
    }
    check(seq.slowest.id==4&&seq.slowest.waitMs==7);
    check(seq.longestGap.id==5&&seq.longestGap.gapMs==9);
    unsigned id=18;
    seq.visit([&](const auto& h){
        check(h.id==++id&&h.done&&h.timed&&h.gapMs==1&&h.gpuMs==0.1);
        check(h.blocks==(h.id==31?100u:0u)&&h.pairs==(h.id==31?900u:0u));
    });
    check(id==34);
    seq.begin(nullptr,4);
    check(!seq.current().done&&!seq.current().timed&&!seq.current().pairs);
    check(seq.current().points==(1u<<DeviceTrace::Begin));
    return 0;
}
