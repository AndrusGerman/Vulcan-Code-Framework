param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
Copy-Item "$PSScriptRoot/spatial-margin.h" "$AV2/Source/API/vkcf_spatial_margin.h"
Update-Source $path 'static unsigned vkcf_spatial_vote(const PictureParentControlSet* p,const ModeDecisionContext* ctx,unsigned* motion){' @'
#include "vkcf_spatial_margin.h"
static unsigned vkcf_spatial_vote(const PictureParentControlSet* p,const ModeDecisionContext* ctx,unsigned* motion){
'@
Update-Source $path '    uint64_t best_md_stage_cost = (uint64_t)~0;
    ctx->mds0_best_idx' @'
    // Fold the measured reconstructed motion cost into the GPU spatial
    // estimate. A non-empty inter class is mandatory before dropping intra.
    const unsigned margin_policy=owner_vkcf->vkcf_level==56 && !vkcf_inter_only &&
        ctx->pd_pass==PD_PASS_1 && !skip_me && pcs->slice_type!=I_SLICE && ctx->hbd_md &&
        !intra_region_blk && !pc_tree->is_region_root && pc_tree->tree_type!=CHROMA_PART &&
        !ctx->inter_mode_cache[0] && ctx->md_stage_0_count[CAND_CLASS_0] &&
        ctx->md_stage_1_count[CAND_CLASS_0] &&
        ((ctx->md_stage_0_count[CAND_CLASS_1] && ctx->md_stage_1_count[CAND_CLASS_1]) ||
         (ctx->md_stage_0_count[CAND_CLASS_2] && ctx->md_stage_1_count[CAND_CLASS_2])) ?
        vkcf_margin_policy(detail_owner):0;
    unsigned margin_grade=0,margin_candidates=0;
    const unsigned margin_eligible=margin_policy && !svt_av2_is_lossless_segment(pcs,ctx->blk_ptr->segment_id) &&
       ctx->blk_org_x+ctx->blk_geom->bwidth<=owner_vkcf->enhanced_pic->width &&
       ctx->blk_org_y+ctx->blk_geom->bheight<=owner_vkcf->enhanced_pic->height;
    if(margin_eligible && owner_vkcf->is_highest_layer && owner_vkcf->temporal_layer_index>=5){
        margin_grade=vkcf_spatial_margin(owner_vkcf->vkcf_map,owner_vkcf->vkcf_capacity,
            owner_vkcf->vkcf_pitch,owner_vkcf->vkcf_h,ctx->blk_org_x,ctx->blk_org_y,
            ctx->blk_geom->bwidth,ctx->blk_geom->bheight,MIN(ctx->md_me_dist,ctx->md_pme_dist));
        if(margin_grade>=(margin_policy>=7?2u:3u-(margin_policy-1u)/2u)){
            margin_candidates=ctx->md_stage_0_count[CAND_CLASS_0];
            if(margin_policy&1u){
                vkcf_inter_only=true;
                ctx->md_stage_1_count[CAND_CLASS_0]=0;
                ctx->md_stage_1_count[CAND_CLASS_5]=0;
            }
        }
    }
    uint64_t best_md_stage_cost = (uint64_t)~0;
    ctx->mds0_best_idx
'@
Update-Source $path 'if((spatial_candidates || gate_candidates) &&' 'if((spatial_candidates || gate_candidates || margin_candidates) &&'
Update-Source $path '            buffer_start_idx += buffer_count_for_curr_class; //for next iteration.' @'
            if(margin_eligible && !margin_candidates && cand_class_it==CAND_CLASS_0 &&
               ctx->md_stage_1_count[CAND_CLASS_0] && best_md_stage_cost<MAX_CU_COST &&
               ctx->blk_org_x+ctx->blk_geom->bwidth<=(owner_vkcf->enhanced_pic->width/64)*64 &&
               ctx->blk_org_y+ctx->blk_geom->bheight<=(owner_vkcf->enhanced_pic->height/64)*64){
                const unsigned reverse=vkcf_motion_margin(owner_vkcf->vkcf_map,owner_vkcf->vkcf_capacity,
                    owner_vkcf->vkcf_pitch,owner_vkcf->vkcf_h,ctx->blk_org_x,ctx->blk_org_y,
                    ctx->blk_geom->bwidth,ctx->blk_geom->bheight,MIN(ctx->md_me_dist,ctx->md_pme_dist),
                    ctx->mds0_best_intra_dist);
                if(reverse)margin_grade=reverse;
                const unsigned layer=owner_vkcf->temporal_layer_index;
                const unsigned minimum=margin_policy>=7?(layer<=2?4u:layer==3?5u:6u):6u-(margin_policy-1u)/2u;
                if(reverse>=minimum){
                    for(unsigned k=CAND_CLASS_1;k<=CAND_CLASS_2;k++){
                        if(ctx->md_stage_1_count[k])margin_candidates+=ctx->md_stage_0_count[k];
                        if(margin_policy&1u)ctx->md_stage_1_count[k]=0;
                    }
                }
            }
            buffer_start_idx += buffer_count_for_curr_class; //for next iteration.
'@
Update-Source $path '            md_stage_0(pcs,
                       ctx,
                       cand_bf_ptr_array_base,' @'
            const bool time_motion=margin_candidates && margin_grade>=4 &&
                (cand_class_it==CAND_CLASS_1 || cand_class_it==CAND_CLASS_2);
            if(time_motion)spatial_start=vkcf_me_clock();
            md_stage_0(pcs,
                       ctx,
                       cand_bf_ptr_array_base,
'@
Update-Source $path '            if(spatial_start && cand_class_it==CAND_CLASS_0)spatial_ns=vkcf_me_clock()-spatial_start;' @'
            if(spatial_start && (cand_class_it==CAND_CLASS_0 || time_motion))spatial_ns+=vkcf_me_clock()-spatial_start;
'@
Update-Source $path '    if(gate_candidates){' @'
    if(margin_policy){
        vkcf_margin_record(detail_owner,owner_vkcf->temporal_layer_index,margin_grade,margin_candidates,
            !is_inter_mode(cand_bf->cand->mbmi.mode),spatial_ns);
    }
    if(gate_candidates){
'@
