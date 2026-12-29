param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
Update-Source $path 'static unsigned vkcf_weak_refs(const PictureParentControlSet* p,const ModeDecisionContext* ctx){' @'
typedef struct VkcfEarlyRefs {
    unsigned policy, proposed, filtered, groups, protected_refs;
} VkcfEarlyRefs;
// Run after the stock reference filter, before the deferred subpel and
// predictive searches. Never remove the last surviving ref of a group.
static void vkcf_early_refs(const PictureParentControlSet* p,ModeDecisionContext* ctx,VkcfEarlyRefs* trace){
    const unsigned nx=(p->vkcf_pitch+3)/4,ny=(p->vkcf_h+3)/4,tiles=nx*ny;
    const unsigned cells=p->vkcf_pitch*p->vkcf_h;
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    const unsigned refs=ctx->num_total_refs_md;
    if(!p->vkcf_map || !tiles || cells<=14*tiles || p->vkcf_capacity<2*cells ||
       refs<2 || refs>7 || w<16 || h<16 || x+w>p->enhanced_pic->width ||
       y+h>p->enhanced_pic->height || x+w>64*nx || y+h>64*ny || ctx->shut_fast_rate)return;
    unsigned mask=(1u<<refs)-1u;
    for(unsigned j=y/32;j<=(y+h-1)/32 && mask;j++)for(unsigned i=x/32;i<=(x+w-1)/32;i++){
        const unsigned q=(i&1)+2*(j&1);
        mask&=p->vkcf_map[11*tiles+(j/2)*nx+i/2]>>(8*q);
    }
    // Preserve the closest reference, plus the second one for policy 1.
    mask&=trace->policy<=2?~3u:~1u;
    if(!mask)return;
    trace->proposed=mask;
    // A close full-pel result on reconstructed pixels overrides the GPU.
    const MeCandidate* me=p->pa_me_data->me_results[ctx->me_sb_addr];
    uint32_t cost[7],best=UINT32_MAX;
    for(unsigned r=0;r<refs;r++){
        cost[r]=ctx->best_fp_mvp_dist[r];
        if(svt_aom_is_me_data_present(ctx->me_cand_offset,me,r))cost[r]=MIN(cost[r],ctx->fp_me_dist[r]);
        best=MIN(best,cost[r]);
    }
    const uint64_t guard=(uint64_t)best+best/(trace->policy<=2?8:16)+w*h/64;
    for(unsigned r=0;r<refs;r++)if(cost[r]==UINT32_MAX || cost[r]<=guard)mask&=~(1u<<r);
    trace->protected_refs=trace->proposed&~mask;
    if(!mask)return;
    for(unsigned g=0;g<TOT_INTER_GROUP;g++){
        unsigned active=0;
        for(unsigned r=0;r<refs;r++)if(ctx->ref_filtering_res[g][r].do_ref)active|=1u<<r;
        if(!(active&~mask))continue;
        for(unsigned r=0;r<refs;r++)if((active&mask)&(1u<<r)){
            ++trace->groups;
            trace->filtered|=1u<<r;
            if(trace->policy&1u)ctx->ref_filtering_res[g][r].do_ref=0;
        }
    }
}
static unsigned vkcf_weak_refs(const PictureParentControlSet* p,const ModeDecisionContext* ctx){
'@
Update-Source $path '    unsigned search_class=vkcf_vector_class;' @'
    VkcfEarlyRefs early_refs={0};
    unsigned search_class=vkcf_vector_class;
'@
Update-Source $path '            // ME sub-pel search for the unpruned references' @'
            if(pcs->ppcs->vkcf_level==56 && ctx->pd_pass==PD_PASS_1 && ctx->hbd_md &&
               !intra_region_blk && pc_tree->tree_type!=CHROMA_PART && !pc_tree->is_region_root &&
               !ctx->inter_mode_cache[0] && !svt_av2_is_lossless_segment(pcs,ctx->blk_ptr->segment_id)){
                early_refs.policy=vkcf_early_policy(detail_owner);
                if(early_refs.policy)vkcf_early_refs(pcs->ppcs,ctx,&early_refs);
            }
            // ME sub-pel search for the unpruned references
'@
Update-Source $path '    if(angle.mode && angle.trials){' @'
    if(early_refs.proposed){
        const MB_MODE_INFO* m=&cand_bf->cand->mbmi;
        unsigned winners=0;
        if(is_inter_mode(m->mode) && !m->use_intrabc[0] && !is_tip_ref_frame(m->ref_frame[0])){
            for(unsigned i=0;i<2;i++){
                unsigned r=(unsigned)m->ref_frame[i];
                if(r<7)winners|=1u<<r;
            }
        }
        vkcf_early_record(detail_owner,pcs->ppcs->temporal_layer_index,early_refs.proposed,early_refs.protected_refs,
                          early_refs.filtered,early_refs.groups,winners);
    }
    if(angle.mode && angle.trials){
'@
