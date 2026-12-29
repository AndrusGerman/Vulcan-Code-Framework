param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
Update-Source $path 'static void md_encode_block(PictureControlSet* pcs, ModeDecisionContext* ctx, PC_TREE* const pc_tree,' @'
// Combine all PA quadrants that touch this block. Partial tiles are zero.
// A recommendation never overrides a normative region constraint.
static unsigned vkcf_spatial_vote(const PictureParentControlSet* p,const ModeDecisionContext* ctx){
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    const unsigned cells=p->vkcf_pitch*p->vkcf_h,nx=(p->vkcf_pitch+3)/4,tiles=nx*((p->vkcf_h+3)/4);
    if(!p->vkcf_map || !tiles || cells<=14*tiles || p->vkcf_capacity<2*cells ||
       w<16 || h<16 || x+w>p->enhanced_pic->width || y+h>p->enhanced_pic->height ||
       x+w>p->vkcf_pitch*16 || y+h>p->vkcf_h*16)return 0;
    unsigned confidence=3;
    for(unsigned j=y/32;j<=(y+h-1)/32;j++)for(unsigned i=x/32;i<=(x+w-1)/32;i++){
        unsigned t=p->vkcf_map[13*tiles+(j/2)*nx+i/2];
        unsigned vote=(t>>(8*((i&1)+2*(j&1))))&255u;
        if(!vote || vote>3)return 0;
        confidence=MIN(confidence,vote);
    }
    return confidence;
}
static void md_encode_block(PictureControlSet* pcs, ModeDecisionContext* ctx, PC_TREE* const pc_tree,
'@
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
            confidence=vkcf_spatial_vote(owner_vkcf,ctx);
            const unsigned min_vote=3-(contest-1)/2;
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
