param([string]$AV2)
$f="$AV2/Source/Lib/Codec/product_coding_loop.c"
Update-Source $f 'static void read_refine_me_mvs(PictureControlSet* pcs, ModeDecisionContext* ctx) {' @'
#include "vkcf_hooks.h"
// Reuse the already evaluated full-pel prediction only for references
// approved by every intersected 64x64 tile on the current picture.
static unsigned vkcf_precision_mask(PictureControlSet* pcs, ModeDecisionContext* ctx) {
    const PictureParentControlSet* owner=pcs->ppcs;
    unsigned mode=owner->vkcf_level;
    if(mode==42 || mode==43)mode=40;
    if(mode>=54 && mode<=57)mode=39;
    if((mode!=39 && mode!=40) || ctx->pd_pass!=PD_PASS_1 || ctx->num_total_refs_md>7 ||
       (!owner->is_highest_layer && (mode==39 || owner->temporal_layer_index<2)))return 0;
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y;
    const unsigned w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    if(w<32 || h<32 || x+w>owner->vkcf_pitch*16 || y+h>owner->vkcf_h*16)return 0;
    const unsigned stride=(owner->vkcf_pitch+3)/4;
    unsigned mask=127;
    for(unsigned j=y/64;j<=(y+h-1)/64;j++)
        for(unsigned i=x/64;i<=(x+w-1)/64;i++)
            mask&=owner->vkcf_map[j*stride+i]>>(mode==40?8:0);
    if(mask && vkcf_review(pcs->scs->static_config.vkcf_session,3,owner->temporal_layer_index))return 0;
    return mask;
}
static void read_refine_me_mvs(PictureControlSet* pcs, ModeDecisionContext* ctx) {
    const unsigned vkcf_immediate=vkcf_precision_mask(pcs,ctx);
'@
Update-Source $f '                ctx->post_subpel_me_mv_cost[ref] = md_subpel_search(SPEL_ME, pcs, ctx, md_subpel_me_ctrls, ref, &me_mv);' @'
                MdSubPelSearchCtrls local_ctrls=md_subpel_me_ctrls;
                if(ref<7 && (vkcf_immediate & (1u<<ref)) && local_ctrls.max_precision!=FULL_PEL) {
                    local_ctrls.max_precision=FULL_PEL;
                    vkcf_av2_tree(pcs->scs->static_config.vkcf_session,UINT32_MAX-1);
                }
                ctx->post_subpel_me_mv_cost[ref] = md_subpel_search(SPEL_ME, pcs, ctx, local_ctrls, ref, &me_mv);
'@
Update-Source $f 'static void md_subpel_me_unpruned_refs(PictureControlSet* pcs, ModeDecisionContext* ctx) {' @'
static void md_subpel_me_unpruned_refs(PictureControlSet* pcs, ModeDecisionContext* ctx) {
    const unsigned vkcf_mask=vkcf_precision_mask(pcs,ctx);
'@
$site=@'
            svt_aom_is_valid_unipred_ref(ctx, PRED_ME_GROUP, ref);
        if (used) {
'@
Update-Source $f $site @'
            svt_aom_is_valid_unipred_ref(ctx, PRED_ME_GROUP, ref);
        const bool reuse=used && ref<7 && (vkcf_mask & (1u<<ref)) &&
            ctx->post_subpel_me_mv_cost[ref]!=UINT32_MAX;
        if(reuse)vkcf_av2_tree(pcs->scs->static_config.vkcf_session,UINT32_MAX-1);
        if (used && !reuse) {
'@
