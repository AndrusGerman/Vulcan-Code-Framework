param([string]$AV2)
$f="$AV2/Source/Lib/Codec/mode_decision.c"
Update-Source $f 'void generate_md_stage_0_cand(PictureControlSet* pcs, ModeDecisionContext* ctx, const PC_TREE* const pc_tree,' @'
#include "vkcf_hooks.h"
// Retain a candidate when any covered tile recommends one of its possible
// reference combinations. Unclassified tiles force the normal SVT search.
static uint32_t vkcf_pair_filter(PictureControlSet* pcs, ModeDecisionContext* ctx, unsigned count) {
    const PictureParentControlSet* p=pcs->ppcs;
    if((p->vkcf_level!=31 && p->vkcf_level!=32) || count<2 || ctx->pd_pass!=PD_PASS_1 ||
       pcs->slice_type==I_SLICE || ctx->av2x->e_mbd.tree_type==CHROMA_PART ||
       (!p->is_highest_layer && p->temporal_layer_index<2) || ctx->num_total_refs_md>7)return count;
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    if(w<16 || h<16 || x>=p->vkcf_pitch*16 || y>=p->vkcf_h*16 ||
       x+w>p->vkcf_pitch*16 || y+h>p->vkcf_h*16)return count;
    unsigned mask=0,confident=1,pitch=(p->vkcf_pitch+3)/4;
    for(unsigned j=y/64;j<=(y+h-1)/64;j++)for(unsigned i=x/64;i<=(x+w-1)/64;i++){
        const unsigned value=p->vkcf_map[j*pitch+i];
        if(!value)return count;
        mask|=value;
        confident&=value>>28;
    }
    unsigned kept=0,removed=0,singles=0,seen=0;
    for(unsigned i=0;i<count;i++){
        const ModeDecisionCandidate* cand=&ctx->fast_cand_array[i];
        const MB_MODE_INFO* m=&cand->mbmi;
        bool keep=true;
        if(is_inter_mode(m->mode) && !m->skip_mode && !is_tip_ref_frame(m->ref_frame[0]) && m->mode!=WARPMV){
            int a=m->ref_frame[0],b=m->ref_frame[1];
            const unsigned group=1u<<((have_newmv_in_inter_mode(m->mode)?1:0)+(b>=0?2:0));
            if((seen&group) && a>=0 && a<ctx->num_total_refs_md){
                if(b>=0 && b<ctx->num_total_refs_md && b!=a){
                    int high=MAX(a,b),low=MIN(a,b);
                    keep=(mask & (1u<<(high*(high-1)/2+low)))!=0;
                    removed+=!keep;
                }else if(b==NONE_FRAME && p->vkcf_level==32 && confident){
                    keep=(mask & (1u<<(21+a)))!=0;
                    singles+=!keep;
                }
            }
            seen|=group;
        }
        if(keep){
            if(kept!=i)ctx->fast_cand_array[kept]=*cand;
            kept++;
        }
    }
    vkcf_av2_pair_stats(p->scs->static_config.vkcf_session,removed,singles);
    return kept;
}
void generate_md_stage_0_cand(PictureControlSet* pcs, ModeDecisionContext* ctx, const PC_TREE* const pc_tree,
'@
Update-Source $f '    *candidate_total_count_ptr = cand_total_cnt;

    memset(ctx->md_stage_0_count, 0, CAND_CLASS_TOTAL * sizeof(uint32_t));' @'
    if(pcs->ppcs->vkcf_level==31 || pcs->ppcs->vkcf_level==32)
        cand_total_cnt=vkcf_pair_filter(pcs,ctx,cand_total_cnt);
    *candidate_total_count_ptr = cand_total_cnt;

    memset(ctx->md_stage_0_count, 0, CAND_CLASS_TOTAL * sizeof(uint32_t));
'@
