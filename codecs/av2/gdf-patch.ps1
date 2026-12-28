param([string]$AV2)
$ErrorActionPreference="Stop"
$f="$AV2/Source/Lib/Codec"
$g="$f/avm_compat/av2/common/gdf"
$signature='void gdf_optimizer(const YV12_BUFFER_CONFIG* src, AV2_COMMON* cm, int prune_qp_cands)'
foreach($file in "$g.h","$g.c"){
    Update-Source $file $signature 'void gdf_optimizer(const YV12_BUFFER_CONFIG* src, AV2_COMMON* cm, int prune_qp_cands, void *vkcf_session)'
}
Update-Source "$f/enc_gdf.c" 'gdf_optimizer(&gdf_src, av2cm, pcs->ppcs->gdf_ctrls.prune_qp_cands);' 'gdf_optimizer(&gdf_src, av2cm, pcs->ppcs->gdf_ctrls.prune_qp_cands, scs->static_config.vkcf_session);'
Update-Source "$g.c" '#include "av2/common/gdf_block.h"' @'
#include "av2/common/gdf_block.h"
#include "vkcf_hooks.h"
'@
Update-Source "$g.c" '    const int qp_idx_start = kGdfQpIdxStart[prune_qp_cands];' @'
    const int qp_idx_start = kGdfQpIdxStart[prune_qp_cands];
    void *vkcf_batch = NULL;
    const int model = qp_idx_start + qp_idx_base;
    if (bit_depth == 10 && err_shift == 2 && pxl_shift == 0 && qp_idx_start == 3 &&
        model >= 0 && model < GDF_TRAIN_QP_NUM && ref_dst_idx >= 0 && ref_dst_idx <= GDF_TRAIN_REFDST_NUM &&
        cm->gdf_info.gdf_unit_size == 64) {
        int inter = ref_dst_idx-1;
        vkcf_batch = vkcf_gdf_begin(vkcf_session,ref_dst_idx==0,
            ref_dst_idx ? gdf_inter_alpha_table[inter][model] : gdf_intra_alpha_table[model],
            ref_dst_idx ? gdf_inter_weight_table[inter][model] : gdf_intra_weight_table[model],
            ref_dst_idx ? gdf_inter_bias_table[inter][model] : gdf_intra_bias_table[model],
            ref_dst_idx ? gdf_inter_error_table[inter][model] : gdf_intra_error_table[model],
            gdf_guided_sample_coordinates_fwd);
    }
'@
Update-Source "$g.c" '                            for (int qp_idx = qp_idx_start; qp_idx < GDF_RDO_QP_NUM; qp_idx++) {' @'
                            if (vkcf_batch && !use_gdf_local) vkcf_gdf_flush(vkcf_batch);
                            for (int qp_idx = qp_idx_start; qp_idx < GDF_RDO_QP_NUM; qp_idx++) {
'@
Update-Source "$g.c" ("                            for (int qp_idx = qp_idx_start; qp_idx < GDF_RDO_QP_NUM; qp_idx++) {`n                                if (use_gdf_local) {`n                                    gdf_inference_unit(i_min,") @'
                            for (int qp_idx = qp_idx_start; qp_idx < GDF_RDO_QP_NUM; qp_idx++) {
                                if (use_gdf_local) {
                                    const int64_t vkcf_old=rec_pic_error[blk_idx];
                                    if (vkcf_batch && vkcf_gdf_unit(vkcf_batch,j_max-j_min,i_max-i_min,
                                        cm->gdf_info.inp_ptr + cm->gdf_info.inp_stride*i_min+j_min,cm->gdf_info.inp_stride,
                                        rec_pnt+i_min*rec_stride+j_min,rec_stride,org_pnt+i_min*org_stride+j_min,org_stride,
                                        cm->gdf_info.lap_ptr,cm->gdf_info.lap_stride,cm->gdf_info.cls_ptr,cm->gdf_info.cls_stride,
                                        &rec_pic_error[blk_idx],&flg_pic_error[0][qp_idx][blk_idx],
                                        &flg_pic_error[1][qp_idx][blk_idx],&flg_pic_error[2][qp_idx][blk_idx],
                                        &flg_pic_error[3][qp_idx][blk_idx])) continue;
                                    gdf_inference_unit(i_min,
'@
Update-Source "$g.c" '                                                       flg_err);' @'
                                                       flg_err);
                                    if (vkcf_batch) vkcf_gdf_check(vkcf_batch,rec_pic_error[blk_idx]-vkcf_old,flg_err);
'@
Update-Source "$g.c" '    int     slice_rate  = 1 << AV2_PROB_COST_SHIFT;' @'
    vkcf_gdf_end(vkcf_batch);
    int     slice_rate  = 1 << AV2_PROB_COST_SHIFT;
'@
# Delay CPU classification until the batch refuses the unit or requests an audit.
$source=[IO.File]::ReadAllText("$g.c")
$begin=$source.IndexOf("                            if (use_gdf_local) {`n                                gdf_set_lap_and_cls_unit(")
$end=$source.IndexOf('                            if (vkcf_batch && !use_gdf_local)')
if($begin -lt 0 -or $end -le $begin -or ($end-$begin) -gt 1500){throw 'GDF classification site'}
$call=$source.Substring($begin,$end-$begin)
Update-Source "$g.c" $call ''
$site="                                        &flg_pic_error[3][qp_idx][blk_idx])) continue;`n"
Update-Source "$g.c" $site ($site+$call.Replace('if (use_gdf_local)','if (qp_idx == qp_idx_start)'))
