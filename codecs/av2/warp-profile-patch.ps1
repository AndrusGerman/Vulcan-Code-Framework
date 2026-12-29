param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
# Keep the existing total (20) and split it into disjoint families.
Update-Source $path '    uint64_t totals[32][7];' '    uint64_t totals[38][7];'
Update-Source $path '    if(measure)for(unsigned group=0;group<32;group++)if(totals[group][0])' '    if(measure)for(unsigned group=0;group<38;group++)if(totals[group][0])'
Update-Source $path '                    const unsigned kind=vkcf_motion_kind(&cand->mbmi,ctx);' @'
                    const unsigned kind=vkcf_motion_kind(&cand->mbmi,ctx);
                    if(kind==20){
                        const MB_MODE_INFO* wm=&cand->mbmi;
                        const unsigned bucket=wm->mode==WARPMV?(wm->warpmv_with_mvd_flag?33:32):
                            wm->motion_mode==WARP_CAUSAL?34:wm->motion_mode==WARP_DELTA?35:
                            wm->motion_mode==WARP_EXTEND?36:37;
                        vkcf_record_sample(totals[bucket],samples,end,pixels,rejected);
                    }
'@
