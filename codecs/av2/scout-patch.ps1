param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
Copy-Item "$PSScriptRoot/scout.h" "$AV2/Source/API/vkcf_scout.h"
Update-Source $path 'static void read_refine_me_mvs(PictureControlSet* pcs, ModeDecisionContext* ctx, void* timing_owner) {' @'
#include "vkcf_scout.h"
typedef struct VkcfScout {
    unsigned mode,mask,grades[7],flags[7];
    uint64_t elapsed[7];
} VkcfScout;
static void read_refine_me_mvs(PictureControlSet* pcs, ModeDecisionContext* ctx, void* timing_owner,VkcfScout* scout) {
'@
Update-Source $path '            // TODO: Update search funcs to use int32_t mv components
            if (do_me_refinement) {' @'
            // Keep the inherited vector and its measured full-pel cost in
            // the race. Only suppress extra searches for the chosen refs.
            unsigned grade=0,selected=0;
            const Mv scout_initial=me_mv;
            if(scout->mode && ref<7 && (do_me_refinement || (do_subpel && md_subpel_me_ctrls.max_precision!=FULL_PEL))){
                const PictureParentControlSet* p=pcs->ppcs;
                grade=vkcf_scout_grade(p->vkcf_map,p->vkcf_capacity,p->vkcf_pitch,p->vkcf_h,ctx->blk_org_x,
                    ctx->blk_org_y,blk_geom->bwidth,blk_geom->bheight,ref,me_mv.x,me_mv.y);
                selected=vkcf_scout_select(scout->mode,grade,p->temporal_layer_index,ref);
            }
            const unsigned cut=selected && (scout->mode&1u);
            const uint64_t scout_start=grade && !(scout->mode&1u)?vkcf_me_clock():0;
            if (do_me_refinement && !cut) {
'@
Update-Source $path '                MdSubPelSearchCtrls local_ctrls=md_subpel_me_ctrls;' @'
                MdSubPelSearchCtrls local_ctrls=md_subpel_me_ctrls;
                if(cut)local_ctrls.max_precision=FULL_PEL;
'@
Update-Source $path '            // Copy ME MV after subpel' @'
            if(grade){
                scout->mask|=1u<<ref;
                scout->grades[ref]=grade;
                scout->flags[ref]=selected | (do_me_refinement?2u:0u) |
                    (do_subpel && md_subpel_me_ctrls.max_precision!=FULL_PEL && !(vkcf_immediate&(1u<<ref))?4u:0u) |
                    (scout_initial.as_int!=me_mv.as_int?8u:0u);
                scout->elapsed[ref]=scout_start?vkcf_me_clock()-scout_start:0;
            }
            // Copy ME MV after subpel
'@
Update-Source $path '    VkcfEarlyRefs early_refs={0};' @'
    VkcfScout scout;
    scout.mode=scout.mask=0;
    VkcfEarlyRefs early_refs={0};
'@
Update-Source $path '        read_refine_me_mvs(pcs, ctx, profile_setup ? detail_owner : NULL);' @'
        const PictureParentControlSet* scout_pic=pcs->ppcs;
        if(scout_pic->vkcf_level==56 && scout_pic->temporal_layer_index>0 && ctx->pd_pass==PD_PASS_1 &&
           ctx->hbd_md && !intra_region_blk && pc_tree->tree_type!=CHROMA_PART && !ctx->inter_mode_cache[0] &&
           !ctx->md_subpel_me_ctrls.skip_pruned_refs && ctx->num_total_refs_md<=7 &&
           ctx->blk_geom->bwidth*ctx->blk_geom->bheight>1024 &&
           ctx->blk_org_x+ctx->blk_geom->bwidth<=scout_pic->enhanced_pic->width &&
           ctx->blk_org_y+ctx->blk_geom->bheight<=scout_pic->enhanced_pic->height &&
           !svt_av2_is_lossless_segment(pcs,ctx->blk_ptr->segment_id))
            scout.mode=vkcf_scout_policy(detail_owner);
        read_refine_me_mvs(pcs, ctx, profile_setup ? detail_owner : NULL,&scout);
'@
Update-Source $path '    if(early_refs.proposed){' @'
    if(scout.mask){
        const MB_MODE_INFO* m=&cand_bf->cand->mbmi;
        for(unsigned r=0;r<7;r++)if(scout.mask&(1u<<r)){
            const unsigned won=is_inter_mode(m->mode) && !m->use_intrabc[0] &&
                !is_tip_ref_frame(m->ref_frame[0]) && (m->ref_frame[0]==(int)r || m->ref_frame[1]==(int)r);
            vkcf_scout_record(detail_owner,pcs->ppcs->temporal_layer_index,scout.grades[r],scout.flags[r],
                won,scout.elapsed[r]);
        }
    }
    if(early_refs.proposed){
'@
