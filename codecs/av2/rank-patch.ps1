param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
Update-Source $path 'static void md_stage_0(PictureControlSet* pcs, ModeDecisionContext* ctx,' @'
// Local to one invocation of md_encode_block. Candidate buffers rotate, so
// mark the original fast-array position, never a temporary buffer index.
typedef struct VkcfRankTrace {
    unsigned mode, mask, trials[4], rejected[4],translations;
    uint64_t best_translation;
    uint8_t tag[512];
} VkcfRankTrace;

static unsigned vkcf_blend_mask(const PictureParentControlSet* p,const ModeDecisionContext* ctx,
                                const MB_MODE_INFO* m){
    const unsigned nx=(p->vkcf_pitch+3)/4,tiles=nx*((p->vkcf_h+3)/4);
    const unsigned cells=p->vkcf_pitch*p->vkcf_h;
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    if(!p->vkcf_map || !tiles || cells<=11*tiles || p->vkcf_capacity<2*cells ||
       w*h<=1024 || w<16 || h<16 || x+w>p->enhanced_pic->width || y+h>p->enhanced_pic->height ||
       x+w>nx*64 || y+h>(p->vkcf_h+3)/4*64 || ctx->num_total_refs_md<2 || ctx->num_total_refs_md>7)return 0;
    unsigned mask=0x1fffffu;
    for(unsigned j=y/64;j<=(y+h-1)/64 && mask;j++)for(unsigned i=x/64;i<=(x+w-1)/64;i++){
        const unsigned tile=j*nx+i;
        mask&=p->vkcf_map[10*tiles+tile];
        if(m)for(unsigned k=0;k<2;k++){
            unsigned v=p->vkcf_map[tiles+7*tile+(unsigned)m->ref_frame[k]];
            if(v==UINT32_MAX || abs((int)(v&511)-256-m->mv[k].as_mv.col)>8 ||
               abs((int)((v>>9)&511)-256-m->mv[k].as_mv.row)>8)return 0;
        }
    }
    return mask;
}
static unsigned vkcf_weak_refs(const PictureParentControlSet* p,const ModeDecisionContext* ctx){
    const unsigned nx=(p->vkcf_pitch+3)/4,ny=(p->vkcf_h+3)/4,tiles=nx*ny;
    const unsigned cells=p->vkcf_pitch*p->vkcf_h;
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    if(!p->vkcf_map || !tiles || cells<=11*tiles || p->vkcf_capacity<2*cells ||
       w<16 || h<16 || x+w>p->enhanced_pic->width || y+h>p->enhanced_pic->height ||
       x+w>nx*64 || y+h>ny*64 || ctx->num_total_refs_md<2 || ctx->num_total_refs_md>7)return 0;
    const uint32_t* words=p->vkcf_map+10*tiles;
    unsigned mask=127;
    for(unsigned j=y/32;j<=(y+h-1)/32 && mask;j++)for(unsigned i=x/32;i<=(x+w-1)/32;i++){
        unsigned q=(i&1)+2*(j&1);
        mask&=words[(j/2)*nx+i/2]>>(8*q);
    }
    return mask;
}

static void md_stage_0(PictureControlSet* pcs, ModeDecisionContext* ctx,
'@
Update-Source $path '                       uint32_t max_buffers,unsigned local_vote) {' '                       uint32_t max_buffers,unsigned local_vote,VkcfRankTrace* rank) {'
Update-Source $path '    uint32_t fast_candidate_total_count;
    set_md_stage(ctx, MD_STAGE_0);' @'
    VkcfRankTrace trace;
    trace.mode=pcs->ppcs->vkcf_level==56 && ctx->pd_pass==PD_PASS_1 && ctx->hbd_md &&
        pcs->slice_type!=I_SLICE && ctx->av2x->e_mbd.tree_type!=CHROMA_PART ?
        vkcf_rank_policy(detail_owner):0;
    if(trace.mode>=13){
        if(intra_region_blk || pc_tree->is_region_root || ctx->inter_mode_cache[0] ||
           svt_av2_is_lossless_segment(pcs,ctx->blk_ptr->segment_id))trace.mode=0;
        trace.translations=0;
        trace.best_translation=UINT64_MAX;
    }else if(!pcs->ppcs->is_highest_layer && pcs->ppcs->temporal_layer_index<3)trace.mode=0;
    if(trace.mode){
        trace.mask=trace.mode>=9 && trace.mode<=12?vkcf_blend_mask(pcs->ppcs,ctx,NULL):vkcf_weak_refs(pcs->ppcs,ctx);
        if(!trace.mask)trace.mode=0;
        else{
            memset(trace.trials,0,sizeof(trace.trials));
            memset(trace.rejected,0,sizeof(trace.rejected));
            if(!(trace.mode&1))memset(trace.tag,0,sizeof(trace.tag));
        }
    }
    uint32_t fast_candidate_total_count;
    set_md_stage(ctx, MD_STAGE_0);
'@
Update-Source $path '                       buffer_count_for_curr_class,local_vote);' '                       buffer_count_for_curr_class,local_vote,trace.mode?&trace:NULL);'
Update-Source $path '    uint64_t gate_translation=UINT64_MAX;' @'
    uint64_t gate_translation=UINT64_MAX;
    uint64_t rank_best=UINT64_MAX;
    // One history per class, reference and warp family. Never suppress the
    // first attempt. A survivor protects the family for this entire class.
    unsigned warp_failed=0, warp_survived=0;
'@
Update-Source $path '            bool gate_trial=false;' @'
            unsigned rank_tag=0;
            if(rank && rank->mode<=8 && cand_idx<sizeof(rank->tag) && tot_processed_cand>=2 &&
               (gate_class==CAND_CLASS_1 || gate_class==CAND_CLASS_2)){
                const MB_MODE_INFO* m=&fast_candidate_array[cand_idx].mbmi;
                unsigned a=(unsigned)m->ref_frame[0],b=(unsigned)m->ref_frame[1];
                if(is_inter_mode(m->mode) && !m->skip_mode && !m->use_intrabc[0] && !m->bawp_flag[0] &&
                   a<(unsigned)ctx->num_total_refs_md && !is_tip_ref_frame(m->ref_frame[0])){
                    const bool weak=(rank->mask>>a)&1u;
                    if(has_second_ref(m)){
                        if(b<(unsigned)ctx->num_total_refs_md && !is_tip_ref_frame(m->ref_frame[1])){
                            const bool other=(rank->mask>>b)&1u;
                            if(weak || other)rank_tag=(weak && other)?4u:3u;
                        }
                    }else if(weak && m->ref_frame[1]==NONE_FRAME){
                        rank_tag=m->mode==WARPMV || m->motion_mode!=SIMPLE_TRANSLATION?2u:1u;
                    }
                    // Guarded policies retain mixed pairs, and require an
                    // actual, surviving predictor in this class with small
                    // measured error before trusting the GPU ranking.
                    if(rank->mode>=5 && (rank_tag==3 ||
                       rank_best>(uint64_t)gate_area*(rank->mode>=7?4u:1u)))rank_tag=0;
                    if(rank_tag){
                        rank->trials[rank_tag-1]++;
                        if(rank->mode&1u)continue;
                        rank->tag[cand_idx]=(uint8_t)rank_tag;
                    }
                }
            }
            bool gate_trial=false;
'@
Update-Source $path '            if(gate_trial){' @'
            if(warp_bit && !rank_tag){
                if(rejected)warp_failed|=warp_bit;
                else warp_survived|=warp_bit;
            }
            if(rank && rank->mode>=13 && rank->mode<=16 && !rejected && !rank_tag &&
               (gate_class==CAND_CLASS_1 || gate_class==CAND_CLASS_2)){
                const MB_MODE_INFO* m=&cand->mbmi;
                const unsigned ref=(unsigned)m->ref_frame[0];
                if((m->mode==NEARMV || m->mode==NEWMV) && ref<7 && m->ref_frame[1]==NONE_FRAME &&
                   !m->skip_mode && !m->bawp_flag[0] && !m->refinemv_flag && !m->use_intrabc[0] &&
                   m->motion_mode==SIMPLE_TRANSLATION){
                    const unsigned limit=rank->mode>=15?32u:12u;
                    if(cand_bf->luma_fast_dist<=(uint64_t)limit*gate_area)
                        rank->translations|=1u<<ref;
                    rank->best_translation=MIN(rank->best_translation,cand_bf->luma_fast_dist);
                }
            }
            if(rank_tag && rejected)rank->rejected[rank_tag-1]++;
            if(rank && !rejected && !rank_tag && is_inter_mode(cand->mbmi.mode))
                rank_best=MIN(rank_best,cand_bf->luma_fast_dist);
            if(gate_trial){
'@
Update-Source $path '    ModeDecisionCandidateBuffer* cand_bf = cand_bf_ptr_array[candidate_index];
    blk_ptr->mds0_intra_dist             = ctx->mds0_best_intra_dist;' @'
    ModeDecisionCandidateBuffer* cand_bf = cand_bf_ptr_array[candidate_index];
    if(trace.mode){
        unsigned winner=0;
        if(!(trace.mode&1u)){
            const uintptr_t start=(uintptr_t)ctx->fast_cand_array;
            const uintptr_t address=(uintptr_t)cand_bf->cand;
            const uintptr_t delta=address-start;
            const uintptr_t idx=delta/sizeof(ModeDecisionCandidate);
            if(address<start || delta%sizeof(ModeDecisionCandidate) || idx>=fast_candidate_total_count)winner=5;
            else if(idx<sizeof(trace.tag))winner=trace.tag[idx];
        }
        vkcf_rank_record(detail_owner,pcs->ppcs->temporal_layer_index,winner,trace.trials,trace.rejected);
    }
    blk_ptr->mds0_intra_dist             = ctx->mds0_best_intra_dist;
'@
