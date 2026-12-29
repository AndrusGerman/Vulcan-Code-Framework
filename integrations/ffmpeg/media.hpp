#pragma once
#include "profile.hpp"
#include "direct.hpp"
#include "../../core/channel.hpp"
#include <emmintrin.h>
#include <vvenc/vvenc.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <map>
#include <iomanip>
extern "C" {
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
#include <libavcodec/avcodec.h>
#include <libavutil/mastering_display_metadata.h>
#include <libavutil/sha.h>
#include <libavutil/hwcontext.h>
}
using json=nlohmann::json;
using namespace std;
namespace fs=std::filesystem;
using trace::Clock;
using trace::elapsed;
inline void require(bool ok,const string& why){if(!ok)throw runtime_error(why);}
inline void check(int rc,const char* what){
    char msg[256]{};
    if(rc<0){av_strerror(rc,msg,sizeof(msg));throw runtime_error(string(what)+": "+msg);}
}
struct Options{
    vkcf::Port* port=nullptr;
    fs::path src,dst;
    string mode="comparar",preset="faster";
    int threads=16,kbps=4700,repeat=1,qp=30;
    double start=0,seconds=4;
    unsigned pyramid=0;
    bool narrow=false;
    unsigned stripes=0,subpel=0,frac=0,dmvr=0,transform=0,sao=0;
    unsigned transform16=0,transform32=0;
    unsigned alf=0,offset=0;
    int segments=1;
    bool fragment=false;
    bool refresh=false,noCache=false;
    fs::path app;
    bool dynamicMode=false,classic=false;
    bool resident=false;
    bool filterAudit=false,fuse=false;
    bool planner=false,energy=false,scenes=false,fieldME=false,fieldFast=false,fieldAudit=false;
    bool dense=false,frameCache=false,inter=false,fastRaster=false,pipeline=false,serialControl=false;
    bool directVk=false,vkdecode=false,nvdec=false,profile=true,bitrate=false;
    bool hierarchy=false,tz=false,audit=false;
    bool tuneRTX=false;
    int perPicture=0;
    int frameLimit=0;
    int buffers=3,batch=16;
    int slots=1;
    bool direct=false,batched=false,continuous=false;
    unsigned pictureQuota=0,stagesMask=15;
    unsigned cache13=0;
    bool multi=false,autonomous=false,sync15=false,pool16=false,stress16=false,rapid16=false,sprint16=false;
    bool rd28=false,rd29=false,rd30=false,meter30=false;
    unsigned lotes173=0,policy26=0;
    int balance17=0;bool audit17=false,rd18=false,rd19=false,quick19=false,check19=false,compact25=false,deep25=false,overlap24=false,mctf23=false,audit23=false,rd22=false,rd21=false,rd20=false,fixed20=false;int strength20=2;
    bool persistent12=false,verify12=false;
    bool limits=false,meter=false,checkLimits=false;
    bool adaptive9=false,regional10=false,regionalCpu=false,study=false,retainVk=false;
    int tzMin=512,tzLimit=4096;
};
struct Input{
    AVFormatContext* f=nullptr;
    AVStream* v=nullptr;
    AVRational fps{};
    int64_t origin=0;
    explicit Input(const fs::path& name,const vkcf_frame_config* frame=nullptr){
        if(frame){
            f=avformat_alloc_context();require(f!=nullptr,"Frame format");
            v=avformat_new_stream(f,nullptr);
            if(!v){avformat_free_context(f);f=nullptr;throw runtime_error("Frame stream");}
            v->codecpar->width=frame->width;v->codecpar->height=frame->height;
            fps={int(frame->fps_num),int(frame->fps_den)};
            return;
        }
        check(avformat_open_input(&f,name.u8string().c_str(),nullptr,nullptr),"Abrir");
        check(avformat_find_stream_info(f,nullptr),"Pistas");
        int i=av_find_best_stream(f,AVMEDIA_TYPE_VIDEO,-1,-1,nullptr,0);
        check(i,"Video");v=f->streams[i];
        fps=av_guess_frame_rate(f,v,nullptr);
        require(fps.num>0&&fps.den>0,"Falta frecuencia de video");
        origin=v->start_time==AV_NOPTS_VALUE?0:v->start_time;
    }
    void seek(double seconds){
        if(seconds>0)check(av_seek_frame(f,v->index,origin+int64_t(seconds/av_q2d(v->time_base)),AVSEEK_FLAG_BACKWARD),"Posicion");
    }
    ~Input(){avformat_close_input(&f);}
    Input(const Input&)=delete;
};
struct Packet{
    AVPacket* p=av_packet_alloc();
    ~Packet(){av_packet_free(&p);}
};
struct Decoder{
    Input in;
    AVCodecContext* ctx=nullptr;
    AVFrame* frame=av_frame_alloc();
    Packet packet;
    SwsContext* sws=nullptr;
    bool videoVk=false;
    std::unique_ptr<vkcf::Direct> vkInput;
    int directFrames=0;
    bool fastInput=false;
    int packedFrames=0;
    bool drain=false;
    double first=-1,decodeMs=0,convertMs=0;
    int n=0;double start;
    explicit Decoder(const Options& opt):in(opt.src,opt.port?&opt.port->channel->config:nullptr),start(opt.start){
        if(opt.port)return;
        auto cp=in.v->codecpar;
        auto id=cp->codec_id;
        const AVCodec* codec=nullptr;
        if(opt.nvdec){
            string name=string(avcodec_get_name(id))+"_cuvid";
            codec=avcodec_find_decoder_by_name(name.c_str());
        }else if(opt.vkdecode){
            videoVk=true;
            if(opt.directVk)vkInput=std::make_unique<vkcf::Direct>();
            codec=avcodec_find_decoder_by_name(avcodec_get_name(id));
        }else codec=avcodec_find_decoder(id);
        require(codec,"Decodificador no disponible");
        ctx=avcodec_alloc_context3(codec);
        check(avcodec_parameters_to_context(ctx,cp),"Parametros");
        ctx->pkt_timebase=in.v->time_base;
        ctx->thread_count=videoVk?1:6;
        if(videoVk){
            check(av_hwdevice_ctx_create(&ctx->hw_device_ctx,AV_HWDEVICE_TYPE_VULKAN,"NVIDIA",nullptr,0),"Vulkan Video");
            ctx->get_format=[](AVCodecContext*,const AVPixelFormat* f){
                for(;*f!=AV_PIX_FMT_NONE;++f)if(*f==AV_PIX_FMT_VULKAN)return *f;
                return AV_PIX_FMT_NONE;
            };
        }
        check(avcodec_open2(ctx,codec,nullptr),"Decodificador");
        in.seek(start);
    }
    bool next(vvencYUVBuffer* yuv,AVFrame** borrowed=nullptr){
        if(borrowed)*borrowed=nullptr;
        auto t=Clock::now();
        for(;;){
            int rc=avcodec_receive_frame(ctx,frame);
            if(rc==AVERROR_EOF){decodeMs+=elapsed(t);return false;}
            if(rc==AVERROR(EAGAIN)){
                require(!drain,"Decodificador bloqueado");
                int r;
                do{av_packet_unref(packet.p);r=av_read_frame(in.f,packet.p);}
                while(r>=0&&packet.p->stream_index!=in.v->index);
                if(r==AVERROR_EOF)drain=true;else check(r,"Lectura");
                check(avcodec_send_packet(ctx,drain?nullptr:packet.p),"Paquete de video");
                continue;
            }
            check(rc,"Decodificar");
            auto pts=frame->best_effort_timestamp;
            require(pts!=AV_NOPTS_VALUE,"Fotograma sin tiempo");
            double sec=(pts-in.origin)*av_q2d(in.v->time_base);
            if(sec+0.00051<start)continue;
            if(first<0)first=sec;
            require(abs(sec-first-n/av_q2d(in.fps))<0.0025,"La entrada requiere frecuencia constante");
            break;
        }
        decodeMs+=elapsed(t);t=Clock::now();
        if(videoVk){
            require(frame->format==AV_PIX_FMT_VULKAN,"No se activo Vulkan Video");
            if(vkInput){
                require(frame->width==in.v->codecpar->width&&frame->height==in.v->codecpar->height,"Resolucion variable");
                uint8_t* planes[3];int pitch[3];
                for(int i=0;i<3;i++){planes[i]=(uint8_t*)yuv->planes[i].ptr;pitch[i]=2*yuv->planes[i].stride;}
                if(vkInput->unpack(frame,planes,pitch)){
                    ++directFrames;
                    av_frame_unref(frame);
                    yuv->sequenceNumber=n;yuv->cts=n++;yuv->ctsValid=true;
                    convertMs+=elapsed(t);return true;
                }
            }
            AVFrame* host=av_frame_alloc();
            require(host!=nullptr,"Descarga Vulkan");
            int rc=av_hwframe_transfer_data(host,frame,0);
            if(rc<0){av_frame_free(&host);check(rc,"Descargar Vulkan");}
            av_frame_free(&frame);frame=host;
        }
        int w=frame->width,h=frame->height;
        require(w==in.v->codecpar->width&&h==in.v->codecpar->height,"Resolucion variable");
        if(borrowed&&frame->format==AV_PIX_FMT_YUV420P10LE){
            bool ok=true;
            for(int i=0;i<3;i++){
                auto b=av_frame_get_plane_buffer(frame,i);
                int step=frame->linesize[i],width=2*yuv->planes[i].width;
                auto offset=uintptr_t(frame->data[i])-uintptr_t(b?b->data:nullptr);
                if(!b||step<width||(step&1)||offset>b->size||
                   size_t(yuv->planes[i].height-1)*step+width>b->size-offset){ok=false;break;}
            }
            if(ok){
                // Valid until next receive. The encoder holder takes its own
                // references before returning control to the decoder.
                *borrowed=frame;
                yuv->sequenceNumber=n;yuv->cts=n++;yuv->ctsValid=true;
                convertMs+=elapsed(t);
                return true;
            }
        }
        uint8_t* dst[4]{};int lines[4]{};
        for(int i=0;i<3;i++){dst[i]=(uint8_t*)yuv->planes[i].ptr;lines[i]=yuv->planes[i].stride*2;}
        if(fastInput && (frame->format==AV_PIX_FMT_P010LE||frame->format==AV_PIX_FMT_P016LE)
           && in.v->codecpar->format==AV_PIX_FMT_YUV420P10LE){
            // NVDEC stores ten significant bits in the high part of each word.
            ++packedFrames;
            for(int y=0;y<h;++y){
                auto* p=(const uint16_t*)(frame->data[0]+y*frame->linesize[0]);
                auto* q=(int16_t*)(dst[0]+y*lines[0]);
                int x=0;
                for(;x+8<=w;x+=8)
                    _mm_storeu_si128((__m128i*)(q+x),_mm_srli_epi16(_mm_loadu_si128((const __m128i*)(p+x)),6));
                for(;x<w;x++)q[x]=p[x]>>6;
            }
            for(int y=0;y<h/2;++y){
                auto* p=(const uint16_t*)(frame->data[1]+y*frame->linesize[1]);
                auto* u=(int16_t*)(dst[1]+y*lines[1]);
                auto* v=(int16_t*)(dst[2]+y*lines[2]);
                int x=0;
                for(;x+16<=w;x+=16){
                    auto a=_mm_srli_epi16(_mm_loadu_si128((const __m128i*)(p+x)),6);
                    auto b=_mm_srli_epi16(_mm_loadu_si128((const __m128i*)(p+x+8)),6);
                    auto mask=_mm_set1_epi32(1023);
                    _mm_storeu_si128((__m128i*)(u+x/2),_mm_packs_epi32(_mm_and_si128(a,mask),_mm_and_si128(b,mask)));
                    _mm_storeu_si128((__m128i*)(v+x/2),_mm_packs_epi32(_mm_srli_epi32(a,16),_mm_srli_epi32(b,16)));
                }
                for(;x<w;x+=2){u[x/2]=p[x]>>6;v[x/2]=p[x+1]>>6;}
            }
        }else if(frame->format==AV_PIX_FMT_YUV420P10LE){
            for(int i=0;i<3;i++)for(int y=0;y<yuv->planes[i].height;y++)
                memcpy(dst[i]+y*lines[i],frame->data[i]+y*frame->linesize[i],yuv->planes[i].width*2);
        }else{
            sws=sws_getCachedContext(sws,w,h,(AVPixelFormat)frame->format,w,h,AV_PIX_FMT_YUV420P10LE,SWS_POINT,nullptr,nullptr,nullptr);
            require(sws&&sws_scale(sws,frame->data,frame->linesize,0,h,dst,lines)==h,"Conversion YUV");
        }
        av_frame_unref(frame);
        yuv->sequenceNumber=n;yuv->cts=n++;yuv->ctsValid=true;
        convertMs+=elapsed(t);
        return true;
    }
    ~Decoder(){sws_freeContext(sws);av_frame_free(&frame);avcodec_free_context(&ctx);}
};
struct Unit{int bytes;int64_t pts,dts;bool key;};
struct Output{
    AVFormatContext* f=nullptr;
    explicit Output(const fs::path& name){
        check(avformat_alloc_output_context2(&f,nullptr,"matroska",name.u8string().c_str()),"MKV");
        f->avoid_negative_ts=AVFMT_AVOID_NEG_TS_DISABLED;
        check(avio_open(&f->pb,name.u8string().c_str(),AVIO_FLAG_WRITE),"Crear MKV");
    }
    ~Output(){if(f){avio_closep(&f->pb);avformat_free_context(f);}}
};
struct Encoded{
    fs::path raw;
    vector<Unit> units;
    vector<uint8_t> headers;
    double first=0;
    string hash;
    json report;
};
inline bool side(AVMediaType t){return t==AVMEDIA_TYPE_AUDIO||t==AVMEDIA_TYPE_SUBTITLE;}
inline int mux(const Options& opt,const Encoded& enc,const fs::path& path){
    Input src(opt.src);Output dest(path);
    AVStream* v=avformat_new_stream(dest.f,nullptr);
    auto* cp=v->codecpar;auto* ref=src.v->codecpar;
    cp->codec_id=AV_CODEC_ID_VVC;cp->codec_type=AVMEDIA_TYPE_VIDEO;
    cp->width=ref->width;cp->height=ref->height;cp->format=AV_PIX_FMT_YUV420P10LE;
    cp->color_range=ref->color_range;cp->color_primaries=ref->color_primaries;
    cp->color_trc=ref->color_trc;cp->color_space=ref->color_space;
    cp->sample_aspect_ratio=ref->sample_aspect_ratio;
    for(int i=0;i<ref->nb_coded_side_data;i++){
        auto& sd=ref->coded_side_data[i];
        if(sd.type==AV_PKT_DATA_MASTERING_DISPLAY_METADATA||sd.type==AV_PKT_DATA_CONTENT_LIGHT_LEVEL){
            auto* d=av_packet_side_data_new(&cp->coded_side_data,&cp->nb_coded_side_data,sd.type,sd.size,0);
            require(d,"HDR");memcpy(d->data,sd.data,sd.size);
        }
    }
    cp->extradata_size=int(enc.headers.size());
    cp->extradata=(uint8_t*)av_mallocz(enc.headers.size()+AV_INPUT_BUFFER_PADDING_SIZE);
    memcpy(cp->extradata,enc.headers.data(),enc.headers.size());
    AVRational tb=av_inv_q(src.fps);
    v->time_base=tb;v->avg_frame_rate=src.fps;v->disposition=AV_DISPOSITION_DEFAULT;
    vector<AVStream*> mapping(src.f->nb_streams,nullptr);
    for(unsigned i=0;i<src.f->nb_streams;i++){
        auto* s=src.f->streams[i];
        if(!side(s->codecpar->codec_type))continue;
        require(s->codecpar->codec_id!=AV_CODEC_ID_MOV_TEXT,"Convierte mov_text a SRT primero");
        auto* out=mapping[i]=avformat_new_stream(dest.f,nullptr);
        check(avcodec_parameters_copy(out->codecpar,s->codecpar),"Pista");
        out->codecpar->codec_tag=0;out->time_base=s->time_base;out->disposition=s->disposition;
        for(const char* key:{"title","language"}){
            auto item=av_dict_get(s->metadata,key,nullptr,0);
            if(item)av_dict_set(&out->metadata,key,item->value,0);
        }
    }
    check(avformat_write_header(dest.f,nullptr),"Cabecera MKV");
    double base=enc.first+src.origin*av_q2d(src.v->time_base),end=base+enc.units.size()*av_q2d(tb);
    src.seek(max(0.0,enc.first-3));
    ifstream bitstream(enc.raw,ios::binary);
    Packet a,b;
    size_t idx=0;
    auto pump=[&](double until){
        while(idx<enc.units.size()){
            auto u=enc.units[idx];
            if(u.dts*av_q2d(tb)>until)break;
            check(av_new_packet(b.p,u.bytes),"Memoria");
            require(bool(bitstream.read((char*)b.p->data,u.bytes)),"Video incompleto");
            b.p->stream_index=v->index;b.p->pts=u.pts;b.p->dts=u.dts;b.p->duration=1;
            if(u.key)b.p->flags|=AV_PKT_FLAG_KEY;
            av_packet_rescale_ts(b.p,tb,v->time_base);
            check(av_interleaved_write_frame(dest.f,b.p),"Escribir video");
            ++idx;
        }
    };
    for(;;){
        av_packet_unref(a.p);int rc=av_read_frame(src.f,a.p);
        if(rc==AVERROR_EOF)break;
        check(rc,"Leer pistas");
        auto* in=src.f->streams[a.p->stream_index];auto* out=mapping[a.p->stream_index];
        if(a.p->pts==AV_NOPTS_VALUE)continue;
        double scale=av_q2d(in->time_base),time=a.p->pts*scale;
        if(in==src.v&&time>end+2)break;
        if(!out||time>=end)continue;
        bool sub=in->codecpar->codec_type==AVMEDIA_TYPE_SUBTITLE;
        if(time<base&&(!sub||time+a.p->duration*scale<=base))continue;
        pump(time-base);
        int64_t off=llround(base/scale);
        a.p->pts-=off;
        if(sub&&a.p->pts<0){a.p->duration+=a.p->pts;a.p->pts=0;}
        if(sub)a.p->duration=min<int64_t>(a.p->duration,llround((end-base)/scale)-a.p->pts);
        a.p->dts=a.p->pts;a.p->pos=-1;
        a.p->stream_index=out->index;
        av_packet_rescale_ts(a.p,in->time_base,out->time_base);
        check(av_interleaved_write_frame(dest.f,a.p),"Escribir pistas");
    }
    pump(1e20);check(av_write_trailer(dest.f),"Finalizar MKV");
    return int(dest.f->nb_streams);
}

