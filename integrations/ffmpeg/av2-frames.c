// The companion's libsvtav2 wrapper already owns the VKCF session and
// handles AV2 color OBUs. Keep one writable frame and no rawvideo queue.
#include "av2-frames.h"
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libavutil/mem.h>
#include <stdio.h>
#include <errno.h>
#define API __declspec(dllexport)
#define TRY(call) do { if((ret=(call))<0) goto fail; } while(0)
typedef struct Frames {
    AVCodecContext *enc;
    AVFrame *frame;
    AVPacket *pkt;
    AVFormatContext *mux;
    int64_t sent,packets;
    int acquired,ready;
} Frames;
static int receive(Frames *s,int drain){
    for(;;){
        int r=avcodec_receive_packet(s->enc,s->pkt);
        if(r==AVERROR(EAGAIN))return drain?AVERROR_INVALIDDATA:0;
        if(r==AVERROR_EOF)return drain?0:AVERROR_INVALIDDATA;
        if(r<0)return r;
        s->pkt->stream_index=0;
        av_packet_rescale_ts(s->pkt,s->enc->time_base,s->mux->streams[0]->time_base);
        r=av_write_frame(s->mux,s->pkt);
        av_packet_unref(s->pkt);
        if(r<0)return r;
        ++s->packets;
    }
}
API int vkcf_av2_frames_close(void **handle,int finish){
    if(!handle||!*handle)return finish?AVERROR(EINVAL):0;
    Frames *s=*handle;
    *handle=NULL;
    int ret=0;
    if(finish){
        if(!s->ready||!s->sent){ret=AVERROR(EINVAL);goto fail;}
        TRY(avcodec_send_frame(s->enc,NULL));
        TRY(receive(s,1));
        if(!s->packets){ret=AVERROR_INVALIDDATA;goto fail;}
        TRY(av_write_trailer(s->mux));
    }
fail:
    if(s->mux){
        if(s->mux->pb){
            int close_status=avio_closep(&s->mux->pb);
            if(ret>=0)ret=close_status;
        }
        avformat_free_context(s->mux);
    }
    av_packet_free(&s->pkt);
    av_frame_free(&s->frame);
    avcodec_free_context(&s->enc);
    av_free(s);
    return ret;
}
API int vkcf_av2_frames_open(void **handle,const VkcfAv2FramesConfig *c){
    if(!handle||*handle||!c||c->size!=sizeof(*c)||!c->report||!c->output||
        c->width<64||c->height<64||c->width>8192||c->height>8192||((c->width|c->height)&1)||
        c->fps_num<=0||c->fps_den<=0||c->lp<0||c->lp>6||(c->mini_gop&&c->mini_gop!=16))
        return AVERROR(EINVAL);
    const AVCodec *codec=avcodec_find_encoder_by_name("libsvtav2");
    if(!codec)return AVERROR_ENCODER_NOT_FOUND;
    Frames *s=av_mallocz(sizeof(*s));
    if(!s)return AVERROR(ENOMEM);
    *handle=s;
    AVCodecContext *e=s->enc=avcodec_alloc_context3(codec);
    s->frame=av_frame_alloc();
    s->pkt=av_packet_alloc();
    int ret=AVERROR(ENOMEM);
    if(!e||!s->frame||!s->pkt)goto fail;
    s->frame->width=e->width=c->width;
    s->frame->height=e->height=c->height;
    s->frame->format=e->pix_fmt=AV_PIX_FMT_YUV420P10LE;
    e->framerate=(AVRational){c->fps_num,c->fps_den};
    e->time_base=av_inv_q(e->framerate);
    if(c->pq){
        e->color_primaries=AVCOL_PRI_BT2020;
        e->color_trc=AVCOL_TRC_SMPTE2084;
        e->colorspace=AVCOL_SPC_BT2020_NCL;
        e->color_range=AVCOL_RANGE_MPEG;
        TRY(av_opt_set_int(e->priv_data,"vkcf_pq",1,0));
        if(c->mdcv)TRY(av_opt_set(e->priv_data,"vkcf_mdcv",c->mdcv,0));
        if(c->cll)TRY(av_opt_set(e->priv_data,"vkcf_cll",c->cll,0));
    }
    char params[64];
    snprintf(params,sizeof(params),"lp=%d%s",c->lp,c->mini_gop?":hierarchical-levels=4":"");
    TRY(av_opt_set(e->priv_data,"svtav2-params",params,0));
    TRY(av_opt_set_int(e->priv_data,"preset",c->preset,0));
    TRY(av_opt_set_int(e->priv_data,c->qp?"qp":"crf",c->rate,0));
    TRY(av_opt_set_int(e->priv_data,"vkcf_me",c->mode,0));
    TRY(av_opt_set(e->priv_data,"vkcf_report",c->report,0));
    TRY(av_frame_get_buffer(s->frame,64));
    TRY(avformat_alloc_output_context2(&s->mux,NULL,"ivf",c->output));
    AVStream *stream=avformat_new_stream(s->mux,NULL);
    if(!stream){ret=AVERROR(ENOMEM);goto fail;}
    TRY(avio_open(&s->mux->pb,c->output,AVIO_FLAG_WRITE));
    TRY(avcodec_open2(e,codec,NULL));
    stream->time_base=e->time_base;
    TRY(avcodec_parameters_from_context(stream->codecpar,e));
    TRY(avformat_write_header(s->mux,NULL));
    s->ready=1;
    return 0;
fail:
    vkcf_av2_frames_close(handle,0);
    return ret;
}
API int vkcf_av2_frames_acquire(void *handle,VkcfAv2Pixels *pixels){
    Frames *s=handle;
    if(!s||!s->ready||s->acquired||!pixels)return AVERROR(EINVAL);
    int ret=av_frame_make_writable(s->frame);
    if(ret<0)return ret;
    for(int i=0;i<3;i++){
        pixels->plane[i]=s->frame->data[i];
        pixels->stride[i]=s->frame->linesize[i];
    }
    s->acquired=1;
    return 0;
}
API int vkcf_av2_frames_borrow(void *handle,VkcfAv2Borrowed *input){
    Frames *s=handle;
    AVFrame *ref=NULL;
    int ret=AVERROR(EINVAL);
    if(!input||!input->release)return ret;
    if(!s||!s->ready||!s->acquired)goto fail;
    ref=av_frame_alloc();
    if(!ref){ret=AVERROR(ENOMEM);goto fail;}
    ref->width=s->enc->width;
    ref->height=s->enc->height;
    ref->format=s->enc->pix_fmt;
    for(int i=0;i<3;i++){
        const int step=input->pixels.stride[i];
        const int width=(ref->width>>(i!=0))*2;
        const int rows=ref->height>>(i!=0);
        if(!input->tokens[i]||!input->pixels.plane[i]||step<width||(step&1))goto fail;
        ref->linesize[i]=step;
        ref->data[i]=input->pixels.plane[i];
        ref->buf[i]=av_buffer_create(ref->data[i],(size_t)(rows-1)*step+width,input->release,
                                     input->tokens[i],AV_BUFFER_FLAG_READONLY);
        if(!ref->buf[i]){ret=AVERROR(ENOMEM);goto fail;}
        input->tokens[i]=NULL;
    }
    ref->pts=s->sent;
    ref->duration=1;
    TRY(avcodec_send_frame(s->enc,ref));
    s->acquired=0;
    ++s->sent;
    ret=receive(s,0);
fail:
    av_frame_free(&ref);
    for(int i=0;i<3;i++)if(input->tokens[i]){
        input->release(input->tokens[i],input->pixels.plane[i]);
        input->tokens[i]=NULL;
    }
    return ret;
}
API int vkcf_av2_frames_send(void *handle){
    Frames *s=handle;
    if(!s||!s->ready||!s->acquired)return AVERROR(EINVAL);
    s->frame->pts=s->sent;
    s->frame->duration=1;
    int ret=avcodec_send_frame(s->enc,s->frame);
    if(ret<0)return ret;
    s->acquired=0;
    ++s->sent;
    return receive(s,0);
}
