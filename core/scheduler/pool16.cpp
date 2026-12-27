#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
#include "pool16.hpp"
#include "profile.hpp"
#include <algorithm>
#include <exception>
#include <stdexcept>
#include <utility>

namespace pool16 {
// The VVenC slot owns its context across invocations. The thread assigned
// by the pool is allowed to change after each WAITING -> RUNNING transition.
struct Context {
    void *stack=nullptr,*scheduler=nullptr;
    std::atomic<bool>* fence=nullptr;
    int last=-1;
    trace::Step step=trace::P_IGNORE;
    std::function<void()> job;
    std::exception_ptr error;
};
static Context contexts[24];
static std::atomic<uint32_t> freeMask{0};
static thread_local Context* current=nullptr;
static void maximum(std::atomic<uint64_t>& high,uint64_t value){
    auto prev=high.load();
    while(prev<value&&!high.compare_exchange_weak(prev,value)){}
}
static VOID WINAPI entry(void* data){
    auto& c=*static_cast<Context*>(data);
    for(;;){
        try{c.job();}catch(...){c.error=std::current_exception();}
        SwitchToFiber(c.scheduler);
    }
}
Session::Session(bool enabled,bool dense,unsigned threads){
    stress=dense;groups=maxGroups=0;
    parked=continued=migrated=leases=misses=peak=returned=live=outstanding=peakPending=wins=reused=0;
    capacity=0;
    if(enabled){
        unsigned target=std::min(24u,threads+std::max(4u,threads/2));
        for(;capacity<target;capacity++){
            auto& c=contexts[capacity];
            c.stack=CreateFiberEx(65536,4*1024*1024,FIBER_FLAG_FLOAT_SWITCH,entry,&c);
            if(!c.stack)break;
        }
        if(!capacity)throw std::runtime_error("CreateFiberEx failed");
    }
    freeMask=(1u<<capacity)-1;
}
Session::~Session(){
    for(unsigned i=0;i<capacity;i++){
        auto& c=contexts[i];
        DeleteFiber(c.stack);
        c=Context{};
    }
    freeMask=0;capacity=0;
}
Context* take(){
    if(!IsThreadAFiber()&&!ConvertThreadToFiberEx(nullptr,FIBER_FLAG_FLOAT_SWITCH))return nullptr;
    auto mask=freeMask.load();
    while(mask){
        unsigned long i;
        _BitScanForward(&i,mask);
        if(freeMask.compare_exchange_weak(mask,mask&(mask-1))){
            ++leases;maximum(peak,++live);
            return &contexts[i];
        }
    }
    ++misses;return nullptr;
}
unsigned index(Context* c){return unsigned(c-contexts);}
bool ready(Context* c){return !c||!c->fence||c->fence->load(std::memory_order_acquire);}
bool attached(){return current!=nullptr;}
void suspend(std::atomic<bool>& flag){
    auto& c=*current;
    c.fence=&flag;
    ++parked;maximum(peakPending,++outstanding);
    SwitchToFiber(c.scheduler);
}
bool run(Context*& slot,int worker,std::function<void()> action){
    auto& c=*slot;
    if(!IsThreadAFiber()&&!ConvertThreadToFiberEx(nullptr,FIBER_FLAG_FLOAT_SWITCH))
        throw std::runtime_error("Cannot resume CTU fiber");
    const bool again=c.fence!=nullptr;
    if(again){
        --outstanding;++continued;
        if(c.last!=worker)++migrated;
        c.fence=nullptr;
    }else c.job=std::move(action);
    c.last=worker;c.scheduler=GetCurrentFiber();
    auto before=trace::P_IGNORE;
    if(trace::active){
        before=trace::local.stage;
        if(again)trace::local.change(c.step);
    }
    current=&c;
    SwitchToFiber(c.stack);
    current=nullptr;
    if(trace::active)c.step=trace::local.change(before);
    if(c.fence)return false;
    auto error=std::exchange(c.error,{});
    c.job={};c.last=-1;
    --live;++returned;
    auto i=index(slot);slot=nullptr;
    freeMask.fetch_or(1u<<i);
    if(error)std::rethrow_exception(error);
    return true;
}
}
