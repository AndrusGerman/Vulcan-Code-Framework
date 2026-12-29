param([string]$AV2)
$path="$AV2/Source/Lib/Codec/mode_decision.c"
Update-Source $path '// Adds the non-SIMPLE_TRANSLATION motion modes, templated on the simple translation candidate.' @'
#include "vkcf_hooks.h"
// Three disjoint per-reference masks for high, middle and compound modes.
// A compound translation must be stable in both references. A weak single
// reference alone is never sufficient evidence for the compound shortcut.
static bool vkcf_omit_warp_ref(PictureControlSet* pcs,ModeDecisionContext* ctx,
                               unsigned count,unsigned a,unsigned b,unsigned route){
    const PictureParentControlSet* p=pcs->ppcs;
    if(p->vkcf_level!=56 || !p->vkcf_map || !count || ctx->pd_pass!=PD_PASS_1 ||
       (!p->is_highest_layer && p->temporal_layer_index<2) ||
       ctx->av2x->e_mbd.tree_type==CHROMA_PART || ctx->num_total_refs_md>7 ||
       ctx->num_total_refs_md<=0 || a>=(unsigned)ctx->num_total_refs_md ||
       (route==2 && b>=(unsigned)ctx->num_total_refs_md))return false;
    const unsigned pitch=(p->vkcf_pitch+3)/4,tiles=pitch*((p->vkcf_h+3)/4);
    if(!tiles || 9*tiles>p->vkcf_pitch*p->vkcf_h)return false;
    const uint32_t* hints=p->vkcf_map+8*tiles;
    if(!(hints[0]&0x80000000u))return false;
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    if(w<16 || h<16 || x+w>p->enhanced_pic->width || y+h>p->enhanced_pic->height)return false;
    const uint32_t bits=route==2?(((1u<<a)|(1u<<b))<<16):1u<<(a+(p->is_highest_layer?0:8));
    unsigned extra=0;
    for(unsigned j=y/64;j<=(y+h-1)/64;j++)for(unsigned i=x/64;i<=(x+w-1)/64;i++){
        const unsigned word=hints[j*pitch+i];
        if((word&bits)==bits)continue;
        // The three old masks remain intact. Require agreement of both
        // references for a compound that failed the ordinary test.
        const unsigned fit=(word>>23)&127u;
        const unsigned need=(1u<<a)|(route==2?1u<<b:0u);
        if((fit&need)!=need)return false;
        extra=4;
    }
    if(route==2){
        const MB_MODE_INFO* m=&ctx->fast_cand_array[count-1].mbmi;
        if(!has_second_ref(m) || m->motion_mode!=SIMPLE_TRANSLATION || m->skip_mode)return false;
        return vkcf_warp_ref_skip(pcs->scs->static_config.vkcf_session,route+extra,w*h);
    }
    for(unsigned k=0;k<count;k++){
        const MB_MODE_INFO* m=&ctx->fast_cand_array[k].mbmi;
        if((unsigned)m->ref_frame[0]==a && m->ref_frame[1]==NONE_FRAME &&
           (m->mode==NEWMV || m->mode==NEARMV) && m->motion_mode==SIMPLE_TRANSLATION &&
           !m->skip_mode && !m->bawp_flag[0] && !m->refinemv_flag)
            return vkcf_warp_ref_skip(pcs->scs->static_config.vkcf_session,route+extra,w*h);
    }
    return false;
}
// Adds the non-SIMPLE_TRANSLATION motion modes, templated on the simple translation candidate.
'@
Update-Source $path '    // INJECT WARP_CAUSAL
    ModeDecisionCandidate* cand = &cand_array[cand_count];' @'
    if(vkcf_omit_warp_ref(pcs,ctx,cand_count,(unsigned)simple_trans_cand->mbmi.ref_frame[0],
                          (unsigned)simple_trans_cand->mbmi.ref_frame[1],2))return;
    // INJECT WARP_CAUSAL
    ModeDecisionCandidate* cand = &cand_array[cand_count];
'@
Update-Source $path '        int max_warp_ref_idx = xd->valid_num_warp_candidates[rf[0]];' @'
        int max_warp_ref_idx = xd->valid_num_warp_candidates[rf[0]];
        if(max_warp_ref_idx && vkcf_omit_warp_ref(pcs,ctx,cand_idx,(unsigned)rf[0],0,0))continue;
'@
Update-Source $path '            if (!svt_aom_is_valid_unipred_ref(ctx, WARP_GROUP, rf[0])) {
                continue;
            }

            Mv to_inj_mv;' @'
            if (!svt_aom_is_valid_unipred_ref(ctx, WARP_GROUP, rf[0])) {
                continue;
            }
            if(vkcf_omit_warp_ref(pcs,ctx,cand_total_cnt,(unsigned)rf[0],0,1))continue;

            Mv to_inj_mv;
'@
