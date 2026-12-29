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
        unsigned mode,motion;
    } seen[2][8];
    struct VkcfWarpStats {unsigned count,queries,hits,omitted,differences;} stats[2]={{0}};
    const unsigned reuse_mode=gate_p->vkcf_level==56 && ctx->pd_pass==PD_PASS_1 &&
        (gate_class==CAND_CLASS_1 || gate_class==CAND_CLASS_2) && ctx->hbd_md &&
        ctx->av2x->e_mbd.tree_type!=CHROMA_PART && pcs->slice_type!=I_SLICE ?
        vkcf_warp_cache_policy(profile_owner):0;
'@
Update-Source $path '            const bool rejected=fast_loop_core(cand_bf, pcs, ctx, input_pic, loc, measure?samples:NULL);' @'
            const MB_MODE_INFO* model=&cand->mbmi;
            const unsigned extra=!(model->mode==WARP_NEWMV && model->motion_mode==WARP_DELTA);
            const bool lookup=reuse_mode && (!extra || (reuse_mode>=3 && is_warp_mode(model->motion_mode) &&
                is_inter_mode(model->mode))) && !model->warp_inter_intra &&
                model->ref_frame[1]==NONE_FRAME && (unsigned)model->ref_frame[0]<7 &&
                !is_tip_ref_frame(model->ref_frame[0]) && !model->wm_params[0].invalid &&
                !model->skip_mode && !model->refinemv_flag && !model->bawp_flag[0] &&
                !model->use_intrabc[0] && !ctx->uv_inter_comp_only && !ctx->mds_do_ifs &&
                !ctx->mds_do_chroma;
            struct VkcfWarpStats* state=&stats[extra];
            const uint64_t* same=NULL;
            if(lookup){
                ++state->queries;
                for(unsigned n=0;n<MIN(state->count,8u);n++){
                    const struct VkcfWarpSeen* s=&seen[extra][n];
                    if(s->ref==(unsigned)model->ref_frame[0] && s->mv==model->mv[0].as_int &&
                       s->filter==model->interp_fltr && s->mode==(unsigned)model->mode &&
                       s->motion==(unsigned)model->motion_mode &&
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
                    ++state->hits;
                    state->differences+=*same!=cand_bf->luma_fast_dist;
                    state->omitted+=rejected;
                }else{
                    struct VkcfWarpSeen* s=&seen[extra][state->count++&7u];
                    s->mode=(unsigned)model->mode;
                    s->motion=(unsigned)model->motion_mode;
                    s->ref=(unsigned)model->ref_frame[0];
                    s->mv=model->mv[0].as_int;
                    s->filter=model->interp_fltr;
                    memcpy(&s->wm,&model->wm_params[0],sizeof(s->wm));
                    s->variance=cand_bf->luma_fast_dist;
                }
            }
'@
Update-Source $path '    if(measure)for(unsigned group=0;group<38;group++)if(totals[group][0])' @'
    if(stats[0].queries)vkcf_warp_reuse(profile_owner,stats[0].queries,stats[0].hits,
        stats[0].omitted,stats[0].differences,gate_area);
    if(stats[1].queries)vkcf_warp_extra(profile_owner,stats[1].queries,stats[1].hits,
        stats[1].omitted,stats[1].differences,gate_area);
    if(measure)for(unsigned group=0;group<38;group++)if(totals[group][0])
'@
