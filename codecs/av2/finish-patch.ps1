param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
Update-Source $path '    if(detail)md_ticks[2]=vkcf_me_clock();' @'
    // A GPU vote alone cannot bypass refinement. Require an actual
    // reconstructed-reference fast winner with a lead over every survivor.
    unsigned finish_mode=0,finish_count=0,finish_vote=0;
    uint64_t finish_start=0;
    const ModeDecisionCandidate* finish_cand=NULL;
    if(pcs->ppcs->vkcf_level==56 && ctx->pd_pass==PD_PASS_1 && ctx->hbd_md &&
       pcs->slice_type!=I_SLICE && !intra_region_blk && !pc_tree->is_region_root &&
       pc_tree->tree_type!=CHROMA_PART && !ctx->inter_mode_cache[0] &&
       ctx->perform_mds1 && ctx->md_stage_1_total_count>1 &&
       (ctx->mds0_best_class_it==CAND_CLASS_1 || ctx->mds0_best_class_it==CAND_CLASS_2) &&
       ctx->md_stage_1_count[ctx->mds0_best_class_it] &&
       ctx->cand_buff_indices[ctx->mds0_best_class_it][0]==ctx->mds0_best_idx &&
       !svt_av2_is_lossless_segment(pcs,ctx->blk_ptr->segment_id)){
        finish_mode=vkcf_finish_policy(detail_owner);
        if(finish_mode>=5)finish_mode=0;
        if(finish_mode){
            const PictureParentControlSet* p=pcs->ppcs;
            const unsigned fast=finish_mode>=3;
            const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
            const unsigned nx=(p->vkcf_pitch+3)/4,ny=(p->vkcf_h+3)/4,tiles=nx*ny;
            const unsigned cells=p->vkcf_pitch*p->vkcf_h;
            const ModeDecisionCandidateBuffer* first=cand_bf_ptr_array[ctx->mds0_best_idx];
            const MB_MODE_INFO* m=&first->cand->mbmi;
            const unsigned a=(unsigned)m->ref_frame[0],b=(unsigned)m->ref_frame[1];
            const uint64_t cost=*first->fast_cost;
            if(p->vkcf_map && tiles && cells>14*tiles && p->vkcf_capacity>=2*cells &&
               w>=16 && h>=16 && x+w<=p->enhanced_pic->width && y+h<=p->enhanced_pic->height &&
               x+w<=nx*64 && y+h<=ny*64 && ctx->num_total_refs_md>0 && ctx->num_total_refs_md<=7 &&
               (p->is_highest_layer || p->temporal_layer_index>=(fast?1:2)) &&
               a<(unsigned)ctx->num_total_refs_md && !is_tip_ref_frame(m->ref_frame[0]) &&
               (m->ref_frame[1]==NONE_FRAME || (b<(unsigned)ctx->num_total_refs_md && !is_tip_ref_frame(m->ref_frame[1]))) &&
               is_inter_mode(m->mode) && !m->use_intrabc[0] && m->motion_mode==SIMPLE_TRANSLATION &&
               !m->bawp_flag[0] && !m->refinemv_flag && !ctx->shut_fast_rate &&
               cost<MAX_CU_COST && first->luma_fast_dist<=(uint64_t)w*h*(fast?256u:64u)){
                unsigned agreement=127;
                for(unsigned j=y/32;j<=(y+h-1)/32 && agreement;j++)
                    for(unsigned i=x/32;i<=(x+w-1)/32;i++)
                        agreement&=p->vkcf_map[11*tiles+(j/2)*nx+i/2]>>(8*((i&1)+2*(j&1)));
                const unsigned refs=(1u<<a)|(m->ref_frame[1]==NONE_FRAME?0u:(1u<<b));
                if(fast?(agreement&refs)!=0:(agreement&refs)==refs){
                    uint64_t second=UINT64_MAX;
                    for(unsigned k=0;k<CAND_CLASS_TOTAL;k++)
                        for(unsigned i=0;i<ctx->md_stage_1_count[k];i++){
                            unsigned idx=ctx->cand_buff_indices[k][i];
                            if(idx!=ctx->mds0_best_idx)second=MIN(second,*cand_bf_ptr_array[idx]->fast_cost);
                        }
                    // Difference form avoids overflow and preserves ties.
                    if(second>cost && second-cost>=(cost>>(fast?4:2))){
                        finish_vote=1;
                        finish_count=ctx->md_stage_1_total_count;
                        finish_cand=first->cand;
                        if(finish_mode&1u){
                            for(unsigned k=0;k<CAND_CLASS_TOTAL;k++)
                                ctx->md_stage_1_count[k]=k==ctx->mds0_best_class_it;
                            ctx->md_stage_1_total_count=1;
                            ctx->perform_mds1=0;
                        }else finish_start=vkcf_me_clock();
                    }
                }
            }
        }
    }
    if(detail)md_ticks[2]=vkcf_me_clock();
'@
Update-Source $path '    if(spatial_candidates){' @'
    if(finish_mode){
        vkcf_finish_record(detail_owner,pcs->ppcs->temporal_layer_index,finish_vote,finish_count,
            finish_vote && cand_bf->cand!=finish_cand,finish_start?vkcf_me_clock()-finish_start:0);
    }
    if(spatial_candidates){
'@
