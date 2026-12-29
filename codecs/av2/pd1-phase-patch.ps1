param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
Update-Source $path '    if(detail)md_ticks[0]=vkcf_me_clock();' @'
    if(detail)md_ticks[0]=vkcf_me_clock();
    const bool profile_setup=detail && ctx->pd_pass==PD_PASS_1 && pcs->slice_type!=I_SLICE;
    uint64_t setup_times[8];
    if(profile_setup)setup_times[0]=md_ticks[0];
'@
Update-Source $path '    if (!ctx->shut_fast_rate) {
        if (intra_region_blk) {' @'
    if(profile_setup)setup_times[1]=vkcf_me_clock();
    if (!ctx->shut_fast_rate) {
        if (intra_region_blk) {
'@
Update-Source $path '    // Chroma intra mode search: the chroma RD of each chroma mode is computed once per block' @'
    if(profile_setup)setup_times[2]=vkcf_me_clock();
    // Chroma intra mode search: the chroma RD of each chroma mode is computed once per block
'@
Update-Source $path '    if (pcs->slice_type != I_SLICE && !skip_me) {
        ctx->updated_enable_pme = ctx->md_pme_ctrls.enabled;' @'
    if(profile_setup)setup_times[3]=vkcf_me_clock();
    if (pcs->slice_type != I_SLICE && !skip_me) {
        ctx->updated_enable_pme = ctx->md_pme_ctrls.enabled;
'@
Update-Source $path '        ctx->md_subpel_me_ctrls=original_search;' @'
        ctx->md_subpel_me_ctrls=original_search;
        if(profile_setup)setup_times[4]=vkcf_me_clock();
'@
Update-Source $path '        // Perform ME search around the best MVP' @'
        if(profile_setup)setup_times[5]=vkcf_me_clock();
        // Perform ME search around the best MVP
'@
Update-Source $path '    VkcfAngleTrace angle;' @'
    if(profile_setup){
        if(skip_me)setup_times[4]=setup_times[5]=setup_times[3];
        setup_times[6]=vkcf_me_clock();
    }
    VkcfAngleTrace angle;
'@
Update-Source $path '    if(detail)md_ticks[1]=vkcf_me_clock();' @'
    if(detail)md_ticks[1]=vkcf_me_clock();
    if(profile_setup){
        setup_times[7]=md_ticks[1];
        vkcf_pd1_phase(detail_owner,0,ctx->blk_geom->bwidth*ctx->blk_geom->bheight,setup_times);
    }
'@
$path="$AV2/Source/Lib/Codec/tx_loop.c"
Update-Source $path '    // The prediction is in cand_bf->pred, only IFS, chroma and a luma built without optical flow predict again' @'
    void* phase_owner=pcs->scs->static_config.vkcf_session;
    const int profile_final=ctx->md_stage==MD_STAGE_3 && ctx->pd_pass==PD_PASS_1 &&
        pcs->slice_type!=I_SLICE && xd->tree_type!=CHROMA_PART && vkcf_av2_md_enabled(phase_owner);
    uint64_t final_times[6];
    if(profile_final)final_times[0]=vkcf_me_clock();
    // The prediction is in cand_bf->pred, only IFS, chroma and a luma built without optical flow predict again
'@
Update-Source $path '    // Initialize luma CBF' @'
    if(profile_final)final_times[1]=vkcf_me_clock();
    // Initialize luma CBF
'@
Update-Source $path '        if (is_inter) {
            copy_cand_pred_to_cand_recon(ctx, xd, cand_bf, AVM_PLANE_Y, AVM_PLANE_Y);' @'
        if(profile_final)final_times[2]=vkcf_me_clock();
        if (is_inter) {
            copy_cand_pred_to_cand_recon(ctx, xd, cand_bf, AVM_PLANE_Y, AVM_PLANE_Y);
'@
Update-Source $path '            if (ctx->mds_do_chroma) {
                bool bawp_uv_rd_done = false;' @'
            if(profile_final)final_times[3]=vkcf_me_clock();
            if (ctx->mds_do_chroma) {
                bool bawp_uv_rd_done = false;
'@
Update-Source $path '        copy_xd_tx_to_cand_buffer(pcs, ctx, cand_bf, x);' @'
        if(profile_final){
            final_times[4]=vkcf_me_clock();
            if(!is_inter)final_times[3]=final_times[4];
        }
        copy_xd_tx_to_cand_buffer(pcs, ctx, cand_bf, x);
'@
Update-Source $path '        svt_aom_full_cost(ctx, cand_bf, rdmult, pred_sse);
#endif' @'
        svt_aom_full_cost(ctx, cand_bf, rdmult, pred_sse);
#endif
        if(profile_final){
            const unsigned family=!is_inter?1u:!cand_bf->block_has_coeff?2u:3u;
            final_times[5]=vkcf_me_clock();
            vkcf_pd1_phase(phase_owner,family,ctx->blk_geom->bwidth*ctx->blk_geom->bheight,final_times);
        }
'@
