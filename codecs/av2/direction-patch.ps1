param([string]$AV2)
$f="$AV2/Source/Lib/Codec/mode_decision.c"
Update-Source $f 'static void inject_intra_candidates(PictureControlSet* pcs, ModeDecisionContext* ctx, uint32_t* candidate_total_cnt) {' @'
#include "vkcf_hooks.h"
static unsigned vkcf_directions(const PictureControlSet* pcs, const ModeDecisionContext* ctx){
    const PictureParentControlSet* p=pcs->ppcs;
    if((p->vkcf_level!=34 && p->vkcf_level!=35) || ctx->pd_pass!=PD_PASS_1 ||
       pcs->slice_type==I_SLICE || ctx->av2x->e_mbd.tree_type==CHROMA_PART ||
       ctx->inter_mode_cache[0] || ctx->av2x->e_mbd.mi[0]->region_type==INTRA_REGION)return 0;
    const unsigned w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,pitch=(p->vkcf_pitch+3)/4;
    if(w<16 || h<16 || x>=p->vkcf_pitch*16 || y>=p->vkcf_h*16 ||
       x+w>p->vkcf_pitch*16 || y+h>p->vkcf_h*16)return 0;
    unsigned modes=0,flat=256;
    for(unsigned j=y/64;j<=(y+h-1)/64;j++)for(unsigned i=x/64;i<=(x+w-1)/64;i++){
        unsigned tile=p->vkcf_map[j*pitch+i];
        if(!tile)return 0;
        modes|=tile&255;
        flat&=tile;
    }
    return modes|flat;
}
static void inject_intra_candidates(PictureControlSet* pcs, ModeDecisionContext* ctx, uint32_t* candidate_total_cnt) {
    const unsigned vkcf_axes=vkcf_directions(pcs,ctx);
    unsigned vkcf_removed=0;
'@
Update-Source $f '        if (av2_is_directional_mode(mbmi.mode) &&
            skip_directional_mode(ctx->intra_ctrls.angular_pred_level, mbmi.mode, mbmi.angle_delta[PLANE_TYPE_Y])) {
            continue;
        }' @'
        if (av2_is_directional_mode(mbmi.mode) &&
            skip_directional_mode(ctx->intra_ctrls.angular_pred_level, mbmi.mode, mbmi.angle_delta[PLANE_TYPE_Y])) {
            continue;
        }
        if(vkcf_axes && mode_idx>=2 && av2_is_directional_mode(mbmi.mode)){
            unsigned bit=0;
            switch(mbmi.mode){
                case V_PRED: bit=1; break;
                case H_PRED: bit=2; break;
                case D45_PRED: bit=4; break;
                case D135_PRED: bit=8; break;
                case D113_PRED: bit=16; break;
                case D157_PRED: bit=32; break;
                case D203_PRED: bit=64; break;
                case D67_PRED: bit=128; break;
                default: break;
            }
            const bool fast=pcs->ppcs->vkcf_level==35;
            const bool delta=mbmi.angle_delta[PLANE_TYPE_Y]!=0;
            if(bit && ((delta && (!(vkcf_axes&bit) || (fast && (vkcf_axes&256)))) ||
                       (fast && !delta && bit>2 && !(vkcf_axes&bit)))){
                vkcf_removed++;
                continue;
            }
        }
'@
Update-Source $f '    (*candidate_total_cnt) = cand_total_cnt;

    return;
}

static void inject_palette_candidates' @'
    if(vkcf_axes)vkcf_av2_intra_stats(pcs->scs->static_config.vkcf_session,vkcf_removed);
    (*candidate_total_cnt) = cand_total_cnt;

    return;
}

static void inject_palette_candidates
'@
