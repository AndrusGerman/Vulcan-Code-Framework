param([string]$AV2)
$ErrorActionPreference='Stop'
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
Update-Source $path '        // Stop only after all normative checks for the next optional split.' @'
        // Only prune optional splits after SVT evaluated a valid unsplit inter mode.
        // Protect high-cost residuals and the low temporal layers even when the
        // original-frame search saw little gain from subdivision.
        if (pcs->ppcs->vkcf_level==56 && pcs->ppcs->vkcf_map && ctx->pd_pass==PD_PASS_1 &&
            !forced_partition && !search_none_after_rect && best_partition==PARTITION_NONE &&
            pc_tree->rdc.valid && pc_tree->no_split_rdc.valid && !chroma_tree &&
            !in_intra_region && !frame_is_intra_only(cm) && !pc_tree->is_region_root &&
            is_square_block(pc_tree->bsize) && blk_size>=16 && blk_size<=128 &&
            mi_col*MI_SIZE+blk_size<=cm->width && mi_row*MI_SIZE+blk_size<=cm->height &&
            pc_tree->blk_data && is_inter_block(&pc_tree->blk_data->mbmi,pc_tree->tree_type)) {
            const int64_t rd=pc_tree->no_split_rdc.rd_cost;
            const int64_t area=(int64_t)blk_size*blk_size;
            const unsigned cost_band=rd<0 ? 0u : rd<=(int64_t)RDCOST(full_lambda,16,area*40) ? 2u :
                rd<=(int64_t)RDCOST(full_lambda,16,area*96) ? 1u : 0u;
            const PictureParentControlSet *p=pcs->ppcs;
            if(cost_band && vkcf_close_split(pcs->scs->static_config.vkcf_session,p->vkcf_map,
                p->vkcf_pitch,p->vkcf_h,mi_col*MI_SIZE,mi_row*MI_SIZE,blk_size,p->temporal_layer_index,
                p->is_highest_layer,cost_band,pc_tree->blk_data->block_has_coeff))break;
        }
        // Stop only after all normative checks for the next optional split.
'@
Update-Source $path 'static void md_stage_0(PictureControlSet* pcs, ModeDecisionContext* ctx,' @'
// The reconstructed-reference probe owns the third plane in dual mode.
// Validate every 8x8 quadrant, including the edges of rectangular blocks.
static unsigned vkcf_recon_vote(const PictureParentControlSet* p,const ModeDecisionContext* ctx){
    const unsigned cells=p->vkcf_pitch*p->vkcf_h;
    if(!p->vkcf_map||!cells||3*cells+1>p->vkcf_capacity)return 0;
    const uint32_t *data=p->vkcf_map+2*cells;
    if((data[0]&~(60u|VKCF_MOMENTS_PRESENT|VKCF_MOMENTS_AUDIT))!=VKCF_RECON_TAG)return 0;
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    if(w<8||h<8||((x|y|w|h)&7u)||x+w>p->enhanced_pic->width||y+h>p->enhanced_pic->height||
       x+w>16*p->vkcf_pitch||y+h>16*p->vkcf_h)return 0;
    unsigned clean=1,zero=7;
    for(unsigned j=y/16;j<=(y+h-1)/16;j++)for(unsigned i=x/16;i<=(x+w-1)/16;i++){
        const unsigned bits=data[1+j*p->vkcf_pitch+i];
        unsigned need=15u;
        if(i==x/16 && (x&8))need&=10u;
        if(i==(x+w-1)/16 && ((x+w)&8))need&=5u;
        if(j==y/16 && (y&8))need&=12u;
        if(j==(y+h-1)/16 && ((y+h)&8))need&=3u;
        if((bits&need)!=need)return 0;
        clean&=((bits>>4)&need)==need;
        if((bits&(need<<8))!=(need<<8))zero&=~1u;
        if((bits&(need<<12))!=(need<<12))zero&=~2u;
        if((bits&(need<<16))!=(need<<16))zero&=~4u;
    }
    return 1u | (clean<<1) | ((data[0]&8u)>>1) | (zero<<3);
}
// Bits 10..15 are produced only for full 64x64 ME tiles in the local profile.
// All covered 8x8 quadrants have to agree. Intra and refinement decisions
// additionally require a whole 16x16 vote, including for rectangular blocks.
static unsigned vkcf_local_vote(const PictureParentControlSet* p,const ModeDecisionContext* ctx){
    if(p->vkcf_level!=56 || !p->vkcf_map || ctx->pd_pass!=PD_PASS_1 ||
       (!p->is_highest_layer && p->temporal_layer_index<1) ||
       ctx->av2x->e_mbd.tree_type==CHROMA_PART)return 0;
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    if(w<8||h<8||((x|y|w|h)&7u)||x+w>p->enhanced_pic->width||y+h>p->enhanced_pic->height||
       x+w>16*p->vkcf_pitch||y+h>16*p->vkcf_h)return 0;
    const uint32_t* grid=p->vkcf_map+p->vkcf_pitch*p->vkcf_h;
    unsigned flags=49;
    for(unsigned j=y/16;j<=(y+h-1)/16;j++)for(unsigned i=x/16;i<=(x+w-1)/16;i++){
        unsigned bits=(grid[j*p->vkcf_pitch+i]>>10)&63u;
        unsigned need=15u;
        if(w==8)need&=(x&8)?10u:5u;
        if(h==8)need&=(y&8)?12u:3u;
        if((bits&need)!=need)return 0;
        flags&=bits|1u;
    }
    return flags;
}
static void md_stage_0(PictureControlSet* pcs, ModeDecisionContext* ctx,
'@
Update-Source $path '                       uint32_t max_buffers) {
    void* profile_owner=pcs->scs->static_config.vkcf_session;' @'
                       uint32_t max_buffers,unsigned local_vote) {
    unsigned local_warp=0,local_compound=0;
    void* profile_owner=pcs->scs->static_config.vkcf_session;
'@
Update-Source $path '            if(recommendation){' @'
            if(local_vote && tot_processed_cand){
                const MB_MODE_INFO* local_m=&fast_candidate_array[cand_idx].mbmi;
                if(is_inter_mode(local_m->mode) && !local_m->skip_mode && !is_tip_ref_frame(local_m->ref_frame[0])){
                    if(local_m->mode==WARPMV || (local_m->motion_mode!=SIMPLE_TRANSLATION &&
                       local_m->motion_mode!=INTERINTRA)){
                        ++local_warp;
                        continue;
                    }
                    if((local_vote&64u) && tot_processed_cand>=((local_vote&128u)?2u:3u))continue;
                    if((local_vote&32u) && has_second_ref(local_m) && tot_processed_cand>=3){
                        ++local_compound;
                        continue;
                    }
                }
            }
            if(recommendation){
'@
Update-Source $path '    if(measure)for(unsigned group=0;group<32;group++)if(totals[group][0])' @'
    if(local_warp)vkcf_local_record(profile_owner,0,local_warp);
    if(local_compound)vkcf_local_record(profile_owner,3,local_compound);
    if(measure)for(unsigned group=0;group<32;group++)if(totals[group][0])
'@
Update-Source $path '    if (pcs->slice_type != I_SLICE && !skip_me) {' @'
    const unsigned recon_vote=pcs->ppcs->vkcf_level==56 && vkcf_fast_layer && ctx->pd_pass==PD_PASS_1 &&
        !skip_me && pcs->slice_type!=I_SLICE && !intra_region_blk && pc_tree->tree_type!=CHROMA_PART ?
        vkcf_recon_vote(pcs->ppcs,ctx):0;
    const unsigned plan_rank=pcs->ppcs->vkcf_level==56 && vkcf_fast_layer && ctx->pd_pass==PD_PASS_1 &&
        !skip_me && pcs->slice_type!=I_SLICE && !intra_region_blk && pc_tree->tree_type!=CHROMA_PART ?
        vkcf_plan_pd1(pcs->scs->static_config.vkcf_session,pcs->ppcs->vkcf_map,pcs->ppcs->vkcf_pitch,
                      pcs->ppcs->vkcf_h,ctx->blk_org_x,ctx->blk_org_y,ctx->blk_geom->bwidth,
                      ctx->blk_geom->bheight,pcs->ppcs->temporal_layer_index,pcs->ppcs->is_highest_layer):0;
    if(recon_vote){
        void* session=pcs->scs->static_config.vkcf_session;
        vkcf_recon_used(session,0);
        unsigned requested=(recon_vote&6u)?3u:1u;
        if(requested&~vkcf_vector_class)vkcf_recon_used(session,1);
        vkcf_vector_class|=requested;
    }
    if(plan_rank)vkcf_vector_class|=plan_rank==3?3u:1u;
    if (pcs->slice_type != I_SLICE && !skip_me) {
'@
Update-Source $path '    bool vkcf_inter_only=false;' @'
    const unsigned local_vote=(pcs->slice_type!=I_SLICE && !intra_region_blk ?
        vkcf_local_vote(owner_vkcf,ctx):0) |
        (plan_rank?(17u|(plan_rank>=2?96u:0u)|(plan_rank==3?128u:0u)):0u) | (recon_vote?(49u|((recon_vote&6u)?64u:0u)|((recon_vote&2u)?128u:0u)):0u);
    const bool local_inter=(local_vote&16u) && vkcf_fast_layer;
    bool vkcf_inter_only=false;
'@
Update-Source $path '(owner_vkcf->vkcf_level==17 || vkcf_vector_class)' '(owner_vkcf->vkcf_level==17 || vkcf_vector_class || local_inter)'
Update-Source $path '(vkcf_vector_class || owner_vkcf->vkcf_map[' '(vkcf_vector_class || local_inter || owner_vkcf->vkcf_map['
Update-Source $path '            vkcf_inter_only=true;' @'
            if(local_inter && !vkcf_vector_class && ctx->md_stage_1_count[CAND_CLASS_0] && ctx->md_stage_0_count[CAND_CLASS_0])
                vkcf_local_record(detail_owner,1,1);
            vkcf_inter_only=true;
'@
Update-Source $path '                       buffer_count_for_curr_class);' '                       buffer_count_for_curr_class,local_vote);'
Update-Source $path '(pcs->ppcs->vkcf_level >= 13 && pcs->ppcs->is_highest_layer)' @'
(pcs->ppcs->vkcf_level >= 13 && (pcs->ppcs->is_highest_layer ||
         ((local_vote&32u) && vkcf_fast_layer && (ctx->mds0_best_class_it==CAND_CLASS_1 || ctx->mds0_best_class_it==CAND_CLASS_2))))
'@
Update-Source $path '        if (side >= 32 && pc_tree->tree_type != CHROMA_PART) {' @'
        const bool recon_refine=(recon_vote&6u) &&
            (ctx->mds0_best_class_it==CAND_CLASS_1||ctx->mds0_best_class_it==CAND_CLASS_2);
        if ((side >= 32 || recon_refine) && pc_tree->tree_type != CHROMA_PART &&
            !vkcf_review(pcs->scs->static_config.vkcf_session,2,pcs->ppcs->temporal_layer_index)) {
            if(recon_refine && side<32)vkcf_recon_used(detail_owner,2);
'@
Update-Source $path '            ctx->md_stage_1_total_count = 1;
            ctx->perform_mds1 = 0;' @'
            if(!pcs->ppcs->is_highest_layer && (local_vote&32u))vkcf_local_record(detail_owner,2,1);
            ctx->md_stage_1_total_count = 1;
            ctx->perform_mds1 = 0;
'@
