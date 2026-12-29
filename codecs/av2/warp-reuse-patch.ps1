param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
Update-Source $path 'PictureBufferDesc* input_pic, BlockLocation* loc, uint64_t* profile) {' 'PictureBufferDesc* input_pic, BlockLocation* loc, uint64_t* profile,const uint64_t* repeated) {'
Update-Source $path '    if(screen!=1){' @'
    if(repeated){
        screen=1;
        screen_dist=*repeated;
    }
    if(screen!=1){
'@
Update-Source $path 'if(screen)vkcf_screen_result(' 'if(screen && !repeated)vkcf_screen_result(' 2
Update-Source $path '        vkcf_screen_result(pcs->scs->static_config.vkcf_session,screen_pixels,0);' '        if(!repeated)vkcf_screen_result(pcs->scs->static_config.vkcf_session,screen_pixels,0);'
Update-Source $path '            fast_loop_core(cand_bf, pcs, ctx, input_pic, loc, NULL);' '            fast_loop_core(cand_bf, pcs, ctx, input_pic, loc, NULL,NULL);'
Update-Source $path '    uint64_t totals[38][7];' @'
    uint64_t totals[38][7];
    // A cache is local to a single class of one block. The original plane,
    // decoded reference list, depth, origin and dimensions cannot change.
    struct VkcfWarpSeen {
        WarpedMotionParams wm;
        int filter;
        uint64_t mv;
        unsigned ref;
        uint64_t variance;
    } seen[8];
    unsigned seen_count=0,queries=0,hits=0,omitted=0,differences=0;
    const unsigned reuse_mode=gate_p->vkcf_level==56 && ctx->pd_pass==PD_PASS_1 &&
        (gate_class==CAND_CLASS_1 || gate_class==CAND_CLASS_2) && ctx->hbd_md &&
        ctx->av2x->e_mbd.tree_type!=CHROMA_PART && pcs->slice_type!=I_SLICE ?
        vkcf_stop_policy(profile_owner):0;
'@
Update-Source $path '            const bool rejected=fast_loop_core(cand_bf, pcs, ctx, input_pic, loc, measure?samples:NULL);' @'
            const MB_MODE_INFO* model=&cand->mbmi;
            const bool lookup=reuse_mode>=11 && model->mode==WARP_NEWMV && model->motion_mode==WARP_DELTA &&
                model->ref_frame[1]==NONE_FRAME && (unsigned)model->ref_frame[0]<7 &&
                !is_tip_ref_frame(model->ref_frame[0]) && !model->wm_params[0].invalid &&
                !model->skip_mode && !model->refinemv_flag && !model->bawp_flag[0] &&
                !model->use_intrabc[0] && !ctx->uv_inter_comp_only && !ctx->mds_do_ifs &&
                !ctx->mds_do_chroma;
            const uint64_t* same=NULL;
            if(lookup){
                ++queries;
                for(unsigned n=0;n<MIN(seen_count,8u);n++){
                    const struct VkcfWarpSeen* s=&seen[n];
                    if(s->ref==(unsigned)model->ref_frame[0] && s->mv==model->mv[0].as_int &&
                       s->filter==model->interp_fltr &&
                       !memcmp(&s->wm,&model->wm_params[0],sizeof(s->wm))){
                        same=&s->variance;
                        break;
                    }
                }
            }
            // Only substitute the variance. A surviving entry always rebuilds
            // pixels and executes rate calculation and later refinement.
            const bool rejected=fast_loop_core(cand_bf, pcs, ctx, input_pic, loc, measure?samples:NULL,
                (reuse_mode&1u)?same:NULL);
            if(lookup){
                if(same){
                    ++hits;
                    differences+=*same!=cand_bf->luma_fast_dist;
                    omitted+=rejected;
                }else{
                    struct VkcfWarpSeen* s=&seen[seen_count++&7u];
                    s->ref=(unsigned)model->ref_frame[0];
                    s->mv=model->mv[0].as_int;
                    s->filter=model->interp_fltr;
                    memcpy(&s->wm,&model->wm_params[0],sizeof(s->wm));
                    s->variance=cand_bf->luma_fast_dist;
                }
            }
'@
Update-Source $path '    if(measure)for(unsigned group=0;group<38;group++)if(totals[group][0])' @'
    if(queries)vkcf_warp_reuse(profile_owner,queries,hits,omitted,differences,gate_area);
    if(measure)for(unsigned group=0;group<38;group++)if(totals[group][0])
'@
