#include "mctf23.hpp"
#include "gpu.hpp"
#include "multi.hpp"
#include "CommonLib/MCTF.h"
#include "CommonLib/Picture.h"
#include <array>
#include <algorithm>
#include <memory>

namespace mctf23 {
Stats stats;
bool active=false,audit=false,overlap=false,deep=false;
namespace {
using namespace std::chrono;
using Clock=steady_clock;
double elapsed(Clock::time_point t){return duration<double,std::milli>(Clock::now()-t).count();}
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}

const uint32_t codeMIP[]=
#include "mctf23_MIP.inc"
;
const uint32_t codeSEARCH[]=
#include "mctf23_SEARCH.inc"
;
const uint32_t codeFRACTION[]=
#include "mctf23_FRACTION.inc"
;
const uint32_t codeWAVE[]=
#include "mctf23_WAVE.inc"
;
const uint32_t codeMETRIC[]=
#include "mctf23_METRIC.inc"
;
const uint32_t codeBLEND[]=
#include "mctf23_BLEND.inc"
;
enum Kernel {Mip,Search,Fraction,Wave,Metric,Blend,Kernels};
constexpr int Slots=2*VVENC_MCTF_RANGE+1;
static_assert(Slots==13);
// 14 future POCs plus both six-picture halos, with spare slots.
// Every lane binds the same immutable originals and mip levels.
constexpr int Cache=29;
struct Meta {
    int f4[64],f8[128],refs[16],fresh[16];
    double strength[12],scale[2],sigma[2];
};
struct Job {
    int pitch,capacity,original,width,height,start,source,bs;
    int nx,ny,prevWidth,prevHeight,prev,base,diag,first;
    int total,correctPlane,planeSize,pattern;
    int allocatedX,allocatedY;
};
struct Candidate {int x,y,error,rms;};
struct Engine {
    vk::UniqueInstance instance;
    vk::PhysicalDevice phys;
    std::shared_ptr<motionvk::Engine> parent;
    vk::UniqueDevice owner;
    vk::Device handle;
    vk::Device* device=&handle;
    std::mutex ownSubmit;
    std::mutex* queueLock=&ownSubmit;
    vk::Queue queue;
    motionvk::Buffer bank[4];
    vk::UniqueDescriptorSetLayout layout;
    vk::UniquePipelineLayout pipelineLayout;
    vk::UniqueDescriptorPool descriptors;
    vk::DescriptorSet set;
    vk::UniquePipeline pipeline[Kernels];
    vk::UniqueCommandPool pool;
    vk::CommandBuffer cb;
    vk::UniqueFence fence;
    vk::UniqueQueryPool timer;
    uint32_t queries=0,valid=0;
    int phases[32]{};
    double period=0;
    Engine* root;
    int slots=deep?Cache:Slots;
    int W,H,B,N,pitch,capacity,offset[4]{},poc[Cache]{};
    const void* address[Cache]{};
    Meta* meta=nullptr;
    Job job{};
    int bound=-1;
    enum State {Idle,SearchPending,BlendPending};
    State state=Idle;
    int target=0,numRefs=0;
    bool extraLevel=false,hasBlend=false;
    size_t mvOffset=0;
    Clock::time_point submitted{};
    bool same(int p,const vvenc::PelStorage& org,const std::vector<vvenc::Picture*>& refs,int b,bool extra,int pattern)const{
        if(state!=SearchPending||p!=target||int(refs.size())!=numRefs||B!=b||
           extra!=extraLevel||pattern!=job.pattern||root->poc[slot(p)]!=p||root->address[slot(p)]!=org.Y().buf)return false;
        for(int i=0;i<numRefs;i++){
            int s=meta->refs[i];
            if(refs[i]->poc!=root->poc[s]||root->address[s]!=refs[i]->getOrigBuffer().Y().buf)return false;
        }
        return true;
    }
    Engine(int w,int h,int b,Engine* peer):root(peer?peer:this),W(w),H(h),B(b),N(((w+b-1)/b)*((h+b-1)/b)){
        auto begin=Clock::now();
        check(w>=128&&h>=64&&w%8==0&&h%8==0&&w<=4096&&h<=2304&&(b==16||b==8),"MCTF23: dimensiones o bloque incompatibles");
        vk::ApplicationInfo app("VulkanVVC MCTF",1,nullptr,0,VK_API_VERSION_1_1);
        if(peer)parent=peer->parent;
        else if(multi13::active&&multi13::shared15&&multi13::bank20){
            parent=multi13::acquire();
            check(parent&&parent->handle,"MCTF24: missing RD device");
        }else instance=vk::createInstanceUnique({{},&app});
        auto devices=peer?std::vector<vk::PhysicalDevice>{peer->phys}:parent?std::vector<vk::PhysicalDevice>{parent->phys}:instance->enumeratePhysicalDevices();
        for(auto p:devices){
            vk::PhysicalDeviceSubgroupProperties sub;
            vk::PhysicalDeviceProperties2 props;
            props.pNext=&sub;
            p.getProperties2(&props);
            auto f=p.getFeatures();
            if(f.shaderFloat64&&f.shaderInt64&&sub.subgroupSize==32&&
               (sub.supportedStages&vk::ShaderStageFlagBits::eCompute)&&
               (sub.supportedOperations&vk::SubgroupFeatureFlagBits::eArithmetic)){
                phys=p;
                if(props.properties.vendorID==0x10de)break;
            }
        }
        check(bool(phys),"MCTF23 necesita subgrupos de 32, FP64 e Int64");
        stats.name=phys.getProperties().deviceName.data();
        auto families=phys.getQueueFamilyProperties();
        unsigned family=0;
        while(family<families.size()&&!(families[family].queueFlags&vk::QueueFlagBits::eCompute))++family;
        check(family<families.size(),"Cola de computo");
        float priority=1;
        vk::DeviceQueueCreateInfo qi({},family,1,&priority);
        vk::PhysicalDeviceFeatures f;
        f.shaderInt64=f.shaderFloat64=true;
        vk::DeviceCreateInfo di({},1,&qi);di.pEnabledFeatures=&f;
        if(peer){
            if(parent)family=parent->family;
            handle=peer->handle;queue=peer->queue;queueLock=peer->queueLock;
        }else if(parent){
            family=parent->family;handle=parent->handle;
            queue=parent->queue;queueLock=parent->queueLock;
            stats.sharedQueue=true;
        }else{
            owner=phys.createDeviceUnique(di);handle=*owner;
            queue=device->getQueue(family,0);
        }
        pitch=w*h*3/2;
        for(int i=1;i<=3;i++){offset[i]=pitch;pitch+=(w>>i)*(h>>i);}
        pitch=(pitch+1)&~1;
        capacity=N*2;
        size_t size[]={size_t(slots)*pitch*2,size_t(slots)*capacity*sizeof(Candidate),sizeof(Meta),
                       overlap?size_t(w)*h*3+size_t(Slots)*N*sizeof(Candidate):std::max(size_t(w)*h*3,size_t(Slots)*N*sizeof(Candidate))};
        vk::DescriptorSetLayoutBinding binding[4];
        auto stage=vk::ShaderStageFlagBits::eCompute;
        auto type=vk::DescriptorType::eStorageBuffer;
        for(unsigned i=0;i<4;i++){
            check(size[i]<=phys.getProperties().limits.maxStorageBufferRange,"MCTF23 supera maxStorageBufferRange");
            if(i||!peer){
                bank[i].create(*device,phys,size[i],i==3,i==1||i==3);
                stats.bytes+=size[i];
            }
            binding[i]=vk::DescriptorSetLayoutBinding(i,type,1,stage);
        }
        stats.lanes++;
        stats.local=root->bank[0].local&&bank[1].local;
        meta=static_cast<Meta*>(bank[2].ptr);
        layout=device->createDescriptorSetLayoutUnique({{},4,binding});
        vk::PushConstantRange push(stage,0,sizeof(Job));
        pipelineLayout=device->createPipelineLayoutUnique({{},1,&*layout,1,&push});
        vk::DescriptorPoolSize count(type,4);
        descriptors=device->createDescriptorPoolUnique({{},1,1,&count});
        set=device->allocateDescriptorSets({*descriptors,1,&*layout}).front();
        for(unsigned i=0;i<4;i++){
            vk::DescriptorBufferInfo info(*(i?bank[i]:root->bank[0]).buf,0,size[i]);
            vk::WriteDescriptorSet write(set,i,0,1,type,nullptr,&info);
            device->updateDescriptorSets(1,&write,0,nullptr);
        }
        auto compile=[&](int k,const auto& words){
            auto shader=device->createShaderModuleUnique({{},sizeof(words),words});
            vk::ComputePipelineCreateInfo info({},{ {},stage,*shader,"main"},*pipelineLayout);
            pipeline[k]=device->createComputePipelineUnique({},info).value;
        };
        if(!peer){
        compile(Mip,codeMIP);compile(Search,codeSEARCH);compile(Fraction,codeFRACTION);
        compile(Wave,codeWAVE);compile(Metric,codeMETRIC);compile(Blend,codeBLEND);
        }
        pool=device->createCommandPoolUnique({vk::CommandPoolCreateFlagBits::eResetCommandBuffer,family});
        cb=device->allocateCommandBuffers({*pool,vk::CommandBufferLevel::ePrimary,1}).front();
        fence=device->createFenceUnique({});
        valid=families[family].timestampValidBits;
        period=phys.getProperties().limits.timestampPeriod/1e6;
        if(valid)timer=device->createQueryPoolUnique({{},vk::QueryType::eTimestamp,32});
        stats.init+=elapsed(begin);
    }
    ~Engine(){if(state!=Idle){VkFence f=VkFence(*fence);vkWaitForFences(VkDevice(*device),1,&f,VK_TRUE,UINT64_MAX);}for(auto& b:bank)if(b.ptr)device->unmapMemory(*b.mem);}
    int slot(int p)const{return (p%slots+slots)%slots;}
    int upload(int p,const vvenc::PelStorage& frame,int& fresh){
        int s=slot(p);
        check(frame.bufs.size()==3,"MCTF23 requiere YUV420");
        if(root->address[s]==frame.bufs[0].buf&&root->poc[s]==p){stats.hits++;return s;}
        root->address[s]=frame.bufs[0].buf;root->poc[s]=p;
        auto out=static_cast<int16_t*>(root->bank[0].ptr)+s*pitch;
        for(int c=0;c<3;c++){
            auto& plane=frame.bufs[c];int w=W>>int(c!=0),h=H>>int(c!=0);
            check(int(plane.width)==w&&int(plane.height)==h,"MCTF23: plano incorrecto");
            for(int y=0;y<h;y++,out+=w)std::memcpy(out,plane.buf+y*plane.stride,w*2);
        }
        meta->fresh[fresh++]=s;stats.uploads++;
        return s;
    }
    void begin(int p){
        check(state==Idle,"MCTF24: pending command buffer");
        hasBlend=false;mvOffset=0;target=p;bound=-1;job={};job.original=slot(p);job.pitch=pitch;job.capacity=capacity;
        job.planeSize=W*H;
        cb.reset();cb.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        if(parent)parent->labels->start(cb,"MCTF");
        queries=0;
        if(timer)cb.resetQueryPool(*timer,0,32);
        cb.bindDescriptorSets(vk::PipelineBindPoint::eCompute,*pipelineLayout,0,1,&set,0,nullptr);
    }
    void dispatch(int k,int x,int y,int z){
        const auto stage=vk::PipelineStageFlagBits::eComputeShader;
        vk::MemoryBarrier barrier(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eShaderRead|vk::AccessFlagBits::eShaderWrite);
        cb.pipelineBarrier(stage,stage,{},1,&barrier,0,nullptr,0,nullptr);
        if(timer&&bound!=k){
            phases[queries]=k;
            cb.writeTimestamp(vk::PipelineStageFlagBits::eComputeShader,*timer,queries++);
        }
        if(bound!=k){cb.bindPipeline(vk::PipelineBindPoint::eCompute,*root->pipeline[k]);bound=k;}
        cb.pushConstants(*pipelineLayout,vk::ShaderStageFlagBits::eCompute,0,sizeof(job),&job);
        cb.dispatch(x,y,z);stats.dispatches++;
    }
    void endKernel(){
        if(timer)cb.writeTimestamp(vk::PipelineStageFlagBits::eComputeShader,*timer,queries++);
    }
    void launch(State next){
        diag28::Scope scope28("MCTF submit");
        if(parent)parent->labels->finish(cb);
        cb.end();device->resetFences(*fence);
        vk::SubmitInfo info;info.setCommandBuffers(cb);
        // Submit under the same lock as RD. No CPU work or waits under this lock.
        {std::lock_guard<std::mutex> guard(*queueLock);queue.submit(info,*fence);}
        stats.submits++;
        state=next;submitted=Clock::now();
    }
    bool ready() const{return device->getFenceStatus(*fence)==vk::Result::eSuccess;}
    void join(const Poll& poll){
        diag28::Scope scope28("MCTF join + CPU poll");
        check(state!=Idle,"MCTF24: no work to join");
        bool complete=overlap&&ready();
        for(;;){
            if(poll&&!complete){
                auto start=Clock::now();
                poll();
                stats.polls++;stats.pollMs+=elapsed(start);
            }
            auto start=Clock::now();
            // Keep VVenC's main thread available to start newly ready pictures.
            auto result=device->waitForFences(*fence,true,overlap&&poll?1500000ull:UINT64_MAX);
            double dt=elapsed(start);
            stats.wait+=dt;
            (state==BlendPending?stats.blendWait:stats.searchWait)+=dt;
            if(result==vk::Result::eSuccess)break;
            check(result==vk::Result::eTimeout,"MCTF24: fence");
            complete=false;
        }
        state=Idle;
        uint64_t ticks[32]{};
        if(timer&&vkGetQueryPoolResults(VkDevice(*device),VkQueryPool(*timer),0,queries,sizeof(ticks),
           ticks,sizeof(uint64_t),VK_QUERY_RESULT_64_BIT|VK_QUERY_RESULT_WAIT_BIT)==VK_SUCCESS){
            uint64_t mask=~uint64_t(0)>>(64-valid);
            for(uint32_t i=1;i<queries;i++)stats.times[phases[i-1]]+=double((ticks[i]-ticks[i-1])&mask)*period;
            stats.timed++;
        }
    }
};
constexpr int Depth=3;
std::unique_ptr<Engine> lanes[Depth];
Engine* engine=nullptr;
int capacity25(){return deep?Depth:1;}
void retire(Engine& e){
    check(e.state==Engine::SearchPending,"MCTF25: unfinished output");
    e.join({});stats.discarded++;
}
Engine* findTarget(int p){
    for(auto& e:lanes)if(e&&e->state==Engine::SearchPending&&e->target==p)return e.get();
    return nullptr;
}
void selectFree(int p,int w,int h,int b){
    // Prefer an already allocated lane, including adaptive extensions of
    // the current picture which need its earlier motion fields.
    if(engine&&engine->state==Engine::Idle&&engine->target==p)return;
    for(int i=0;i<capacity25();i++){
        auto& e=lanes[i];
        if(!e)e=std::make_unique<Engine>(w,h,b,lanes[0].get());
        if(e->state==Engine::Idle){engine=e.get();return;}
    }
    // A changed GOP can introduce an unplanned earlier job. Evict the
    // farthest speculative target, never an unpublished filtered image.
    Engine* victim=nullptr;
    for(auto& e:lanes)if(e&&e->state==Engine::SearchPending&&(!victim||e->target>victim->target))victim=e.get();
    check(victim!=nullptr,"MCTF25: no free lane");
    retire(*victim);engine=victim;
}
}
Session::Session(bool enable,bool verify,bool async,bool queued){
    stats={};active=enable;audit=enable&&verify;overlap=enable&&async;deep=overlap&&queued;
}
Session::~Session(){
    for(int i=Depth;i-->0;)lanes[i].reset();
    active=audit=overlap=deep=false;engine=nullptr;
}
bool busy(){
    for(int i=0;i<capacity25();i++)if(!lanes[i]||lanes[i]->state==Engine::Idle)return false;
    return true;
}
void drain(){
    for(auto& e:lanes)if(e&&e->state!=Engine::Idle)retire(*e);
}
static void startSearch(int p,const vvenc::PelStorage& org,const std::vector<vvenc::Picture*>& refs,
            int bs,bool extra,int pattern,const int16_t (*a)[4],const int16_t (*b)[8],const BlendPlan* plan){
    selectFree(p,org.Y().width,org.Y().height,bs);
    auto& e=*engine;
    auto t=Clock::now();
    int count=int(refs.size()),fresh=0;
    check(count>0&&count<Slots&&e.B==bs,"MCTF23: referencias");
    e.begin(p);e.numRefs=count;e.extraLevel=extra;e.upload(p,org,fresh);
    for(int i=0;i<16;i++){
        for(int j=0;j<4;j++)e.meta->f4[4*i+j]=a[i][j];
        for(int j=0;j<8;j++)e.meta->f8[8*i+j]=b[i][j];
    }
    for(int i=0;i<count;i++){
        check(std::abs(refs[i]->poc-p)<=VVENC_MCTF_RANGE,"MCTF23: ventana");
        e.meta->refs[i]=e.upload(refs[i]->poc,refs[i]->getOrigBuffer(),fresh);
    }
    auto& j=e.job;
    int top=extra?3:2;j.pattern=pattern;
    if(fresh)for(int l=1;l<=top;l++){
        j.width=e.W>>l;j.height=e.H>>l;j.start=e.offset[l];j.source=e.offset[l-1];
        e.dispatch(Mip,(j.width+63)/64,j.height,fresh);
    }
    int base=e.N;
    j.prev=-1;
    for(int level=top;level>=-1;level--){
        int l=std::max(0,level);
        j.bs=level<0?bs:2*bs;
        j.width=e.W>>l;j.height=e.H>>l;j.start=e.offset[l];
        j.nx=(j.width-8)/j.bs+1;j.ny=(j.height-8)/j.bs+1;
        j.base=level<0?0:base;
        base+=j.nx*j.ny;
        check(j.base+j.nx*j.ny<=e.capacity,"MCTF23: capacidad");
        e.dispatch(Search,j.nx,j.ny,count);
        if(level<0)e.dispatch(Fraction,j.nx,j.ny,count);
        // The top level tests one common grid. Induction along each
        // diagonal shows neither neighbor can introduce a new vector.
        if(deep&&j.prev<0)stats.skipped+=j.nx+j.ny-2;
        else for(j.diag=1;j.diag<j.nx+j.ny-1;j.diag++){
            j.first=std::max(0,j.diag-j.ny+1);
            e.dispatch(Wave,std::min(j.diag+1,j.nx)-j.first,1,count);
        }
        j.prev=j.base;j.prevWidth=j.nx;j.prevHeight=j.ny;
        j.allocatedX=j.width/j.bs+1;j.allocatedY=j.height/j.bs+1;
    }
    check(j.nx*j.ny==e.N,"MCTF23: cuadricula final");
    // Reuse SEARCH-only constants for METRIC's optional output base.
    e.mvOffset=plan?size_t(e.W)*e.H*3:0;
    j.allocatedX=deep?int(e.mvOffset/4)+1:0;
    e.dispatch(Metric,j.nx,j.ny,count);
    // The initial reference list often survives adaptation intact. Keep the
    // speculative filtered image and the host MV copy in disjoint byte ranges.
    if(plan){
        j.total=count;j.correctPlane=plan->correct;
        for(int i=0;i<count;i++){
            int delta=std::abs(refs[i]->poc-p);
            check(delta>=1&&delta<=VVENC_MCTF_RANGE,"MCTF24: temporal distance");
            e.meta->strength[i]=plan->table[delta-1];
        }
        e.meta->scale[0]=plan->strength*0.4;e.meta->scale[1]=plan->strength*plan->chroma;
        e.meta->sigma[0]=plan->sigmaY;e.meta->sigma[1]=900.0;
        e.dispatch(Blend,j.nx,j.ny,3);
        e.mvOffset=size_t(e.W)*e.H*3;e.hasBlend=true;stats.plannedBlends++;
    }
    e.endKernel();
    if(deep){
        stats.packed+=size_t(e.N)*count;
        vk::MemoryBarrier visible(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eHostRead);
        e.cb.pipelineBarrier(vk::PipelineStageFlagBits::eComputeShader,vk::PipelineStageFlagBits::eHost,{},1,&visible,0,nullptr,0,nullptr);
    }else{
    vk::MemoryBarrier barrier(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eTransferRead);
    e.cb.pipelineBarrier(vk::PipelineStageFlagBits::eComputeShader,vk::PipelineStageFlagBits::eTransfer,{},1,&barrier,0,nullptr,0,nullptr);
    for(int i=0;i<count;i++){
        vk::BufferCopy region(size_t(e.meta->refs[i])*e.capacity*sizeof(Candidate),e.mvOffset+size_t(i)*e.N*sizeof(Candidate),e.N*sizeof(Candidate));
        e.cb.copyBuffer(*e.bank[1].buf,*e.bank[3].buf,1,&region);
    }
    }
    e.launch(Engine::SearchPending);
    stats.search+=elapsed(t);
}
void prefetch(int p,const vvenc::PelStorage& org,const std::vector<vvenc::Picture*>& refs,
              int bs,bool extra,int pattern,const int16_t (*a)[4],const int16_t (*b)[8],const BlendPlan* plan){
    if(!overlap||busy()||findTarget(p))return;
    // Sweep predictions skipped by a changed GOP before a host upload
    // can wrap onto a slot still referenced by that prediction.
    for(auto& lane:lanes)if(lane&&lane->state==Engine::SearchPending&&
        p-lane->target+2*VVENC_MCTF_RANGE>=lane->slots)retire(*lane);
    startSearch(p,org,refs,bs,extra,pattern,a,b,plan);
    stats.ahead++;
    uint64_t pending=0;
    for(auto& lane:lanes)if(lane&&lane->state==Engine::SearchPending)pending++;
    stats.peak=std::max(stats.peak,pending);
}
void search(int p,const vvenc::PelStorage& org,const std::vector<vvenc::Picture*>& refs,List& list,int bs,bool extra,int pattern,
            const int16_t (*a)[4],const int16_t (*b)[8],const Poll& poll){
    check(list.size()<Slots&&list.size()>=refs.size(),"MCTF24: reference list");
    for(auto& lane:lanes)if(lane&&lane->state==Engine::SearchPending&&lane->target<p)retire(*lane);
    auto* queued=findTarget(p);
    if(queued)engine=queued;
    if(queued&&engine->same(p,org,refs,bs,extra,pattern)){
        stats.consumed++;stats.leadMs+=elapsed(engine->submitted);
        if(engine->ready())stats.ready++;
    }else{
        if(queued)retire(*queued);
        startSearch(p,org,refs,bs,extra,pattern,a,b,nullptr);
    }
    auto& e=*engine;
    auto& j=e.job;
    int count=int(refs.size());
    auto t=Clock::now();
    e.join(poll);
    for(int i=0;i<count;i++){
        list[list.size()-count+i].vkGeneration=e.meta->refs[i];
        auto& field=list[list.size()-count+i].mvs;
        auto* data=reinterpret_cast<const Candidate*>(static_cast<const uint8_t*>(e.bank[3].ptr)+e.mvOffset)+i*e.N;
        check(field.w()==j.nx&&field.h()==j.ny,"MCTF23: rejilla nativa");
        for(int y=0;y<j.ny;y++)for(int x=0;x<j.nx;x++){
            auto& dst=field.get(x,y);
            int idx=y*j.nx+x;
            Candidate src;
            if(deep){
                auto* q=static_cast<const uint32_t*>(e.bank[3].ptr)+e.mvOffset/4+3*(i*e.N+idx);
                src={int16_t(q[0]),int16_t(q[0]>>16),int(q[1]),int(q[2])};
            }else src=data[idx];
            if(audit){
                stats.mvDiff+=dst.x!=src.x||dst.y!=src.y;
                stats.metricDiff+=dst.error!=src.error||dst.rmsme!=src.rms;
            }
            dst.set(src.x,src.y,src.error);dst.rmsme=uint16_t(src.rms);
            dst.overlap=double(std::min(bs,e.W-x*bs)*std::min(bs,e.H-y*bs))/(bs*bs);
        }
    }
    stats.refs+=count;stats.blocks+=count*e.N;stats.search+=elapsed(t);
}
static void readBlend(vvenc::PelStorage& dst,const Poll& poll);
void blend(int p,List& list,vvenc::PelStorage& dst,double strength,const double* table,const double* sigma,double chroma,bool correct,bool canDefer,const Poll& poll){
    auto t=Clock::now();
    check(engine&&list.size()<Slots,"MCTF23: sin referencias");
    auto& e=*engine;
    // Never accept a stale prediction after pruning, adding or reordering refs.
    bool match=e.state==Engine::Idle&&e.hasBlend&&e.target==p&&int(list.size())==e.numRefs&&e.job.correctPlane==int(correct);
    for(int c=0;match&&c<2;c++)
        match=e.meta->scale[c]==strength*(c?chroma:0.4)&&e.meta->sigma[c]==sigma[c];
    for(int i=0;match&&i<e.numRefs;i++){
        int s=e.meta->refs[i];
        match=int(list[i].vkGeneration)==s&&e.root->address[s]==list[i].picBuffer.Y().buf&&
              e.meta->strength[i]==table[list[i].index];
    }
    if(match){
        stats.reusedBlends++;e.hasBlend=false;
        readBlend(dst,poll);
        return;
    }
    e.begin(p);
    auto& j=e.job;
    j.width=e.W;j.height=e.H;j.bs=e.B;j.nx=(e.W+e.B-1)/e.B;j.ny=(e.H+e.B-1)/e.B;
    j.total=int(list.size());j.correctPlane=correct;
    for(int i=0;i<j.total;i++){
        int s=int(list[i].vkGeneration);
        check(s>=0&&s<e.slots&&e.root->address[s]==list[i].picBuffer.Y().buf,"MCTF23: referencia caducada");
        e.meta->refs[i]=s;e.meta->strength[i]=table[list[i].index];
    }
    for(int c=0;c<2;c++){e.meta->scale[c]=strength*(c?chroma:0.4);e.meta->sigma[c]=sigma[c];}
    e.dispatch(Blend,j.nx,j.ny,3);
    e.endKernel();
    e.launch(Engine::BlendPending);
    stats.blend+=elapsed(t);
    if(overlap&&canDefer){stats.lateBlend++;return;}
    readBlend(dst,poll);
}
void finishBlend(int p,vvenc::Picture& picture,const Poll& poll){
    if(!engine||engine->state!=Engine::BlendPending)return;
    check(engine->target==p&&picture.poc==p,"MCTF24: stale blend");
    stats.blendLeadMs+=elapsed(engine->submitted);
    if(engine->ready())stats.readyBlend++;
    readBlend(picture.getFilteredOrigBuffer(),poll);
}
static void readBlend(vvenc::PelStorage& dst,const Poll& poll){
    auto& e=*engine;
    auto t=Clock::now();
    if(e.state==Engine::BlendPending)e.join(poll);
    auto* src=static_cast<const int16_t*>(e.bank[3].ptr);
    for(int c=0;c<3;c++){
        auto& plane=dst.bufs[c];
        for(unsigned y=0;y<plane.height;y++,src+=plane.width){
            auto out=plane.buf+y*plane.stride;
            if(audit)for(unsigned x=0;x<plane.width;x++){
                uint64_t d=std::abs(out[x]-src[x]);stats.diff[c]+=d!=0;
                stats.maxDiff=std::max(stats.maxDiff,d);
            }
            std::memcpy(out,src,2*plane.width);
        }
    }
    stats.pixels+=e.W*e.H*3/2;stats.frames++;stats.blend+=elapsed(t);
}
}
