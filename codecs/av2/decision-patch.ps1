param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
# Limit insertion to the luma/shared decision. Chroma-only and entropy coding
# have different candidate lifetimes and are not included in this profile.
$src=[IO.File]::ReadAllText($path).Replace("`r","")
$start=$src.IndexOf('static void md_encode_block(PictureControlSet* pcs,')
$end=$src.IndexOf('static void md_encode_chroma_block(',$start)
if($start -lt 0 -or $end -le $start){throw 'AV2 MD boundaries'}
$body=$src.Substring($start,$end-$start)
$next=$body
function Add-Clock([string]$anchor,[string]$code) {
    if($script:next.IndexOf($anchor) -lt 0 -or $script:next.IndexOf($anchor) -ne $script:next.LastIndexOf($anchor)){throw "AV2 MD marker $anchor"}
    $script:next=$script:next.Replace($anchor,($code+"`n"+$anchor))
}
Add-Clock '    ModeDecisionCandidateBuffer** cand_bf_ptr_array_base =' @'
    void* detail_owner=pcs->scs->static_config.vkcf_session;
    const int detail=vkcf_av2_md_enabled(detail_owner);
    uint64_t md_ticks[6];
    if(detail)md_ticks[0]=vkcf_me_clock();
'@
Add-Clock '    generate_md_stage_0_cand(' '    if(detail)md_ticks[1]=vkcf_me_clock();'
Add-Clock '    // 1st Full-Loop' '    if(detail)md_ticks[2]=vkcf_me_clock();'
Add-Clock '    // 3rd Full-Loop' '    if(detail)md_ticks[3]=vkcf_me_clock();'
Add-Clock '    // Full Mode Decision (choose the best mode)' '    if(detail)md_ticks[4]=vkcf_me_clock();'
Add-Clock '    blk_ptr->recon_id = ++ctx->recon_id_last;' @'
    if(detail){
        md_ticks[5]=vkcf_me_clock();
        vkcf_av2_md_record(detail_owner,ctx->pd_pass==PD_PASS_1,pcs->slice_type==I_SLICE,
            block_size_wide[blk_geom->bsize]*block_size_high[blk_geom->bsize],
            fast_candidate_total_count,ctx->md_stage_3_total_count,md_ticks);
    }
'@
Update-Source $path $body $next
# The normal shortlist is the only timed site. An emergency fallback
# outside md_stage_0 keeps the stock path and contributes to total MD time.
Update-Source $path 'static bool fast_loop_core(ModeDecisionCandidateBuffer* cand_bf, PictureControlSet* pcs, ModeDecisionContext* ctx,
                           PictureBufferDesc* input_pic, BlockLocation* loc) {' @'
#include "vkcf_hooks.h"
static bool fast_loop_core(ModeDecisionCandidateBuffer* cand_bf, PictureControlSet* pcs, ModeDecisionContext* ctx,
                           PictureBufferDesc* input_pic, BlockLocation* loc, uint64_t* profile) {
    if(profile)profile[0]=vkcf_me_clock();
'@
Update-Source $path '    //if (ctx->mds0_use_hadamard_blk) {' @'
    if(profile)profile[1]=vkcf_me_clock();
    //if (ctx->mds0_use_hadamard_blk) {
'@
Update-Source $path '    // Extended SDP: the best luma prediction of the intra and of the inter candidates' @'
    if(profile)profile[2]=vkcf_me_clock();
    // Extended SDP: the best luma prediction of the intra and of the inter candidates
'@
Update-Source $path '    // Set MD Staging fast_loop_core settings' @'
    void* profile_owner=pcs->scs->static_config.vkcf_session;
    const bool measure=vkcf_av2_md_enabled(profile_owner)!=0;
    uint64_t totals[32][7];
    if(measure)memset(totals,0,sizeof(totals));
    // Set MD Staging fast_loop_core settings
'@
Update-Source $path '            if (fast_loop_core(cand_bf, pcs, ctx, input_pic, loc)) {' @'
            uint64_t samples[3];
            const bool rejected=fast_loop_core(cand_bf, pcs, ctx, input_pic, loc, measure?samples:NULL);
            if(measure){
                uint64_t end=vkcf_me_clock();
                unsigned group=is_inter_mode(cand->mbmi.mode)?(has_second_ref(&cand->mbmi)?4:3):
                    is_intrabc_block(&cand->mbmi,ctx->av2x->e_mbd.tree_type)?5:
                    cand->cand_class==CAND_CLASS_5?2:av2_is_directional_mode(cand->mbmi.mode)?1:0;
                const unsigned pixels=ctx->blk_geom->bwidth*ctx->blk_geom->bheight;
                vkcf_record_sample(totals[group],samples,end,pixels,rejected);
                if(group==4){
                    const MB_MODE_INFO* m=&cand->mbmi;
                    const unsigned kind=m->skip_mode?25:m->refinemv_flag?26:
                        m->motion_mode!=SIMPLE_TRANSLATION?27:cand_bf->pred_without_opfl?28:
                        ((m->mv[0].as_int|m->mv[1].as_int)&0x70007u)?29:30;
                    vkcf_record_sample(totals[kind],samples,end,pixels,rejected);
                }
                if(group==3){
                    const unsigned kind=vkcf_motion_kind(&cand->mbmi,ctx);
                    vkcf_record_sample(totals[kind],samples,end,pixels,rejected);
                    if(kind>=10 && kind<=14 && vkcf_motion_anchor(pcs->ppcs,&cand->mbmi,ctx))
                        vkcf_record_sample(totals[15],samples,end,pixels,rejected);
                    if(kind>=10 && kind<=14 && abs((int)cand->mbmi.mv[0].as_mv.col)<=8 && abs((int)cand->mbmi.mv[0].as_mv.row)<=8)
                        vkcf_record_sample(totals[16],samples,end,pixels,rejected);
                }
            }
            if (rejected) {
'@
Update-Source $path '            fast_loop_core(cand_bf, pcs, ctx, input_pic, loc);' '            fast_loop_core(cand_bf, pcs, ctx, input_pic, loc, NULL);'
Update-Source $path '    //if pruning happened, update MDS1 count accordingly to not process invalid candidates in subsequent MD stages' @'
    if(measure)for(unsigned group=0;group<32;group++)if(totals[group][0])
        vkcf_av2_fast_record(profile_owner,ctx->pd_pass==PD_PASS_1,pcs->slice_type==I_SLICE,group,totals[group]);
    //if pruning happened, update MDS1 count accordingly to not process invalid candidates in subsequent MD stages
'@
# Only reject additional single-reference predictions after a scored
# candidate has survived in the same class. A veto by any tile wins.
Update-Source $path 'static void md_stage_0(PictureControlSet* pcs, ModeDecisionContext* ctx,' @'
// The six original buckets remain disjoint. Buckets 6..14 and 17..24 partition
// single-reference inter work, and 15..16 are overlapping diagnostics.
static unsigned vkcf_motion_kind(const MB_MODE_INFO* m,const ModeDecisionContext* ctx){
    if(is_tip_ref_frame(m->ref_frame[0]))return 17;
    if(m->bawp_flag[0])return 18;
    if(m->motion_mode==INTERINTRA)return 19;
    if(m->mode==WARPMV || m->motion_mode!=SIMPLE_TRANSLATION)return 20;
    if(m->refinemv_flag)return 21;
    if(m->skip_mode)return 22;
    if(m->mode!=NEARMV && m->mode!=NEWMV)return 23;
    if(ctx->mds_do_ifs)return 24;
    if(m->ref_frame[1]!=NONE_FRAME || m->use_intrabc[0] || !ctx->hbd_md ||
       ctx->uv_inter_comp_only || ctx->av2x->e_mbd.tree_type==CHROMA_PART)return 6;
    if((unsigned)m->ref_frame[0]>=6)return 7;
    if((ctx->blk_org_x|ctx->blk_org_y|ctx->blk_geom->bwidth|ctx->blk_geom->bheight)&15)return 8;
    unsigned row=(unsigned)m->mv[0].as_mv.row,col=(unsigned)m->mv[0].as_mv.col;
    if(!(row|col))return 9;
    if(!((row|col)&7u))return 10;
    if(!((row|col)&3u))return (row&col&4u)?12:11;
    if(!((row|col)&1u))return 13;
    return 14;
}
// Estimate whether the PA field can anticipate every tile in a block.
// Only count genuine nonzero matches. Invalid and partial tiles veto reuse.
static bool vkcf_motion_anchor(const PictureParentControlSet* p,const MB_MODE_INFO* m,
                               const ModeDecisionContext* ctx){
    if((p->vkcf_level!=56 && p->vkcf_level!=57) || !p->vkcf_map)return false;
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    const unsigned pitch=(p->vkcf_pitch+3)/4,tiles=pitch*((p->vkcf_h+3)/4);
    if(8*tiles>p->vkcf_pitch*p->vkcf_h || x+w>p->enhanced_pic->width || y+h>p->enhanced_pic->height)return false;
    for(unsigned j=y/64;j<=(y+h-1)/64;j++)for(unsigned i=x/64;i<=(x+w-1)/64;i++){
        unsigned value=p->vkcf_map[tiles+7*(j*pitch+i)+(unsigned)m->ref_frame[0]];
        if(value==UINT32_MAX || (int)(value&511)-256!=m->mv[0].as_mv.col ||
           (int)((value>>9)&511)-256!=m->mv[0].as_mv.row)return false;
    }
    return true;
}
static void vkcf_record_sample(uint64_t* t,const uint64_t* samples,uint64_t end,unsigned pixels,bool rejected){
    t[0]++;
    t[1]+=rejected;
    t[2]+=samples[1]-samples[0];
    t[3]+=samples[2]-samples[1];
    t[4]+=end-samples[2];
    if(rejected)t[5]+=end-samples[0];
    t[6]+=pixels;
}
static uint32_t vkcf_admission(PictureControlSet* pcs, ModeDecisionContext* ctx){
    const PictureParentControlSet* p=pcs->ppcs;
    if((p->vkcf_level<54 || p->vkcf_level>57) || ctx->pd_pass!=PD_PASS_1 ||
       pcs->slice_type==I_SLICE || ctx->av2x->e_mbd.tree_type==CHROMA_PART ||
       (p->vkcf_level<=55 && !p->is_highest_layer && p->temporal_layer_index<2) ||
       ctx->num_total_refs_md>7 || !p->vkcf_map ||
       (ctx->target_class!=CAND_CLASS_1 && ctx->target_class!=CAND_CLASS_2))return 0;
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y;
    const unsigned w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    if(w<16 || h<16 || x+w>p->vkcf_pitch*16 || y+h>p->vkcf_h*16)return 0;
    const unsigned pitch=(p->vkcf_pitch+3)/4;
    if(p->vkcf_level>=56){
        const unsigned tiles=pitch*((p->vkcf_h+3)/4);
        if(8*tiles>p->vkcf_pitch*p->vkcf_h || w<32 || h<32)return 0;
        return 0x80800000u;
    }
    unsigned keep=0,common=0xff800000u;
    for(unsigned j=y/64;j<=(y+h-1)/64;j++)for(unsigned i=x/64;i<=(x+w-1)/64;i++){
        unsigned word=p->vkcf_map[j*pitch+i];
        if(!(word&0x80000000u))return 0;
        keep|=(word>>16)&127;
        common&=word;
    }
    if(!keep || (!(common&0x800000u) && !p->is_highest_layer))return 0;
    return common|keep;
}
// Do not skip if any intersecting tile supports this motion, is partial,
// or has unreliable PA motion. All vectors use eighth-pel units.
static bool vkcf_far_vector(const PictureParentControlSet* p,const ModeDecisionContext* ctx,
                            const MB_MODE_INFO* m,unsigned ref){
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    const unsigned pitch=(p->vkcf_pitch+3)/4,tiles=pitch*((p->vkcf_h+3)/4);
    const int col=m->mv[0].as_mv.col,row=m->mv[0].as_mv.row;
    const unsigned limit=p->is_highest_layer?1536:p->temporal_layer_index>=2?1024:512;
    for(unsigned j=y/64;j<=(y+h-1)/64;j++)for(unsigned i=x/64;i<=(x+w-1)/64;i++){
        unsigned value=p->vkcf_map[tiles+7*(j*pitch+i)+ref];
        unsigned error=value>>18;
        if(error>limit)return false;
        int dx=(int)(value&511)-256-col,dy=(int)((value>>9)&511)-256-row;
        int radius=error<=512?4:8;
        if(abs(dx)<=radius && abs(dy)<=radius)return false;
    }
    return true;
}
static void md_stage_0(PictureControlSet* pcs, ModeDecisionContext* ctx,
'@
Update-Source $path '    uint32_t tot_processed_cand = 0;

    for (uint8_t itr = 0; itr < tot_itr; itr++) {' @'
    uint32_t tot_processed_cand = 0;
    const uint32_t recommendation=vkcf_admission(pcs,ctx);
    unsigned evaluated=0,stationary=0,weak_refs=0,far_mv=0,easy=(recommendation>>23)&1;
    for (uint8_t itr = 0; itr < tot_itr; itr++) {
'@
Update-Source $path '            ModeDecisionCandidateBuffer* cand_bf = cand_bf_ptr_array_base[highest_cost_index];
            ModeDecisionCandidate*       cand = cand_bf->cand = &fast_candidate_array[cand_idx];' @'
            if(recommendation){
                const MB_MODE_INFO* m=&fast_candidate_array[cand_idx].mbmi;
                const int a=m->ref_frame[0];
                if(a>=0 && a<ctx->num_total_refs_md && a<7 && is_inter_mode(m->mode) &&
                   !m->skip_mode && !is_tip_ref_frame(a) && m->mode!=WARPMV && m->ref_frame[1]==NONE_FRAME){
                    const unsigned bit=1u<<a;
                    if(pcs->ppcs->vkcf_level>=56){
                        if(tot_processed_cand && ((evaluated&bit) || pcs->ppcs->is_highest_layer) &&
                           vkcf_far_vector(pcs->ppcs,ctx,m,a)){
                            far_mv++;
                            continue;
                        }
                    }else if(tot_processed_cand>=(easy?1u:2u)){
                        if(!(recommendation&bit)){weak_refs++;continue;}
                        if((evaluated&bit) && ((recommendation>>24)&bit) && m->mv[0].as_int!=0){
                            stationary++;
                            continue;
                        }
                    }
                    evaluated|=bit;
                }
            }
            ModeDecisionCandidateBuffer* cand_bf = cand_bf_ptr_array_base[highest_cost_index];
            ModeDecisionCandidate*       cand = cand_bf->cand = &fast_candidate_array[cand_idx];
'@
Update-Source $path '    if(measure)for(unsigned group=0;group<32;group++)if(totals[group][0])' @'
    if(far_mv)vkcf_av2_far(profile_owner,far_mv,
        (uint64_t)far_mv*ctx->blk_geom->bwidth*ctx->blk_geom->bheight);
    if(recommendation)vkcf_av2_admitted(profile_owner,weak_refs,stationary,
        (uint64_t)(weak_refs+stationary)*ctx->blk_geom->bwidth*ctx->blk_geom->bheight);
    if(measure)for(unsigned group=0;group<32;group++)if(totals[group][0])
'@
