/* FFmpeg n9.0 adapter for VKCF. SPDX-License-Identifier: LGPL-2.1-or-later */
#include "libavutil/opt.h"
#include "libavutil/mem.h"
#include "avcodec.h"
#include "codec_internal.h"
#include "encode.h"
#include <vkcf/frames.h>

typedef struct VKCFContext {
    const AVClass *class;
    vkcf_session *session;
    int qp, vulkan, threads, ended;
    int64_t frames, first_pts;
    AVRational tick;
} VKCFContext;

static int vkcf_init(AVCodecContext *av)
{
    VKCFContext *s = av->priv_data;
    vkcf_packet headers;
    AVRational fps = av->framerate;
    if (fps.num <= 0 || fps.den <= 0)
        fps = av_inv_q(av->time_base);
    s->tick = av_inv_q(fps);
    if (av->color_trc != AVCOL_TRC_UNSPECIFIED && av->color_trc != AVCOL_TRC_BT709) {
        av_log(av, AV_LOG_ERROR, "Use the VKCF file encoder for HDR metadata.\n");
        return AVERROR(ENOSYS);
    }
    vkcf_frame_config cfg = {sizeof(cfg), av->width, av->height, fps.num, fps.den,
                             s->qp, s->threads, s->vulkan};
    if (vkcf_frames_open(&cfg, &s->session, &headers)) {
        av_log(av, AV_LOG_ERROR, "VKCF worker failed to start. Check dimensions, rate and runtime files.\n");
        return AVERROR_EXTERNAL;
    }
    if (av->flags & AV_CODEC_FLAG_GLOBAL_HEADER) {
        av->extradata = av_mallocz(headers.bytes + AV_INPUT_BUFFER_PADDING_SIZE);
        if (!av->extradata)
            return AVERROR(ENOMEM);
        av->extradata_size = headers.bytes;
        memcpy(av->extradata, headers.data, headers.bytes);
    }
    av_log(av, AV_LOG_INFO, "VKCF %s | %d threads | QP %d | planar 10-bit\n",
           s->vulkan ? "Vulkan RD30" : "CPU SIMD", s->threads, s->qp);
    return 0;
}

static int vkcf_encode(AVCodecContext *av, AVPacket *pkt, const AVFrame *frame, int *got)
{
    VKCFContext *s = av->priv_data;
    vkcf_packet out;
    vkcf_picture in;
    int rc;
    *got = 0;
    if (s->ended || (!frame && !s->frames))
        return 0;
    if (frame) {
        if (!s->frames)
            s->first_pts = frame->pts == AV_NOPTS_VALUE ? 0 : frame->pts;
        if (frame->pts != AV_NOPTS_VALUE &&
            frame->pts != s->first_pts + av_rescale_q(s->frames, s->tick, av->time_base)) {
            av_log(av, AV_LOG_ERROR, "VKCF needs a constant frame rate. Use the fps filter.\n");
            return AVERROR(EINVAL);
        }
        for (int k=0; k<3; ++k) {
            in.plane[k] = frame->data[k];
            in.stride[k] = frame->linesize[k];
        }
        ++s->frames;
    }
    rc = vkcf_frames_step(s->session, frame ? &in : NULL, &out);
    if (rc)
        return AVERROR_EXTERNAL;
    s->ended = out.done;
    if (!out.bytes)
        return 0;
    rc = ff_get_encode_buffer(av, pkt, out.bytes, 0);
    if (rc < 0)
        return rc;
    memcpy(pkt->data, out.data, out.bytes);
    pkt->pts = s->first_pts + av_rescale_q(out.pts, s->tick, av->time_base);
    pkt->dts = s->first_pts + av_rescale_q(out.dts, s->tick, av->time_base);
    pkt->duration = av_rescale_q(1, s->tick, av->time_base);
    if (out.key)
        pkt->flags |= AV_PKT_FLAG_KEY;
    *got = 1;
    return 0;
}

static int vkcf_close(AVCodecContext *av)
{
    VKCFContext *s = av->priv_data;
    vkcf_frames_close(s->session);
    s->session = NULL;
    return 0;
}

#define OFFSET(x) offsetof(VKCFContext, x)
#define VE (AV_OPT_FLAG_VIDEO_PARAM | AV_OPT_FLAG_ENCODING_PARAM)
static const AVOption vkcf_options[] = {
    { "vkcf_qp", "VVC quantization parameter", OFFSET(qp), AV_OPT_TYPE_INT, {.i64=30}, 0, 63, VE },
    { "vkcf_threads", "VVenC threads", OFFSET(threads), AV_OPT_TYPE_INT, {.i64=8}, 1, 64, VE },
    { "vkcf_gpu", "Select Vulkan RD30 (0 selects CPU SIMD)", OFFSET(vulkan), AV_OPT_TYPE_BOOL, {.i64=1}, 0, 1, VE },
    { NULL }
};
static const AVClass vkcf_class = {
    .class_name = "libvkcf_vvc", .item_name = av_default_item_name,
    .option = vkcf_options, .version = LIBAVUTIL_VERSION_INT
};
const FFCodec ff_libvkcf_vvc_encoder = {
    .p.name = "libvkcf_vvc",
    CODEC_LONG_NAME("Vulcan Code Framework VVC (Vulkan RD30 / CPU SIMD)"),
    .p.type = AVMEDIA_TYPE_VIDEO,
    .p.id = AV_CODEC_ID_VVC,
    .p.capabilities = AV_CODEC_CAP_DR1 | AV_CODEC_CAP_DELAY | AV_CODEC_CAP_OTHER_THREADS,
    .p.priv_class = &vkcf_class,
    .p.wrapper_name = "vkcf",
    .priv_data_size = sizeof(VKCFContext),
    CODEC_PIXFMTS(AV_PIX_FMT_YUV420P10LE),
    .init = vkcf_init,
    FF_CODEC_ENCODE_CB(vkcf_encode),
    .close = vkcf_close,
    .caps_internal = FF_CODEC_CAP_INIT_CLEANUP | FF_CODEC_CAP_AUTO_THREADS
};
