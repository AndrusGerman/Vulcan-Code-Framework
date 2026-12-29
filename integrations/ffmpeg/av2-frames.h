#pragma once
#include <stdint.h>
// Plain C boundary between the decoder and the private FFmpeg build.
// AVFrame, AVPacket, AVCodecContext and their allocators stay in their DLL.
typedef struct VkcfAv2FramesConfig {
    uint32_t size;
    int width,height,fps_num,fps_den;
    int preset,rate,qp,lp,mini_gop,mode,pq;
    const char *mdcv,*cll,*report,*output;
} VkcfAv2FramesConfig;
typedef struct VkcfAv2Pixels {
    uint8_t* plane[3];
    int stride[3]; // bytes
} VkcfAv2Pixels;
typedef int (*VkcfFramesOpen)(void**,const VkcfAv2FramesConfig*);
typedef int (*VkcfFramesAcquire)(void*,VkcfAv2Pixels*);
// Each token holds a separate reference allocated by the source library.
// Borrow consumes all three tokens, even on error.
typedef struct VkcfAv2Borrowed {
    VkcfAv2Pixels pixels;
    void* tokens[3];
    void (*release)(void*,uint8_t*);
} VkcfAv2Borrowed;
typedef int (*VkcfFramesBorrow)(void*,VkcfAv2Borrowed*);
typedef int (*VkcfFramesSend)(void*);
typedef int (*VkcfFramesClose)(void**,int);
