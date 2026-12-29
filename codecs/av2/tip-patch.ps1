param([string]$AV2)
$ErrorActionPreference='Stop'
$cfg="$AV2/Source/Lib/Codec/md_config_process.c"
$t="$AV2/Source/Lib/Codec/avm_compat/av2/common/tip.c"
Update-Source $cfg 'PictureBufferDesc* source_pic, int one_sided_all);' 'PictureBufferDesc* source_pic, int one_sided_all, void *owner, uint32_t *map, unsigned pitch, unsigned rows, unsigned map_words);'
Update-Source $cfg 'svt_av2_tip_source_pic(pcs), scs->tip_ctrls.one_sided_all);' 'svt_av2_tip_source_pic(pcs), scs->tip_ctrls.one_sided_all, vkcf_pipeline_owner,
            pcs->ppcs->vkcf_level==56 && pcs->ppcs->vkcf_map &&
            3*pcs->ppcs->vkcf_pitch*pcs->ppcs->vkcf_h+1<=pcs->ppcs->vkcf_capacity ?
            pcs->ppcs->vkcf_map+2*pcs->ppcs->vkcf_pitch*pcs->ppcs->vkcf_h : NULL,
            pcs->ppcs->vkcf_pitch, pcs->ppcs->vkcf_h,
            pcs->ppcs->vkcf_capacity >= 2*pcs->ppcs->vkcf_pitch*pcs->ppcs->vkcf_h ?
            pcs->ppcs->vkcf_capacity-2*pcs->ppcs->vkcf_pitch*pcs->ppcs->vkcf_h : 0);'
Update-Source $t 'void av2_enc_setup_tip_frame(AV2_COMMON *const cm,
                             PictureBufferDesc *source_pic, int one_sided_all) {' @'
#include "vkcf_hooks.h"
// Sample the unmodified motion field. If TIP is rejected, the normal AV2
// fallback must still see the original vectors and reference distances.
static int vkcf_skip_tip(AV2_COMMON *cm, PictureBufferDesc *src, void *owner, uint32_t *map, unsigned pitch, unsigned rows, unsigned map_words) {
  // A separate ablation, counted independently of all shader activity.
  if (vkcf_tip_bypass(owner)) return 1;
  if (!vkcf_tip_enabled(owner) || !src || !src->y_buffer ||
      cm->seq_params.bit_depth != AVM_BITS_10 || TMVP_MI_SZ_LOG2 != 3 ||
      cm->tmvp_sample_step != 1 || !cm->tpl_mvs_rows) return 0;
  const int w = cm->mi_params.mi_cols << MI_SIZE_LOG2;
  const int h = cm->mi_params.mi_rows << MI_SIZE_LOG2;
  if (w <= 0 || h <= 0 || ((w | h) & 7) || w > 4096 || h > 2160 ||
      w > src->width || h > src->height) return 0;
  tip_config_tip_parameter(cm);
  const TIP *tip = &cm->tip_ref;
  const YV12_BUFFER_CONFIG *a = &tip->ref_frame_buffer[0]->buf;
  const YV12_BUFFER_CONFIG *b = &tip->ref_frame_buffer[1]->buf;
  if (a->crop_widths[0] != w || b->crop_widths[0] != w ||
      a->crop_heights[0] != h || b->crop_heights[0] != h) return 0;
  uint32_t *vectors = NULL;
  SVT_CALLOC_NO_CHECK(vectors, (size_t)w * h / 32, sizeof(*vectors));
  if (!vectors) return 0;
  for (int y = 0; y < h / 8; ++y) {
    for (int x = 0; x < w / 8; ++x) {
      const TPL_MV_REF *cell = cm->tpl_mvs_rows[y]+x;
      if (cell->mfmv0.as_int == INVALID_MV || !cell->mfmv0.as_int) continue;
      MV scaled;
      get_mv_projection_clamp(&scaled, cell->mfmv0.as_mv, tip->ref_frames_offset,
                              cell->ref_frame_offset, -REFMVS_LIMIT, REFMVS_LIMIT);
      for (int j=0;j<2;j++) {
        MV v;
        tip_get_mv_projection(&v, scaled, tip->ref_frames_offset_sf[j]);
        vectors[2*(y*(w/8)+x)+j] = (uint16_t)v.col | ((uint32_t)(uint16_t)v.row << 16);
      }
    }
  }
  const int skip = vkcf_tip_extended(owner,w,h,(const uint16_t*)src->y_buffer,src->y_stride,
                                 a->y_buffer,a->y_stride,b->y_buffer,b->y_stride,vectors,
                                 cm->has_both_sides_refs != 0, map, pitch, rows, map_words);
  SVT_FREE(vectors);
  return skip;
}

void av2_enc_setup_tip_frame(AV2_COMMON *const cm,
                             PictureBufferDesc *source_pic, int one_sided_all, void *owner, uint32_t *map, unsigned pitch, unsigned rows, unsigned map_words) {
'@
Update-Source $t '      av2_enc_setup_tip_motion_field(cm);' @'
      enc_decide_tip_mode(cm);
      if (cm->features.tip_frame_mode && vkcf_skip_tip(cm, source_pic, owner, map, pitch, rows, map_words)) {
        cm->features.tip_frame_mode = TIP_FRAME_DISABLED;
        cm->features.allow_tip_hole_fill = 0;
        cm->features.use_optflow_tip = 0;
      }
      av2_setup_tip_motion_field(cm);
'@
