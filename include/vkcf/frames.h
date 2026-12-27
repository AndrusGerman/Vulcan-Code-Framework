#pragma once
#include "vkcf.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct vkcf_session vkcf_session;
typedef struct vkcf_frame_config {
    uint32_t struct_size,width,height,fps_num,fps_den,qp,threads,backend;
} vkcf_frame_config;
typedef struct vkcf_picture {
    const uint8_t* plane[3];
    int stride[3]; /* bytes, positive, planar 4:2:0 LE, 10 bits */
} vkcf_picture;
typedef struct vkcf_packet {
    const uint8_t* data;
    uint32_t bytes;
    int64_t pts,dts; /* time base fps_den/fps_num */
    uint32_t key,done;
} vkcf_packet;
/* Each independent session owns a worker. Serialize calls on a single
   session. Output remains valid until the next step or destruction.
   One input per step. Pass NULL repeatedly to flush until done. */
VKCF_API int vkcf_frames_open(const vkcf_frame_config*,vkcf_session**,vkcf_packet* headers);
VKCF_API int vkcf_frames_step(vkcf_session*,const vkcf_picture*,vkcf_packet*);
VKCF_API void vkcf_frames_close(vkcf_session*);
#ifdef __cplusplus
}
#endif
