# Filter only eligible fast-loop candidates, after SVT's iteration checks.
param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
Update-Source $path '            uint64_t dip_start=0;' @'
            unsigned warp_bit=0;
            if(rank && rank->mode>=13 &&
               (rank->mode>=17 || (tot_processed_cand && rank->translations)) &&
               cand_idx<sizeof(rank->tag) && (gate_class==CAND_CLASS_1 || gate_class==CAND_CLASS_2)){
                const MB_MODE_INFO* m=&cand->mbmi;
                const unsigned a=(unsigned)m->ref_frame[0];
                if(a<7 && a<(unsigned)ctx->num_total_refs_md && (rank->mask&(1u<<a)) &&
                   m->ref_frame[1]==NONE_FRAME && is_inter_mode(m->mode) && !m->skip_mode &&
                   !m->use_intrabc[0] && !m->bawp_flag[0] && !m->refinemv_flag &&
                   (m->mode==WARPMV || (m->motion_mode!=SIMPLE_TRANSLATION && m->motion_mode!=INTERINTRA))){
                    const bool same=(rank->translations&(1u<<a))!=0;
                    const bool retained=!gate_p->is_highest_layer && gate_p->temporal_layer_index<2;
                    if(rank->mode>=17){
                        const unsigned family=m->mode!=WARPMV;
                        warp_bit=1u<<(a+7u*family);
                        if((warp_failed&~warp_survived&warp_bit) && ctx->mds0_best_cost!=UINT64_MAX)
                            rank_tag=1u+family+2u*(tot_processed_cand==0);
                    }else if((same && (!retained || rank->best_translation<=2ull*gate_area)) ||
                       (!same && !retained && rank->mode>=15 && rank->best_translation<=8ull*gate_area)){
                        rank_tag=1u+(m->mode!=WARPMV)+2u*!same;
                    }
                    if(rank_tag){
                        ++rank->trials[rank_tag-1];
                        if(rank->mode&1u)continue;
                        rank->tag[cand_idx]=(uint8_t)rank_tag;
                    }
                }
            }
            if(rank && rank->mode>=9 && rank->mode<=12 && tot_processed_cand && cand_idx<sizeof(rank->tag) &&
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
                if(rank_tag && rank && rank->mode>=9 && rank->mode<=12)
                    vkcf_record_sample(totals[31],samples,end,pixels,rejected);
                if(group==4){
'@
