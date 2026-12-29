param([string]$AV2)
$ErrorActionPreference='Stop'
$r="$AV2/Source/Lib/Codec/rc_crf_cqp.c"
Update-Source $r 'void svt_av2_rc_calc_qindex_crf_cqp(PictureControlSet* pcs, SequenceControlSet* scs) {' @'
#include "vkcf_hooks.h"
void svt_av2_rc_calc_qindex_crf_cqp(PictureControlSet* pcs, SequenceControlSet* scs) {
'@
Update-Source $r '    // Calculate chroma qindex
    int32_t chroma_qindex = new_qindex;' @'
    // GPU allocation for optional one-pass CRF only, before deriving chroma,
    // lambda and segmentation. Preserve externally supplied Q and caps.
    if(ppcs->vkcf_level==56 && ppcs->vkcf_map && ppcs->temporal_layer_index>=3 &&
       scs->passes==1 && scs->enable_qp_scaling_flag && !ppcs->qp_on_the_fly &&
       !scs->static_config.use_fixed_qindex_offsets && !scs->static_config.max_bit_rate &&
       !ppcs->is_overlay && !SV1_frame_is_intra_only(ppcs) && !ppcs->sframe_qp_offset &&
       new_qindex>0 && new_qindex<scs->static_config.max_qp_allowed){
        const unsigned cells=ppcs->vkcf_pitch*ppcs->vkcf_h;
        const unsigned tiles=((ppcs->vkcf_pitch+3)/4)*((ppcs->vkcf_h+3)/4);
        if(cells>9*tiles && cells<=ppcs->vkcf_capacity){
            unsigned q=vkcf_budget_delta(scs->static_config.vkcf_session,ppcs->vkcf_map[cells-1],
                ppcs->temporal_layer_index,ppcs->is_ref,scs->static_config.max_qp_allowed-new_qindex);
            if(q)new_qindex=clamp_qindex(scs,new_qindex+(int)q);
        }
    }
    // Calculate chroma qindex
    int32_t chroma_qindex = new_qindex;
'@
