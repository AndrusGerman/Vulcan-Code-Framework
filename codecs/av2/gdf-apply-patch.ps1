param([string]$AV2)
$ErrorActionPreference='Stop'
$f="$AV2/Source/Lib/Codec"
$g="$f/avm_compat/av2/common/gdf"
$signature='void gdf_optimizer(const YV12_BUFFER_CONFIG* src, AV2_COMMON* cm, int prune_qp_cands, void *vkcf_session)'
foreach($file in "$g.h","$g.c"){
    Update-Source $file $signature 'int gdf_optimizer(const YV12_BUFFER_CONFIG* src, AV2_COMMON* cm, int prune_qp_cands, void *vkcf_session, int vkcf_need_recon)'
}
# Keep exclusive ownership only while the model, reconstructed input and
# scores are needed for this picture. The original path releases immediately.
Update-Source "$g.c" '    vkcf_gdf_end(vkcf_batch);' @'
    int vkcf_applied=0;
    if (vkcf_need_recon && vkcf_gdf_resident(vkcf_batch) && !cm->features.has_lossless_segment &&
        !cm->bru.enabled && !cm->bru.frame_inactive_flag && !cm->bridge_frame_info.is_bridge_frame &&
        num_tile_rows==1 && num_tile_cols==1) {
        vkcf_gdf_flush(vkcf_batch);
    } else {
        vkcf_gdf_end(vkcf_batch);
        vkcf_batch=NULL;
    }
'@
Update-Source "$g.c" '    SVT_FREE(rec_pic_error);' @'
    if (vkcf_batch) {
        if (is_gdf_enabled(cm) && cm->gdf_info.gdf_pic_qp_idx==qp_idx_start && cm->gdf_info.gdf_block_num>0) {
            const int path=vkcf_gdf_apply(vkcf_batch,cm->gdf_info.gdf_mode,cm->gdf_info.gdf_pic_scale_idx+1,
                cm->gdf_info.gdf_block_num,cm->gdf_info.gdf_block_flags,rec_pic_error);
            if(path){
                // Audit with the actual software filter on the identical LR
                // shadow. The software result remains authoritative in mode 2.
                if(path==2)gdf_filter_frame(cm);
                vkcf_gdf_publish(vkcf_batch);
                vkcf_applied=1;
            }
        }
        vkcf_gdf_end(vkcf_batch);
    }
    SVT_FREE(rec_pic_error);
'@
Update-Source "$g.c" '    SVT_FREE(block_ids);' @'
    SVT_FREE(block_ids);
    return vkcf_applied;
'@
Update-Source "$f/enc_gdf.h" 'void svt_av2_gdf_search(' 'int svt_av2_gdf_search('
Update-Source "$f/enc_gdf.h" 'void svt_av2_gdf_frame(struct SequenceControlSet* scs, struct PictureControlSet* pcs);' 'void svt_av2_gdf_frame(struct SequenceControlSet* scs, struct PictureControlSet* pcs, int applied);'
Update-Source "$f/enc_gdf.c" 'void svt_av2_gdf_search(' 'int svt_av2_gdf_search('
Update-Source "$f/enc_gdf.c" '    if (!gdf_frame_allowed(ppcs, av2cm)) {
        return;
    }' @'
    if (!gdf_frame_allowed(ppcs, av2cm)) {
        return 0;
    }
'@
Update-Source "$f/enc_gdf.c" '    gdf_optimizer(&gdf_src, av2cm, pcs->ppcs->gdf_ctrls.prune_qp_cands, scs->static_config.vkcf_session);' @'
    const int need=svt_aom_pic_is_ref(ppcs) || scs->static_config.recon_enabled ||
        scs->static_config.stat_report || allow_tip_direct_output(av2cm);
    const int applied=gdf_optimizer(&gdf_src, av2cm, pcs->ppcs->gdf_ctrls.prune_qp_cands,
        scs->static_config.vkcf_session,need);
'@
Update-Source "$f/enc_gdf.c" '    gdf_free_bridged_boundaries(av2cm, is_16bit);
}' @'
    gdf_free_bridged_boundaries(av2cm, is_16bit);
    return applied;
}
'@
Update-Source "$f/enc_gdf.c" 'void svt_av2_gdf_frame(SequenceControlSet* scs, PictureControlSet* pcs) {' 'void svt_av2_gdf_frame(SequenceControlSet* scs, PictureControlSet* pcs, int applied) {'
Update-Source "$f/enc_gdf.c" '    gdf_filter_frame(av2cm);' '    if(!applied)gdf_filter_frame(av2cm);'
Update-Source "$f/rest_process.c" '                { uint64_t t0_vkcf=vkcf_me_clock(); svt_av2_gdf_search(scs, pcs);' @'
                int vkcf_applied;
                { uint64_t t0_vkcf=vkcf_me_clock(); vkcf_applied=svt_av2_gdf_search(scs, pcs);
'@
Update-Source "$f/rest_process.c" 'svt_av2_gdf_frame(scs, pcs);' 'svt_av2_gdf_frame(scs, pcs, vkcf_applied);'
