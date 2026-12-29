# Filter only eligible fast-loop candidates, after SVT's iteration checks.
param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
Update-Source $path '            uint64_t dip_start=0;' @'
            if(rank && rank->mode>=9 && tot_processed_cand && cand_idx<sizeof(rank->tag) &&
               (gate_class==CAND_CLASS_1 || gate_class==CAND_CLASS_2)){
                const MB_MODE_INFO* m=&cand->mbmi;
                unsigned a=(unsigned)m->ref_frame[0],b=(unsigned)m->ref_frame[1];
                if(is_inter_mode(m->mode) && has_second_ref(m) && a!=b && !m->skip_mode &&
                   !m->use_intrabc[0] && !m->bawp_flag[0] && m->motion_mode==SIMPLE_TRANSLATION &&
                   a<(unsigned)ctx->num_total_refs_md && b<(unsigned)ctx->num_total_refs_md &&
                   !is_tip_ref_frame(m->ref_frame[0]) && !is_tip_ref_frame(m->ref_frame[1])){
                    unsigned hi=MAX(a,b),lo=MIN(a,b);
                    if((rank->mask>>(hi*(hi-1)/2+lo))&1u){
                        const bool close=vkcf_blend_mask(gate_p,ctx,m)!=0;
                        if(close || rank->mode>=11){
                            rank_tag=1u+!close+2u*(m->refinemv_flag!=0);
                            ++rank->trials[rank_tag-1];
                            if(rank->mode&1u)continue;
                            rank->tag[cand_idx]=(uint8_t)rank_tag;
                        }
                    }
                }
            }
            uint64_t dip_start=0;
'@
Update-Source $path '                if(group==4){' @'
                if(rank_tag && rank && rank->mode>=9)
                    vkcf_record_sample(totals[31],samples,end,pixels,rejected);
                if(group==4){
'@
