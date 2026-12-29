#include "../codecs/av2/segment-memory.hpp"
int main(){
    using Plan=vkcf::av2::SegmentMemory;
    constexpr uint64_t mi=1024*1024,frame=3840*2160*3;
    Plan automatic(frame,0);
    Plan::Use child[]={{5906*mi,15689*mi},{0,0}};
    // A free-RAM-only test would have admitted the second session.
    if(automatic.allows({13175*mi,8925*mi},1,child))return 1;
    if(automatic.allows({25000*mi,27000*mi},2,child))return 2;
    if(!automatic.allows({14000*mi,26000*mi},1,child))return 3;
    if(automatic.allows({5000*mi,40000*mi},1,child))return 4;
    Plan compact(frame,3);
    if(!compact.allows({14000*mi,15000*mi},1,child))return 5;
    if(compact.allows({14000*mi,15000*mi},1,child+1))return 6;
    compact.observe({7ull<<30,17ull<<30});
    if(compact.allows({14000*mi,15000*mi},1,child))return 7;
    if(!compact.allows({18000*mi,28000*mi},1,child))return 8;
    if(compact.allows({0,0},0,nullptr))return 9;
    return 0;
}
