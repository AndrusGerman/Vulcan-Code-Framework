# Called in the FFmpeg source directory after installing vkcf_me.
$f='libavcodec/libsvtav2.c'
Update-Source $f '    char *vkcf_report;' @'
    char *vkcf_report;
    uint8_t *vkcf_mdcv;
    int vkcf_mdcv_size;
    uint8_t *vkcf_cll;
    int vkcf_cll_size;
    int vkcf_pq_started;
    int vkcf_pq;
'@
Update-Source $f 'static const AVOption options[] = {' @'
static const AVOption options[] = {
    { "vkcf_pq", "Signal progressive 10-bit limited-range BT.2020 PQ", OFFSET(vkcf_pq), AV_OPT_TYPE_BOOL, { .i64 = 0 }, 0, 1, VE },
    { "vkcf_mdcv", "AV2 mastering display payload, 24 bytes in hex", OFFSET(vkcf_mdcv), AV_OPT_TYPE_BINARY, { 0 }, 0, 0, VE },
    { "vkcf_cll", "AV2 content light level payload, 4 bytes in hex", OFFSET(vkcf_cll), AV_OPT_TYPE_BINARY, { 0 }, 0, 0, VE },
'@
Update-Source $f 'static int svt_receive_packet(AVCodecContext *avctx, AVPacket *pkt)' @'
/* SVT 0.1 omits color description. Insert CI immediately after the sequence
 * header, before prefix metadata and key picture. Single-layer AV2 only.
 * Each OBU length includes its header, excluding the length field itself. */
static int vkcf_signal_pq(AVCodecContext *avctx, AVPacket *pkt) {
    SvtContext *s = avctx->priv_data;
    int pos = 0, after_sequence = -1, ret;
    uint8_t extra[7+29+9] = {
        6, 24<<2, 0x60, 0x01, 0x22, 0x01, 0x24
    }; /* progressive, explicit CICP 9/16/9, limited range, no extension */
    int len = 7;
    if ((!s->vkcf_pq && (avctx->color_primaries != AVCOL_PRI_BT2020 ||
        avctx->colorspace != AVCOL_SPC_BT2020_NCL ||
        avctx->color_range != AVCOL_RANGE_MPEG)) ||
        (s->vkcf_mdcv_size && s->vkcf_mdcv_size != 24) ||
        (s->vkcf_cll_size && s->vkcf_cll_size != 4)) return AVERROR(EINVAL);
    while (pos < pkt->size) {
        unsigned size = 0, shift = 0;
        uint8_t b, type;
        do {
            if (pos >= pkt->size || shift > 28) return AVERROR_INVALIDDATA;
            b = pkt->data[pos++];
            if (shift == 28 && (b & 0xf8)) return AVERROR_INVALIDDATA;
            size |= (unsigned)(b & 127) << shift;
            shift += 7;
        } while (b & 128);
        if (!size || size > (unsigned)(pkt->size - pos)) return AVERROR_INVALIDDATA;
        type = (pkt->data[pos] >> 2) & 31;
        if (type == 1) {
            if (after_sequence >= 0 || (pkt->data[pos] & 0x80)) return AVERROR_INVALIDDATA;
            after_sequence = pos + size;
        } else if (type == 24) {
            return AVERROR_INVALIDDATA; /* Do not duplicate existing CI. */
        } else if (type == 4) {
            break;
        }
        pos += size;
    }
    if (after_sequence < 0 && s->vkcf_pq_started) return 0;
    if (after_sequence < 0 || pos >= pkt->size) return AVERROR_INVALIDDATA;
    s->vkcf_pq_started = 1;
    pkt->flags |= AV_PKT_FLAG_KEY;
    for (int i=0; i<2; ++i) {
        int n = i ? s->vkcf_cll_size : s->vkcf_mdcv_size;
        if (!n) continue;
        extra[len++] = n + 4;
        extra[len++] = 8<<2;
        extra[len++] = 2<<4; /* prefix, current layer, persists across sequence */
        extra[len++] = i ? 1 : 2;
        memcpy(extra + len, i ? s->vkcf_cll : s->vkcf_mdcv, n);
        len += n;
        extra[len++] = 0x80;
    }
    ret = av_grow_packet(pkt,len);
    if (ret < 0) return ret;
    memmove(pkt->data+after_sequence+len,pkt->data+after_sequence,pkt->size-len-after_sequence);
    memcpy(pkt->data+after_sequence,extra,len);
    return 0;
}

static int svt_receive_packet(AVCodecContext *avctx, AVPacket *pkt)
'@
Update-Source $f '    svt_av2_enc_release_out_buffer(&headerPtr);

    return 0;' @'
    svt_av2_enc_release_out_buffer(&headerPtr);
    if (svt_enc->vkcf_pq || avctx->color_trc == AVCOL_TRC_SMPTE2084)
        return vkcf_signal_pq(avctx,pkt);
    return 0;
'@
