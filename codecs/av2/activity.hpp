#pragma once
#include "hooks.h"
#include "md-activity.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>
#include <nlohmann/json.hpp>

namespace vkcf::av2 {
// Count wall time once, even when many SVT workers are active. Events are
// recorded only after completion. Never hold the trace lock while waiting.
class Activity {
    struct Event {uint64_t tick;uint32_t poc;uint8_t kind;int8_t change;uint8_t layer;};
    static_assert(sizeof(Event)==16);
    static constexpr const char* names[]={"motion","temporal_filter","tpl","mode_decision","deblock",
        "cdef","restoration","entropy","source_ops","resources","analysis","picture_decision",
        "initial_rate","picture_manager","rate_control","mode_config","packetization","lock_wait","submit_fence"};
    static constexpr unsigned kinds=sizeof(names)/sizeof(*names);
    std::vector<Event> events;
    std::mutex guard;
    std::atomic<uint64_t> dropped{0};
public:
    static constexpr unsigned lockWait=kinds-2,fenceWait=kinds-1;
    static constexpr unsigned extraCount=lockWait-9;
    static constexpr const char* stageName(unsigned i){return names[i];}
    void record(unsigned kind,uint64_t start,uint64_t end,uint64_t poc=UINT64_MAX,unsigned layer=255) noexcept {
        try{
            std::lock_guard<std::mutex> lock(guard);
            if(start>end||kind>=kinds||events.size()>=2097152u){++dropped;return;}
            if(events.size()==events.capacity())events.reserve(std::max<size_t>(8192,2*events.size()));
            const uint8_t tag=poc<UINT32_MAX&&layer<=MdActivity::intra?uint8_t(layer):uint8_t(255);
            events.push_back({start,uint32_t(poc),uint8_t(kind),1,tag});
            events.push_back({end,uint32_t(poc),uint8_t(kind),-1,tag});
        }catch(...){++dropped;}
    }
    static void fence(void* context,uint64_t start,uint64_t end) noexcept {
        static_cast<Activity*>(context)->record(fenceWait,start,end);
    }
    nlohmann::json report(uint64_t gapBegin=0,uint64_t gapEnd=0){
        using J=nlohmann::json;
        std::lock_guard<std::mutex> lock(guard);
        std::sort(events.begin(),events.end(),[](const Event& a,const Event& b){
            return a.tick!=b.tick?a.tick<b.tick:a.change>b.change;
        });

        std::array<uint64_t,kinds> worker{},covered{},alone{},count{};
        std::array<int,kinds> active{},peak{};
        std::array<uint64_t,6> levels{};
        std::array<uint64_t,kinds> gapWorkers{},gapCovered{},gapAlone{};
        MdActivity md;
        uint64_t busy=0,parallel=0;
        const bool inspect=gapEnd>gapBegin;
        uint64_t elapsed=0,wait=0,waitNoMd=0,mdOnlyOne=0;
        uint64_t prev=events.empty()?0:events.front().tick;
        for(auto e:events){
            const uint64_t dt=e.tick-prev;
            if(dt){
                unsigned tasks=0,groups=0,last=0;
                for(unsigned k=0;k<kinds;k++)if(active[k]>0){
                    worker[k]+=dt*active[k];
                    covered[k]+=dt;
                    if(k<lockWait){++groups;tasks+=active[k];last=k;}
                }
                if(groups==1)alone[last]+=dt;
                if(active[3])md.interval(dt,groups==1,active[fenceWait]>0);
                // Match the monotonic clock used by queue submissions. Count
                // overlapping workers once for elapsed time, once each for cost.
                if(inspect&&prev<gapEnd&&e.tick>gapBegin){
                    const auto span=std::min(e.tick,gapEnd)-std::max(prev,gapBegin);
                    if(groups)busy+=span;
                    if(groups>1)parallel+=span;
                    if(groups==1)gapAlone[last]+=span;
                    for(unsigned k=0;k<kinds;k++)if(active[k]>0){
                        gapWorkers[k]+=span*active[k];
                        gapCovered[k]+=span;
                    }
                }
                if(tasks==1&&active[3])mdOnlyOne+=dt;
                const bool waiting=active[lockWait]||active[fenceWait];
                if(waiting){wait+=dt;if(!active[3])waitNoMd+=dt;}
                levels[tasks<3?tasks:tasks<=4?3:tasks<=8?4:5]+=dt;
                elapsed+=dt;
            }
            prev=e.tick;
            active[e.kind]+=e.change;
            if(e.kind==3)md.change(e.tick,e.poc,e.layer,e.change);
            if(e.change>0)++count[e.kind];
            if(active[e.kind]<0)++dropped;
            peak[e.kind]=std::max(peak[e.kind],active[e.kind]);
        }
        J result={{"span_ms",elapsed/1e6},{"wait_union_ms",wait/1e6},{"wait_without_md_ms",waitNoMd/1e6},
                  {"md_single_task_ms",mdOnlyOne/1e6},{"intervals",events.size()/2},{"dropped",dropped.load()}};
        result["md_frames"]=md.report();
        const char* bins[]={"uncovered","one","two","three_four","five_eight","more"};
        for(unsigned b=0;b<6;b++)result["task_bins_ms"][bins[b]]=levels[b]/1e6;
        for(unsigned k=0;k<kinds;k++){
            auto& record=result["areas"][names[k]];
            record={{"count",count[k]},{"wall_ms",covered[k]/1e6},{"worker_ms",worker[k]/1e6},{"peak",peak[k]}};
            if(k<lockWait)record["alone_ms"]=alone[k]/1e6;
        }
        if(inspect){
            auto& gap=result["longest_queue_gap"];
            gap={{"ms",(gapEnd-gapBegin)/1e6},{"uncovered_ms",(gapEnd-gapBegin-busy)/1e6},
                 {"overlap_ms",parallel/1e6},{"areas",J::object()}};
            for(unsigned k=0;k<kinds;k++)if(gapCovered[k]){
                auto& row=gap["areas"][names[k]];
                row={{"wall_ms",gapCovered[k]/1e6},{"worker_ms",gapWorkers[k]/1e6}};
                if(k<lockWait)row["alone_ms"]=gapAlone[k]/1e6;
            }
        }
        return result;
    }
};
struct FieldMutex {
    std::mutex inner;
    Activity* trace=nullptr;
    void lock(){
        if(!trace){inner.lock();return;}
        if(inner.try_lock())return;
        const auto start=vkcf_me_clock();
        inner.lock();
        trace->record(Activity::lockWait,start,vkcf_me_clock());
    }
    void unlock(){inner.unlock();}
};
}
