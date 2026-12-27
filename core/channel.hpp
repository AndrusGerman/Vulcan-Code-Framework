#pragma once
#include <vkcf/frames.h>
namespace vkcf {
enum Action : uint32_t { InputFrame=1, Drain=2, Stop=3 };
struct Channel {
    vkcf_frame_config config;
    uint32_t action,bytes,key,done,status;
    int64_t pts,dts;
    uint8_t* pixels(){return reinterpret_cast<uint8_t*>(this+1);}
};
inline bool valid(const vkcf_frame_config& c){
    return c.struct_size==sizeof(c)&&c.width>=128&&c.height>=128&&c.width<=8192&&c.height<=8192&&
        !((c.width|c.height)&1)&&c.qp<=63&&c.threads>=1&&c.threads<=64&&c.backend<=1&&
        c.fps_num&&c.fps_num<=1000000&&c.fps_den&&c.fps_den<=1000000&&
        c.fps_num>=c.fps_den&&c.fps_num<=240*c.fps_den;
}
inline uint32_t capacity(const vkcf_frame_config& c){return 4*c.width*c.height+65536;}
struct Port {
    Channel* channel;
    bool (*wait)(Port*);
    void (*reply)(Port*);
};
}
