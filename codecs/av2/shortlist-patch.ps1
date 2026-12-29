param([string]$AV2)
$ErrorActionPreference='Stop'
$f="$AV2/Source/Lib/Codec"
Update-Source "$f/mode_decision.h" 'const struct PC_TREE* const pc_tree, uint32_t* fast_candidate_total_count);' 'const struct PC_TREE* const pc_tree, uint32_t* fast_candidate_total_count, unsigned vkcf_zero);'
Update-Source "$f/product_coding_loop.c" 'generate_md_stage_0_cand(pcs, ctx, pc_tree, &fast_candidate_total_count);' 'generate_md_stage_0_cand(pcs, ctx, pc_tree, &fast_candidate_total_count, recon_vote>>3);'
$m="$f/mode_decision.c"
Update-Source $m 'void generate_md_stage_0_cand(PictureControlSet* pcs, ModeDecisionContext* ctx, const PC_TREE* const pc_tree,
                              uint32_t* candidate_total_count_ptr) {' @'
// A low SATD on unshifted references is only a pruning signal. Require a
// real NEAR or global candidate with the corresponding reference(s) and
// zero displacement before suppressing the remaining optional generators.
// Native AV2 prediction, transform, RD and reconstruction remain authoritative.
static bool vkcf_zero_present(PictureControlSet* pcs, ModeDecisionContext* ctx,
                              unsigned begin,unsigned end,unsigned mask){
    const AV2_COMMON* cm=pcs->ppcs->av2_cm;
    const int a=cm->tip_ref.ref_frame[0],b=cm->tip_ref.ref_frame[1];
    if(a<0 || b<0 || a>=ctx->num_total_refs_md || b>=ctx->num_total_refs_md || a==b)return false;
    for(unsigned i=begin;i<end;i++){
        const MB_MODE_INFO* m=&ctx->fast_cand_array[i].mbmi;
        if(!is_inter_mode(m->mode) || m->mode==WARPMV || m->motion_mode!=SIMPLE_TRANSLATION ||
           m->mv[0].as_int || m->bawp_flag[0] || m->skip_mode)continue;
        int x=m->ref_frame[0],y=m->ref_frame[1];
        if(y==NONE_FRAME){
            if((x==a&&(mask&1u))||(x==b&&(mask&2u)))return true;
        }else if((mask&4u) && !m->mv[1].as_int && ((x==a&&y==b)||(x==b&&y==a)))return true;
    }
    return false;
}
void generate_md_stage_0_cand(PictureControlSet* pcs, ModeDecisionContext* ctx, const PC_TREE* const pc_tree,
                              uint32_t* candidate_total_count_ptr,unsigned vkcf_zero) {
'@
Update-Source $m '        if (ctx->skip_mode_injection && allow_bipred) {' @'
        const unsigned vkcf_first_inter=cand_total_cnt;
        if (ctx->skip_mode_injection && allow_bipred) {
'@
Update-Source $m '        if (ctx->amvd_ctrls.enabled && cm->seq_params.enable_adaptive_mvd) {' @'
        bool vkcf_short=false;
        if(vkcf_zero && cand_total_cnt>vkcf_first_inter){
            void* owner=pcs->scs->static_config.vkcf_session;
            vkcf_recon_used(owner,3);
            vkcf_short=vkcf_zero_present(pcs,ctx,vkcf_first_inter,cand_total_cnt,vkcf_zero);
            if(vkcf_short)vkcf_recon_used(owner,4);
        }
        if(!vkcf_short){
        if (ctx->amvd_ctrls.enabled && cm->seq_params.enable_adaptive_mvd) {
'@
Update-Source $m '        av2_inject_optflow_candidates(pcs, ctx, &cand_total_cnt);' @'
        av2_inject_optflow_candidates(pcs, ctx, &cand_total_cnt);
        }
'@
