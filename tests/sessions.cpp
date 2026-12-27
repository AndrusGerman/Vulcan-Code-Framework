#include <vkcf/frames.h>
#include <future>
#include <vector>
#include <cstdio>
#include <stdexcept>
#include <memory>
#define OK(x) if(!(x))throw std::runtime_error(#x)
static int run(unsigned backend){
    vkcf_frame_config c={sizeof(c),256,144,24,1,30,4,backend};
    vkcf_session* raw=nullptr;
    vkcf_packet pkt{};
    OK(vkcf_frames_open(&c,&raw,&pkt)==VKCF_OK);
    std::unique_ptr<vkcf_session,decltype(&vkcf_frames_close)> session(raw,vkcf_frames_close);
    OK(pkt.bytes>0);
    std::vector<uint16_t> pixels(264*144,512);
    auto base=reinterpret_cast<uint8_t*>(pixels.data());
    vkcf_picture p={{base,base,base},{528,528,528}};
    int count=0;
    bool seen[72]={};
    OK(vkcf_frames_step(raw,nullptr,&pkt)==VKCF_INVALID);
    for(int i=0;i<180&&!pkt.done;i++){
        pixels[0]=i;
        OK(vkcf_frames_step(raw,i<72?&p:nullptr,&pkt)==VKCF_OK);
        if(pkt.bytes){
            OK(pkt.pts>=0&&pkt.pts<72&&!seen[pkt.pts]);
            seen[pkt.pts]=true; ++count;
        }
    }
    OK(count==72&&pkt.done);
    OK(vkcf_frames_step(raw,&p,&pkt)==VKCF_INVALID);
    return count;
}
int main()try{
    auto gpu=std::async(std::launch::async,run,1);
    int cpu=run(0);
    std::printf("Independent frames CPU %d RD30 %d\n",cpu,gpu.get());
    return 0;
}catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}
