# Use an actual surviving translation plus the existing GPU motion map.
# The even policies observe candidates but never remove them.
param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
Update-Source $path '    unsigned local_warp=0,local_compound=0;' @'
    unsigned local_warp=0,local_compound=0;
    const PictureParentControlSet* gate_p=pcs->ppcs;
    const unsigned gate_class=ctx->target_class;
    const unsigned gate_area=ctx->blk_geom->bwidth*ctx->blk_geom->bheight;
    const unsigned gate=gate_p->vkcf_level==56 && ctx->pd_pass==PD_PASS_1 &&
        (gate_class==CAND_CLASS_1 || gate_class==CAND_CLASS_2) &&
        ctx->av2x->e_mbd.tree_type!=CHROMA_PART &&
        pcs->slice_type!=I_SLICE && ctx->hbd_md &&
        gate_p->vkcf_map && gate_p->vkcf_capacity>=2*gate_p->vkcf_pitch*gate_p->vkcf_h ?
        vkcf_gate_rank(pcs->scs->static_config.vkcf_session,
            gate_p->vkcf_map+gate_p->vkcf_pitch*gate_p->vkcf_h,
            gate_p->vkcf_pitch,gate_p->vkcf_h,ctx->blk_org_x,ctx->blk_org_y,
            ctx->blk_geom->bwidth,ctx->blk_geom->bheight,
            gate_p->temporal_layer_index,gate_p->is_highest_layer):0;
    uint64_t gate_translation=UINT64_MAX;
    unsigned gate_seen=0,gate_warp=0,gate_pair=0,gate_reject=0,gate_better=0;
'@
Update-Source $path '            ModeDecisionCandidateBuffer* cand_bf = cand_bf_ptr_array_base[highest_cost_index];
            ModeDecisionCandidate*       cand = cand_bf->cand = &fast_candidate_array[cand_idx];' @'
            bool gate_trial=false;
            if(gate && gate_seen && tot_processed_cand && gate_translation<=((uint64_t)gate_area*(gate>>8))){
                const MB_MODE_INFO* m=&fast_candidate_array[cand_idx].mbmi;
                if(is_inter_mode(m->mode) && !m->skip_mode && !is_tip_ref_frame(m->ref_frame[0]) &&
                   !m->use_intrabc[0] && !m->bawp_flag[0]){
                    const bool warp=m->mode==WARPMV || (m->motion_mode!=SIMPLE_TRANSLATION && m->motion_mode!=INTERINTRA);
                    const bool pair=!warp && has_second_ref(m) && (gate&4u) && tot_processed_cand>=2;
                    if(warp || pair){
                        gate_warp+=warp;gate_pair+=pair;
                        if(gate&1u)continue;
                        gate_trial=true;
                    }
                }
            }
            ModeDecisionCandidateBuffer* cand_bf = cand_bf_ptr_array_base[highest_cost_index];
            ModeDecisionCandidate*       cand = cand_bf->cand = &fast_candidate_array[cand_idx];
'@
Update-Source $path '            const bool rejected=fast_loop_core(cand_bf, pcs, ctx, input_pic, loc, measure?samples:NULL);' @'
            const bool rejected=fast_loop_core(cand_bf, pcs, ctx, input_pic, loc, measure?samples:NULL);
            if(gate_trial){
                gate_reject+=rejected;
                gate_better+=!rejected && *cand_bf->fast_cost<ctx->mds0_best_cost_per_class[gate_class];
            }
            if(gate && !rejected && !has_second_ref(&cand->mbmi) && !cand->mbmi.skip_mode &&
               !is_tip_ref_frame(cand->mbmi.ref_frame[0]) && cand->mbmi.motion_mode==SIMPLE_TRANSLATION &&
               cand->mbmi.mode!=WARPMV && !cand->mbmi.bawp_flag[0] && !cand->mbmi.refinemv_flag){
                gate_translation=MIN(gate_translation,cand_bf->luma_fast_dist);
                ++gate_seen;
            }
'@
Update-Source $path '    if(local_warp)vkcf_local_record(profile_owner,0,local_warp);' @'
    if(gate)vkcf_gate_record(profile_owner,gate_warp,gate_pair,gate_reject,gate_better,gate_area);
    if(local_warp)vkcf_local_record(profile_owner,0,local_warp);
'@
