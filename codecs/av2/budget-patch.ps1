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
    if(ppcs->vkcf_level==56 && ppcs->vkcf_map &&
       scs->passes==1 && scs->enable_qp_scaling_flag && !ppcs->qp_on_the_fly &&
       !scs->static_config.use_fixed_qindex_offsets && !scs->static_config.max_bit_rate &&
       !ppcs->is_overlay && !SV1_frame_is_intra_only(ppcs) && !ppcs->sframe_qp_offset &&
       new_qindex>0 && new_qindex<scs->static_config.max_qp_allowed){
        const unsigned cells=ppcs->vkcf_pitch*ppcs->vkcf_h;
        const unsigned tiles=((ppcs->vkcf_pitch+3)/4)*((ppcs->vkcf_h+3)/4);
        if(cells>9*tiles && cells<=ppcs->vkcf_capacity){
            unsigned demand=0;
            if(vkcf_budget_uses_votes(scs->static_config.vkcf_session) && tiles>=9 && cells>10*tiles &&
               (ppcs->vkcf_map[9*tiles+7]&0xfffffff8u)==0xd6000000u)
                demand=ppcs->vkcf_map[9*tiles+8];
            int q=vkcf_budget_picture(scs->static_config.vkcf_session,pcs->picture_number,ppcs->vkcf_map[cells-1],
                ppcs->temporal_layer_index,ppcs->is_ref,scs->static_config.max_qp_allowed-new_qindex,
                new_qindex>scs->static_config.min_qp_allowed?new_qindex-scs->static_config.min_qp_allowed:0,demand);
            if(q)new_qindex=clamp_qindex(scs,new_qindex+q);
        }
    }
    // Calculate chroma qindex
    int32_t chroma_qindex = new_qindex;
'@
# The native TPL wait has already made the whole window's ME maps ready.
# Only the current mini-GOP is updated. Future consumers remain read-only.
Update-Source "$AV2/Source/Lib/Codec/src_ops_process.c" '    pcs->tpl_is_valid = 0;
    init_tpl_buffers(enc_ctx);' @'
    if(vkcf_budget_uses_votes(scs->static_config.vkcf_session)){
        for(uint32_t i=0;i<pcs->tpl_group_size;++i){
            PictureParentControlSet* dst=pcs->tpl_group[i];
            if(dst->ext_mg_id!=pcs->ext_mg_id || !dst->is_ref || dst->vkcf_level!=56 || !dst->vkcf_map)continue;
            const unsigned tiles=((dst->vkcf_pitch+3)/4)*((dst->vkcf_h+3)/4);
            const unsigned cells=dst->vkcf_pitch*dst->vkcf_h;
            if(tiles<9 || cells<=10*tiles || dst->vkcf_capacity<cells ||
               (dst->vkcf_map[9*tiles+7]&0xfffffff8u)!=0xd6000000u)continue;
            unsigned demand=0;
            for(uint32_t j=i+1;j<pcs->tpl_group_size;++j){
                const PictureParentControlSet* src=pcs->tpl_group[j];
                if(src->vkcf_level!=56 || !src->vkcf_map || src->vkcf_pitch!=dst->vkcf_pitch ||
                   src->vkcf_h!=dst->vkcf_h || src->vkcf_capacity<cells)continue;
                const uint32_t* bins=src->vkcf_map+9*tiles;
                if((bins[7]&0xfffffff8u)!=0xd6000000u)continue;
                for(unsigned r=0;r<(bins[7]&7u);r++){
                    if(src->ref_pic_poc_array[r]==dst->picture_number && bins[r]<=cells)
                        demand+=(unsigned)(((uint64_t)bins[r]*256+cells/2)/cells);
                }
            }
            dst->vkcf_map[9*tiles+8]=demand;
        }
    }
    pcs->tpl_is_valid = 0;
    init_tpl_buffers(enc_ctx);
'@
