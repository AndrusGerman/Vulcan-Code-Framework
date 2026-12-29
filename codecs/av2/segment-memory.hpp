#pragma once
#include <algorithm>
#include <cstdint>

namespace vkcf::av2 {
// Windows commit can run out even when the physical working set fits.
// Reserve both, including growth still expected in live children. Revisit
// the decision after each collection so that unrelated pressure can fall.
struct SegmentMemory {
    static constexpr uint64_t margin=2ull<<30;
    uint64_t ram,commit;
    struct Use { uint64_t ram=0,commit=0; };
    SegmentMemory(uint64_t frameBytes,unsigned lp)
        // 10-bit 4K single-session measurements on this SVT build exceeded
        // 16 GiB at automatic LP and reached about 12 GiB at LP 3.
        :ram(frameBytes*256),commit(frameBytes*(lp&&lp<=2?448:lp==3?512:768)){}
    void observe(Use peak){
        ram=std::max(ram,peak.ram+peak.ram/16);
        commit=std::max(commit,peak.commit+peak.commit/16);
    }
    static bool fits(uint64_t available,uint64_t estimate,unsigned live,const Use* current,bool physical){
        if(available<margin||available-margin<estimate)return false;
        uint64_t room=available-margin-estimate;
        for(unsigned i=0;i<live;i++){
            const uint64_t present=physical?current[i].ram:current[i].commit;
            if(present>=estimate)continue;
            if(room<estimate-present)return false;
            room-=estimate-present;
        }
        return true;
    }
    bool allows(Use free,unsigned live,const Use* current)const{
        return fits(free.ram,ram,live,current,true)&&fits(free.commit,commit,live,current,false);
    }
};
}
