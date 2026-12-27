#include <cstdint>
#include <vector>
#include <cstdio>
#include <stdexcept>
#include "../integrations/ffmpeg/direct.hpp"
extern "C" {
#include <libavutil/hwcontext.h>
}
#define OK(x) if(!(x))throw std::runtime_error(#x)
void probe(AVBufferRef* device,AVPixelFormat fmt){
    constexpr int w=528,h=304;
    auto frames=av_hwframe_ctx_alloc(device);OK(frames);
    auto c=reinterpret_cast<AVHWFramesContext*>(frames->data);
    c->format=AV_PIX_FMT_VULKAN;c->sw_format=fmt;c->width=w;c->height=h;
    OK(av_hwframe_ctx_init(frames)>=0);
    AVFrame* cpu=av_frame_alloc(),*gpu=av_frame_alloc();
    cpu->width=w;cpu->height=h;cpu->format=fmt;
    OK(av_frame_get_buffer(cpu,64)>=0);
    OK(av_hwframe_get_buffer(frames,gpu,0)>=0);
    vkcf::Direct convert;
    bool ten=fmt==AV_PIX_FMT_P010LE;
    for(int t=0;t<4;t++){
        for(int k=0;k<2;k++)for(int y=0;y<(h>>k);y++){
            auto row=cpu->data[k]+cpu->linesize[k]*y;
            for(int x=0;x<w;x++){
                unsigned v=7*x+13*y+t+171*k;
                if(ten)reinterpret_cast<uint16_t*>(row)[x]=(v&1023)<<6;
                else row[x]=uint8_t(v);
            }
        }
        OK(av_hwframe_transfer_data(gpu,cpu,0)>=0);
        std::vector<uint16_t> result[3];uint8_t* ptr[3];int strides[3];
        for(int i=0;i<3;i++){
            strides[i]=(i?w:w*2)+32;result[i].resize(strides[i]*h/2);
            ptr[i]=(uint8_t*)result[i].data();
        }
        OK(convert.unpack(gpu,ptr,strides));
        for(int k=0;k<3;k++)for(int y=0;y<(k?h/2:h);y++)for(int x=0;x<(k?w/2:w);x++){
            int v=7*(k?2*x+k-1:x)+13*y+t+(k?171:0);
            OK(result[k][y*strides[k]/2+x]==(ten?(v&1023):4*(v&255)));
        }
    }
    av_frame_free(&cpu);av_frame_free(&gpu);av_buffer_unref(&frames);
}
int main()try{
    AVBufferRef* device=nullptr;
    OK(av_hwdevice_ctx_create(&device,AV_HWDEVICE_TYPE_VULKAN,"NVIDIA",nullptr,0)>=0);
    probe(device,AV_PIX_FMT_NV12);probe(device,AV_PIX_FMT_P010LE);
    av_buffer_unref(&device);
    puts("Direct NV12/P010 OK: 8 shared Vulkan frames, all samples and strides");return 0;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
