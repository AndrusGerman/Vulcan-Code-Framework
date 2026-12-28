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
