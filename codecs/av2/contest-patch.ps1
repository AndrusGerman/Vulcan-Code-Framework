param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
Update-Source $path 'static void md_encode_block(PictureControlSet* pcs, ModeDecisionContext* ctx, PC_TREE* const pc_tree,' @'
// Combine all PA quadrants that touch this block. Partial tiles are zero.
// A recommendation never overrides a normative region constraint.
static unsigned vkcf_spatial_vote(const PictureParentControlSet* p,const ModeDecisionContext* ctx,unsigned* motion){
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    const unsigned cells=p->vkcf_pitch*p->vkcf_h,nx=(p->vkcf_pitch+3)/4,tiles=nx*((p->vkcf_h+3)/4);
    if(!p->vkcf_map || !tiles || cells<=14*tiles || p->vkcf_capacity<2*cells ||
       w<16 || h<16 || x+w>p->enhanced_pic->width || y+h>p->enhanced_pic->height ||
       x+w>p->vkcf_pitch*16 || y+h>p->vkcf_h*16)return 0;
    unsigned confidence=3,grade=3;
    for(unsigned j=y/32;j<=(y+h-1)/32;j++)for(unsigned i=x/32;i<=(x+w-1)/32;i++){
        unsigned t=p->vkcf_map[13*tiles+(j/2)*nx+i/2];
        unsigned vote=(t>>(8*((i&1)+2*(j&1))))&255u;
        if((vote&3u)==0 || vote>15u)return 0;
        grade=MIN(grade,vote>>2);
        vote&=3u;
        confidence=MIN(confidence,vote);
    }
    if(motion)*motion=grade;
    return confidence;
}
static void md_encode_block(PictureControlSet* pcs, ModeDecisionContext* ctx, PC_TREE* const pc_tree,
'@
Update-Source $path '    if(plan_rank)vkcf_vector_class|=plan_rank==3?3u:1u;' @'
    if(plan_rank)vkcf_vector_class|=plan_rank==3?3u:1u;
    // A zero grade in any quadrant preserves the full search. Do not
    // change the intra admission criteria by modifying vkcf_vector_class.
    unsigned motion_vote=0, motion_policy=0, motion_confidence=0;
    unsigned search_class=vkcf_vector_class;
    if(pcs->ppcs->vkcf_level==56 && vkcf_fast_layer && ctx->pd_pass==PD_PASS_1 &&
       !skip_me && pcs->slice_type!=I_SLICE && !intra_region_blk &&
       pc_tree->tree_type!=CHROMA_PART && !pc_tree->is_region_root &&
       !ctx->inter_mode_cache[0] && !svt_av2_is_lossless_segment(pcs,ctx->blk_ptr->segment_id)){
        motion_policy=vkcf_contest_policy(detail_owner);
        if(motion_policy>=7){
            motion_confidence=vkcf_spatial_vote(pcs->ppcs,ctx,&motion_vote);
            if(motion_vote){
                const unsigned top=pcs->ppcs->is_highest_layer;
                if(!top && (motion_vote<2 || motion_policy>=9))motion_vote=0;
                if(motion_vote){
                    const unsigned force_integer=motion_policy>=9 ? motion_vote==3 :
                        motion_vote>=2 && (top || motion_vote==3);
                    const unsigned pme=!vkcf_vector_class && ctx->md_pme_ctrls.enabled;
                    const unsigned sub=force_integer && !(vkcf_vector_class&2u) && ctx->md_subpel_me_ctrls.enabled &&
                        ctx->md_subpel_me_ctrls.max_precision!=FULL_PEL;
                    vkcf_contest_search(detail_owner,motion_vote,pme,sub,top);
                    if(motion_policy&1u)search_class|=force_integer?3u:1u;
                }
            }
        }
    }
'@
Update-Source $path 'const bool vkcf_restore_me=vkcf_vector_class &&' 'const bool vkcf_restore_me=search_class &&'
Update-Source $path 'if(vkcf_vector_class && !vkcf_restore_me)' 'if(search_class && !vkcf_restore_me)'
Update-Source $path 'if((vkcf_vector_class&2) && !vkcf_restore_me)' 'if((search_class&2) && !vkcf_restore_me)'
Update-Source $path 'if ((vkcf_restore_me || !(vkcf_vector_class&2))' 'if ((vkcf_restore_me || !(search_class&2))'
Update-Source $path '    const bool local_inter=(local_vote&16u) && vkcf_fast_layer;' @'
    const bool local_inter=(local_vote&16u) && vkcf_fast_layer;
    const unsigned motion_limit=((motion_policy==7 || motion_policy==9) && motion_vote)?
        (1u|32u|(motion_vote>=2?64u:0u)|(motion_vote==3?128u:0u)):0u;
'@
Update-Source $path 'buffer_count_for_curr_class,local_vote,trace.mode?&trace:NULL,' 'buffer_count_for_curr_class,local_vote|motion_limit,trace.mode?&trace:NULL,'
Update-Source $path '    uint64_t best_md_stage_cost = (uint64_t)~0;
    ctx->mds0_best_idx' @'
    unsigned contest=0,confidence=0,spatial_candidates=0;
    uint64_t spatial_start=0,spatial_ns=0;
    if(!vkcf_inter_only && owner_vkcf->vkcf_level==56 && vkcf_fast_layer &&
       ctx->pd_pass==PD_PASS_1 && pcs->slice_type!=I_SLICE && !intra_region_blk &&
       pc_tree->tree_type!=CHROMA_PART && !pc_tree->is_region_root && !ctx->inter_mode_cache[0] &&
       ctx->md_stage_0_count[CAND_CLASS_0] && ctx->md_stage_1_count[CAND_CLASS_0] &&
       ((ctx->md_stage_0_count[CAND_CLASS_1] && ctx->md_stage_1_count[CAND_CLASS_1]) ||
        (ctx->md_stage_0_count[CAND_CLASS_2] && ctx->md_stage_1_count[CAND_CLASS_2])) &&
       !svt_av2_is_lossless_segment(pcs,ctx->blk_ptr->segment_id)){
        contest=vkcf_contest_policy(detail_owner);
        if(contest){
            confidence=contest>=7?motion_confidence:vkcf_spatial_vote(owner_vkcf,ctx,NULL);
            const unsigned min_vote=contest>=5?1u:3-(contest-1)/2;
            if(confidence && (!(contest&1) || confidence>=min_vote)){
                spatial_candidates=ctx->md_stage_0_count[CAND_CLASS_0];
                if(contest&1){
                    vkcf_inter_only=true;
                    ctx->md_stage_1_count[CAND_CLASS_0]=0;
                    ctx->md_stage_1_count[CAND_CLASS_5]=0;
                }
            }
        }
    }
    uint64_t best_md_stage_cost = (uint64_t)~0;
    ctx->mds0_best_idx
'@
Update-Source $path '            ctx->target_class = cand_class_it;
            md_stage_0(pcs,' @'
            ctx->target_class = cand_class_it;
            if(spatial_candidates && cand_class_it==CAND_CLASS_0)spatial_start=vkcf_me_clock();
            md_stage_0(pcs,
'@
Update-Source $path '                       dip.mode && cand_class_it==CAND_CLASS_0?&dip:NULL);' @'
                       dip.mode && cand_class_it==CAND_CLASS_0?&dip:NULL);
            if(spatial_start && cand_class_it==CAND_CLASS_0)spatial_ns=vkcf_me_clock()-spatial_start;
'@
Update-Source $path '    if(trace.mode){
        unsigned winner=0;' @'
    if(spatial_candidates){
        const unsigned intra=!is_inter_mode(cand_bf->cand->mbmi.mode);
        vkcf_contest_record(detail_owner,confidence,spatial_candidates,intra,spatial_ns);
    }
    if(trace.mode){
        unsigned winner=0;
'@
