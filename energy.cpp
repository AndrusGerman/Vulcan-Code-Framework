#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "energy.hpp"
#include "field.hpp"
namespace energy {
namespace {
double processor(){
    FILETIME create,exit,kernel,user;
    if(!GetProcessTimes(GetCurrentProcess(),&create,&exit,&kernel,&user))return 0;
    auto ticks=[](FILETIME x){return (uint64_t(x.dwHighDateTime)<<32)|x.dwLowDateTime;};
    return double(ticks(kernel)+ticks(user))*1e-7;
}
// NVML read-only telemetry. Never alter hardware clocks or power limits.
struct Sensor {
    HMODULE lib=LoadLibraryExW(L"nvml.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    using Init=int(*)();
    using Handle=int(*)(unsigned,void**);
    using Query=int(*)(void*,unsigned*);
    Init close=nullptr;
    Query power=nullptr;
    void* device=nullptr;
    unsigned ceiling=1000000; // mW, reject driver sentinel values even without limits
    Sensor(){
        if(!lib)return;
        auto init=reinterpret_cast<Init>(GetProcAddress(lib,"nvmlInit_v2"));
        auto handle=reinterpret_cast<Handle>(GetProcAddress(lib,"nvmlDeviceGetHandleByIndex_v2"));
        if(!init||!handle||init()!=0)return;
        close=reinterpret_cast<Init>(GetProcAddress(lib,"nvmlShutdown"));
        if(handle(0,&device)==0){
            power=reinterpret_cast<Query>(GetProcAddress(lib,"nvmlDeviceGetPowerUsage"));
            using Limits=int(*)(void*,unsigned*,unsigned*);
            auto limits=reinterpret_cast<Limits>(GetProcAddress(lib,"nvmlDeviceGetPowerManagementLimitConstraints"));
            unsigned lo=0,hi=0;
            if(limits&&limits(device,&lo,&hi)==0&&hi>0&&hi<800000)ceiling=hi+hi/4;
        }
    }
    double watts(){
        unsigned mw=0;
        return power&&power(device,&mw)==0&&mw>0&&mw<=ceiling?mw*0.001:-1;
    }
    ~Sensor(){if(close)close();if(lib)FreeLibrary(lib);}
};
Sensor& sensor(){static Sensor instance;return instance;}
}
Monitor::Monitor(bool active,bool adaptive,unsigned workers):enabled(active),govern(adaptive),threads(workers){
    field::budget=govern?2:4;
    if(!enabled)return;
    previous=sensor().watts();
    base=lastCpu=processor();start=last=trace::Clock::now();
}
void Monitor::tick(bool final){
    if(!enabled)return;
    auto now=trace::Clock::now();
    double dt=std::chrono::duration<double>(now-last).count();
    if(dt<=0||(!final&&dt<0.4))return;
    double used=processor(),w=sensor().watts();
    if(previous>=0&&w>=0){
        joules+=0.5*(previous+w)*dt;seconds+=dt;++samples;
        if(govern&&!final){
            double load=(used-lastCpu)/(dt*threads);
            bool next=limited?(load>0.63||w>28):(load>0.84||w>40);
            if(next!=limited){limited=next;++changes;field::budget=limited?1:2;}
        }
    }
    cpu=used-base;lastCpu=used;last=now;previous=w;
}
}
