param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
Update-Source "$AV2/Source/Lib/Codec/pd_process.c" '    vkcf_av2_open_prepare_dip(session,pcs,planes,count,src->width,src->height,
                             pcs->vkcf_map,pcs->vkcf_capacity,&pcs->vkcf_level,av2_intra_matrix_weights);' @'
    vkcf_av2_open_prepare_layer(session,pcs,planes,count,src->width,src->height,
                             pcs->vkcf_map,pcs->vkcf_capacity,&pcs->vkcf_level,av2_intra_matrix_weights,pcs->temporal_layer_index);
'@
Update-Source $path 'typedef struct VkcfAngleTrace {' @'
static unsigned vkcf_fan_dir(PREDICTION_MODE mode){
    switch(mode){
    case H_PRED:return 1;
    case V_PRED:return 2;
    case D45_PRED:return 4;
    case D135_PRED:return 8;
    case D67_PRED:return 16;
    case D113_PRED:return 32;
    case D157_PRED:return 64;
    case D203_PRED:return 128;
    default:return 0;
    }
}
typedef struct VkcfAngleTrace {
    unsigned fan,weak,kept,fan_trials,fan_removed,fan_rejected;
    uint32_t fan_tags[16];
    uint64_t fan_ns;
'@
Update-Source $path 'static unsigned vkcf_angle_mask(const PictureParentControlSet* p,const ModeDecisionContext* ctx){' @'
static unsigned vkcf_angle_mask(const PictureParentControlSet* p,const ModeDecisionContext* ctx,int fan){
'@
Update-Source $path '    unsigned mask=15;
    for(unsigned j=y/32;j<=(y+h-1)/32 && mask;j++)for(unsigned i=x/32;i<=(x+w-1)/32;i++){
        unsigned q=(i&1)+2*(j&1);
        mask&=p->vkcf_map[13*tiles+(j/2)*nx+i/2]>>(8*q+4);' @'
    if(fan==2 && (p->vkcf_pitch*p->vkcf_h<=15*tiles || p->vkcf_capacity<15*tiles))return 0;
    unsigned mask=fan?255u:15u;
    for(unsigned j=y/32;j<=(y+h-1)/32 && mask;j++)for(unsigned i=x/32;i<=(x+w-1)/32;i++){
        unsigned q=(i&1)+2*(j&1);
        mask&=p->vkcf_map[(fan==2?14u:fan?11u:13u)*tiles+(j/2)*nx+i/2]>>(8*q+(fan?0:4));
'@
Update-Source $path '        angle.mask=vkcf_angle_mask(pcs->ppcs,ctx);
        if(!angle.mask || svt_av2_is_lossless_segment(pcs,ctx->blk_ptr->segment_id))angle.mode=0;' @'
        angle.mask=vkcf_angle_mask(pcs->ppcs,ctx,0);
        angle.fan=pcs->slice_type!=I_SLICE && pcs->ppcs->temporal_layer_index==0?
            vkcf_fan_policy(detail_owner):0;
        angle.weak=angle.fan?vkcf_angle_mask(pcs->ppcs,ctx,vkcf_margin_policy(detail_owner)>=7?2:1):0;
        if(!angle.weak)angle.fan=0;
        if(angle.fan){
            angle.fan_trials=angle.fan_removed=angle.fan_rejected=angle.kept=0;
            angle.fan_ns=0;
            if(!(angle.fan&1u))memset(angle.fan_tags,0,sizeof(angle.fan_tags));
        }
        if((!angle.mask && !angle.weak) || svt_av2_is_lossless_segment(pcs,ctx->blk_ptr->segment_id))angle.mode=0;
'@
Update-Source $path '            uint64_t angle_start=0;' '            uint64_t angle_start=0,fan_start=0;
            unsigned fan_dir=0;'
Update-Source $path '                        angle_start=vkcf_me_clock();
                    }' @'
                        angle_start=vkcf_me_clock();
                    }
                    // Only measure new exclusions, after the original veto.
                    // Preserve the central angle and any surviving direction.
                    if(angle->fan && !angle_start){
                        ++angle->fan_trials;
                        fan_dir=vkcf_fan_dir(cand->mbmi.mode);
                        const int delta=abs(cand->mbmi.angle_delta[PLANE_TYPE_Y]);
                        const bool evidence=angle->fan<=2?family:angle->fan<=4?
                            (family || angle->failures>=2):angle->failures>=1;
                        if(tot_processed_cand && ctx->mds0_best_cost!=UINT64_MAX && evidence &&
                           (angle->weak&fan_dir) && !(angle->kept&fan_dir) && delta>=(angle->fan<=2?2:1)){
                            ++angle->fan_removed;
                            if(angle->fan&1u)continue;
                            angle->fan_tags[cand_idx/32]|=1u<<(cand_idx%32);
                            fan_start=vkcf_me_clock();
                        }
                    }
'@
Update-Source $path '            if(angle_dirs){
                if(angle_start){' @'
            if(angle_dirs){
                if(fan_dir){
                    if(!rejected)angle->kept|=fan_dir;
                    if(fan_start){
                        angle->fan_ns+=vkcf_me_clock()-fan_start;
                        angle->fan_rejected+=rejected;
                    }
                }
                if(angle_start){
'@
Update-Source $path '        vkcf_angle_record(detail_owner,pcs->slice_type==I_SLICE?8:pcs->ppcs->temporal_layer_index,angle.trials,angle.removed,' @'
        if(angle.fan && angle.fan_trials){
            unsigned missed=0;
            if(win && !(angle.fan&1u)){
                const uintptr_t first=(uintptr_t)ctx->fast_cand_array,addr=(uintptr_t)cand_bf->cand;
                const uintptr_t delta=addr-first,index=delta/sizeof(ModeDecisionCandidate);
                if(addr<first || delta%sizeof(ModeDecisionCandidate) || index>=fast_candidate_total_count)missed=2;
                else if(index<512)missed=(angle.fan_tags[index/32]>>(index%32))&1u;
            }
            vkcf_fan_record(detail_owner,angle.fan_trials,angle.fan_removed,angle.fan_rejected,missed,angle.fan_ns);
        }
        vkcf_angle_record(detail_owner,pcs->slice_type==I_SLICE?8:pcs->ppcs->temporal_layer_index,angle.trials,angle.removed,
'@
