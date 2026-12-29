param([string]$AV2)
$ErrorActionPreference='Stop'
$codec="$AV2/Source/Lib/Codec"
$dlf="$codec/deblocking_filter.c"
$lr="$codec/enc_rest.c"
# With pick_from_q the selector reads only frame parameters. Only the
# pristine backup is consumed by the final filter. Do not alias buffers.
Update-Source $dlf 'void svt_aom_dlf_build_shadows(SequenceControlSet* scs, PictureControlSet* pcs) {' @'
#include "vkcf_hooks.h"
void svt_aom_dlf_build_shadows(SequenceControlSet* scs, PictureControlSet* pcs) {
    void *const owner = scs->static_config.vkcf_session;
    const int vkcf_simple = pcs->ppcs->dlf_ctrls.pick_from_q && vkcf_planes_enabled(owner);
'@
Update-Source $dlf '        SVT_CALLOC_NO_CHECK(pcs->dlf_shadow_recon[pli], 1, sz);' @'
        if (vkcf_simple) {
            pcs->dlf_shadow_recon[pli] = NULL;
            pcs->dlf_shadow_src[pli] = NULL;
            SVT_CALLOC_NO_CHECK(pcs->dlf_shadow_bak[pli], 1, sz);
            dlf_load_plane(pcs->dlf_shadow_bak[pli], stride, height, recon_pic, pli, is_16bit);
            const uint64_t width = (uint64_t)AOMMIN(stride, recon_pic->stride[pli]) +
                                   (uint64_t)AOMMIN(stride, input_pic->stride[pli]);
            vkcf_planes_saved(owner,0,2*sz,2*width*height);
            continue;
        }
        SVT_CALLOC_NO_CHECK(pcs->dlf_shadow_recon[pli], 1, sz);
'@
# LR needs all planes. GDF alone touches only Y. With neither tool active
# the GDF entry point still resets gdf_mode on a recycled picture.
Update-Source $lr 'void svt_aom_lr_build_shadows(SequenceControlSet* scs, PictureControlSet* pcs) {' @'
#include "vkcf_hooks.h"
void svt_aom_lr_build_shadows(SequenceControlSet* scs, PictureControlSet* pcs) {
    void *const owner = scs->static_config.vkcf_session;
    const int vkcf_simple = !pcs->ppcs->enable_restoration && vkcf_planes_enabled(owner);
'@
Update-Source $lr '        SVT_CALLOC_NO_CHECK(pcs->lr_shadow_recon[pli], 1, sz);' @'
        if (vkcf_simple && (pli != 0 || !ppcs->gdf_ctrls.enabled)) {
            pcs->lr_shadow_recon[pli] = NULL;
            pcs->lr_shadow_src[pli] = NULL;
            const uint64_t width = (uint64_t)AOMMIN(stride, recon_pic->stride[pli]) +
                                   (uint64_t)AOMMIN(stride, input_pic->stride[pli]);
            vkcf_planes_saved(owner,1,2*sz,2*width*height);
            continue;
        }
        SVT_CALLOC_NO_CHECK(pcs->lr_shadow_recon[pli], 1, sz);
'@
foreach($item in @(@($dlf,'dlf'),@($lr,'lr'))){
    foreach($kind in 'src','recon'){
        $pointer="pcs->$($item[1])_shadow_${kind}[pli]"
        Update-Source $item[0] "        SVT_FREE($pointer);" "        if ($pointer) { SVT_FREE($pointer); }"
    }
}
