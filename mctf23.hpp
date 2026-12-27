#pragma once
#include <cstdint>
#include <deque>
#include <vector>
#include <functional>
#include <string>
namespace vvenc { struct Picture; struct PelStorage; struct TemporalFilterSourcePicInfo; }
namespace mctf23 {
struct Stats {
    std::string name;
    uint64_t bytes=0,uploads=0,hits=0,refs=0,blocks=0,frames=0,pixels=0,submits=0,dispatches=0;
    uint64_t mvDiff=0,metricDiff=0,diff[3]={},maxDiff=0;
    double init=0,search=0,blend=0,wait=0;
    double times[6]={};
    uint64_t timed=0,peak=0,lanes=0,skipped=0,packed=0;
    uint64_t plannedBlends=0,reusedBlends=0;
    uint64_t ahead=0,consumed=0,discarded=0,ready=0,lateBlend=0,readyBlend=0,polls=0;
    double searchWait=0,blendWait=0,pollMs=0,leadMs=0,blendLeadMs=0;
    bool local=false,sharedQueue=false;
};
extern Stats stats;
extern bool active,audit,overlap,deep;
struct Session {
    Session(bool enable,bool check,bool async,bool queued=false);
    ~Session();
    Session(const Session&)=delete;
};
using List=std::deque<vvenc::TemporalFilterSourcePicInfo>;
using Poll=std::function<void()>;
bool busy();
void drain();
void finishBlend(int poc,vvenc::Picture&,const Poll&);
struct BlendPlan {
    const double* table;
    double strength,chroma,sigmaY;
    bool correct;
};
void prefetch(int poc,const vvenc::PelStorage&,const std::vector<vvenc::Picture*>&,int bs,bool extra,int pattern,
              const int16_t (*)[4],const int16_t (*)[8],const BlendPlan*);
void search(int poc,const vvenc::PelStorage&,const std::vector<vvenc::Picture*>&,List&,int bs,bool extra,int pattern,
            const int16_t (*)[4],const int16_t (*)[8],const Poll&);
void blend(int poc,List&,vvenc::PelStorage&,double,const double*,const double*,double,bool,bool,const Poll&);
}
