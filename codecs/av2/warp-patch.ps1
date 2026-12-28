param([string]$AV2)
$path="$AV2/Source/Lib/Codec/mode_decision.c"
Update-Source $path 'static void av2_inject_warp_candidates(PictureControlSet* pcs, ModeDecisionContext* ctx, uint32_t* cand_total_cnt) {' @'
#include "vkcf_hooks.h"
// A partial, uncovered, or inconsistent tile vetoes the shortcut. Keep
// full search on low temporal layers and when no plain translation exists.
static bool vkcf_keep_warp(PictureControlSet* pcs,ModeDecisionContext* ctx,unsigned count){
    const PictureParentControlSet* p=pcs->ppcs;
    if(p->vkcf_level!=56 || !p->vkcf_map || !count || ctx->pd_pass!=PD_PASS_1 ||
       (!p->is_highest_layer && p->temporal_layer_index<2) ||
       ctx->av2x->e_mbd.tree_type==CHROMA_PART || ctx->num_total_refs_md>7)return true;
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    if(w<16 || h<16 || x+w>p->enhanced_pic->width || y+h>p->enhanced_pic->height)return true;
    const unsigned pitch=(p->vkcf_pitch+3)/4;
    const uint32_t bit=p->is_highest_layer?128u:32768u;
    for(unsigned j=y/64;j<=(y+h-1)/64;j++)for(unsigned i=x/64;i<=(x+w-1)/64;i++)
        if(!(p->vkcf_map[j*pitch+i]&bit))return true;
    for(unsigned k=0;k<count;k++){
        const MB_MODE_INFO* m=&ctx->fast_cand_array[k].mbmi;
        if((m->mode==NEWMV || m->mode==NEARMV) && m->motion_mode==SIMPLE_TRANSLATION &&
           m->ref_frame[1]==NONE_FRAME && !is_tip_ref_frame(m->ref_frame[0]) &&
           !m->skip_mode && !m->bawp_flag[0] && !m->refinemv_flag)
            return !vkcf_warp_skip(pcs->scs->static_config.vkcf_session,w*h);
    }
    return true;
}
static void av2_inject_warp_candidates(PictureControlSet* pcs, ModeDecisionContext* ctx, uint32_t* cand_total_cnt) {
'@
Update-Source $path '        if (ctx->wm_ctrls.enabled && is_warpmv_allowed_bsize(pc_tree->bsize)) {' @'
        if (ctx->wm_ctrls.enabled && is_warpmv_allowed_bsize(pc_tree->bsize) &&
            vkcf_keep_warp(pcs,ctx,cand_total_cnt)) {
'@
