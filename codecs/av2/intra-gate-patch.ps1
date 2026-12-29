param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
Update-Source $path 'static unsigned vkcf_spatial_vote(const PictureParentControlSet* p,const ModeDecisionContext* ctx,unsigned* motion){' @'
// The TIP shader publishes a two-bit spatial competition grade per 8x8.
// A weak patch cannot be hidden by a large flat region in a reference frame.
static unsigned vkcf_intra_grade(const PictureParentControlSet* p,const ModeDecisionContext* ctx,unsigned policy){
    const unsigned cells=p->vkcf_pitch*p->vkcf_h;
    if(!policy || !p->vkcf_map || !cells || p->vkcf_capacity<3*cells+1)return 0;
    const uint32_t* table=p->vkcf_map+2*cells;
    if((table[0]&0xffffff00u)!=VKCF_RECON_TAG || !(table[0]&VKCF_MOMENTS_PRESENT))return 0;
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    if(!x || !y || w<8 || h<8 || ((x|y|w|h)&7u) || x+w>p->enhanced_pic->width ||
       y+h>p->enhanced_pic->height || x+w>16*p->vkcf_pitch || y+h>16*p->vkcf_h)return 0;
    // Other inter-only policies already cover most large, stable blocks.
    // On narrow blocks require a positive vote from every covered tile.
    const unsigned n=w*h/64;
    unsigned weak=0,good=0,strong=0;
    for(unsigned j=y/8;j<(y+h)/8;j++)for(unsigned i=x/8;i<(x+w)/8;i++){
        const unsigned cell=table[1+(j/2)*p->vkcf_pitch+i/2];
        const unsigned v=(cell>>(20+2*((i&1)+2*(j&1))))&3u;
        weak+=v==0;good+=v>=2;strong+=v==3;
        if(weak && (w<16 || h<16 || policy<5 || !p->is_highest_layer || weak*8>n))return 0;
    }
    if(strong==n)return 3;
    if(!weak && good*4>=3*n)return 2;
    if(good*2>=n && strong*4>=n)return 1;
    return 0;
}
static unsigned vkcf_spatial_vote(const PictureParentControlSet* p,const ModeDecisionContext* ctx,unsigned* motion){
'@
Update-Source $path '    uint64_t best_md_stage_cost = (uint64_t)~0;
    ctx->mds0_best_idx' @'
    unsigned gate_policy=0,gate_grade=0,gate_candidates=0;
    if(!vkcf_inter_only && owner_vkcf->vkcf_level==56 && !skip_me && ctx->hbd_md &&
       ctx->pd_pass==PD_PASS_1 && pcs->slice_type!=I_SLICE && !intra_region_blk &&
       pc_tree->tree_type!=CHROMA_PART && !pc_tree->is_region_root && !ctx->inter_mode_cache[0] &&
       ctx->md_stage_0_count[CAND_CLASS_0] && ctx->md_stage_1_count[CAND_CLASS_0] &&
       ((ctx->md_stage_0_count[CAND_CLASS_1] && ctx->md_stage_1_count[CAND_CLASS_1]) ||
        (ctx->md_stage_0_count[CAND_CLASS_2] && ctx->md_stage_1_count[CAND_CLASS_2])) &&
       !svt_av2_is_lossless_segment(pcs,ctx->blk_ptr->segment_id)){
        gate_policy=vkcf_intra_gate_policy(detail_owner);
        if(gate_policy && (vkcf_fast_layer || (gate_policy>=5 && owner_vkcf->temporal_layer_index==1))){
            gate_grade=vkcf_intra_grade(owner_vkcf,ctx,gate_policy);
            const unsigned minimum=!vkcf_fast_layer?3u:gate_policy>=5?1u:gate_policy>=3?2u:3u;
            if(gate_grade>=minimum){
                gate_candidates=ctx->md_stage_0_count[CAND_CLASS_0];
                if(gate_policy&1u){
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
Update-Source $path '            if(spatial_candidates && cand_class_it==CAND_CLASS_0)spatial_start=vkcf_me_clock();' @'
            if((spatial_candidates || gate_candidates) && cand_class_it==CAND_CLASS_0)spatial_start=vkcf_me_clock();
'@
Update-Source $path '    if(spatial_candidates){' @'
    if(gate_candidates){
        vkcf_intra_gate_record(detail_owner,gate_grade,gate_candidates,
            !is_inter_mode(cand_bf->cand->mbmi.mode),spatial_ns);
    }
    if(spatial_candidates){
'@
