#pragma once
#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>
#include <nlohmann/json.hpp>

namespace vkcf::av2 {
// Replay after encoding. Different worker tasks for one picture do not
// count as independent pictures. The caller sorts same-tick starts first.
class MdActivity {
    struct Row {
        uint32_t poc=0;
        unsigned layer=0,active=0,tasks=0,peak=0;
        uint64_t start=0,wall=0,worker=0,unique=0,alone=0,unfenced=0;
    };
    std::map<uint32_t,Row> rows;
    std::map<uint32_t,Row*> live;
    unsigned peak=0;
    uint64_t multi=0,sharedAlone=0,invalid=0;
public:
    static constexpr unsigned intra=8;
    void change(uint64_t tick,uint32_t poc,unsigned layer,int delta){
        auto& r=rows[poc];
        if(!r.tasks){r.poc=poc;r.layer=layer;}
        if(r.layer!=layer||layer>intra)++invalid;
        if(delta==1){
            ++r.tasks;
            if(!r.active++){
                live[poc]=&r;
                r.start=tick;
            }
        }else if(!r.active)++invalid;
        else if(!--r.active){
            r.wall+=tick-r.start;
            live.erase(poc);
        }
    }
    void interval(uint64_t dt,bool onlyMd,bool fence){
        if(live.empty()||!dt)return;
        peak=std::max(peak,unsigned(live.size()));
        for(auto& [_,r]:live){
            r->worker+=dt*r->active;
            r->peak=std::max(r->peak,r->active);
        }
        if(live.size()>1){
            multi+=dt;
            if(onlyMd)sharedAlone+=dt;
            return;
        }
        auto& r=*live.begin()->second;
        r.unique+=dt;
        if(onlyMd){
            r.alone+=dt;
            if(!fence)r.unfenced+=dt;
        }
    }
    nlohmann::json report() const {
        using J=nlohmann::json;
        J out={{"frames",rows.size()},{"peak_frames",peak},{"multi_ms",multi/1e6},
               {"multi_alone_ms",sharedAlone/1e6},{"invalid",invalid+live.size()}};
        auto& pictures=out["pictures"]=J::array();
        for(const auto& [poc,r]:rows){
            pictures.push_back({{"poc",poc},{"layer",r.layer},{"tasks",r.tasks},{"peak_workers",r.peak},
                {"worker_ms",r.worker/1e6},{"wall_ms",r.wall/1e6},{"unique_ms",r.unique/1e6},
                {"alone_ms",r.alone/1e6},{"alone_without_fence_ms",r.unfenced/1e6}});
        }
        return out;
    }
};
}
