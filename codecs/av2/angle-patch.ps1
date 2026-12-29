param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
# The upper nibble of each contest byte describes weak angular directions.
Update-Source $path '        if((vote&3u)==0 || vote>15u)return 0;' '        vote&=15u;
        if((vote&3u)==0)return 0;'
Update-Source $path 'static void md_stage_0(PictureControlSet* pcs, ModeDecisionContext* ctx,' @'
typedef struct VkcfAngleTrace {
    unsigned mode, mask, failed, protected_dirs, failures, trials, removed, rejected;
    uint32_t tags[16];
    uint64_t ns;
} VkcfAngleTrace;
static unsigned vkcf_angle_dirs(PREDICTION_MODE mode){
    switch(mode){
    case H_PRED:return 1;
    case V_PRED:return 2;
    case D45_PRED:return 4;
    case D135_PRED:return 8;
    case D67_PRED:return 4|2;
    case D113_PRED:return 2|8;
    case D157_PRED:return 8|1;
    case D203_PRED:return 1|4;
    default:return 0;
    }
}
static unsigned vkcf_angle_mask(const PictureParentControlSet* p,const ModeDecisionContext* ctx){
    const unsigned nx=(p->vkcf_pitch+3)/4,ny=(p->vkcf_h+3)/4,tiles=nx*ny;
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    if(!p->vkcf_map || !tiles || p->vkcf_pitch*p->vkcf_h<=14*tiles || p->vkcf_capacity<14*tiles ||
       w<16 || h<16 || !x || !y || x+w>p->enhanced_pic->width || y+h>p->enhanced_pic->height ||
       x+w>nx*64 || y+h>ny*64)return 0;
    unsigned mask=15;
    for(unsigned j=y/32;j<=(y+h-1)/32 && mask;j++)for(unsigned i=x/32;i<=(x+w-1)/32;i++){
        unsigned q=(i&1)+2*(j&1);
        mask&=p->vkcf_map[13*tiles+(j/2)*nx+i/2]>>(8*q+4);
    }
    return mask;
}
static void md_stage_0(PictureControlSet* pcs, ModeDecisionContext* ctx,
'@
Update-Source $path 'VkcfRankTrace* rank,VkcfDipTrace* dip) {' 'VkcfRankTrace* rank,VkcfDipTrace* dip,VkcfAngleTrace* angle) {'
Update-Source $path '    VkcfDipTrace dip={0};' @'
    VkcfAngleTrace angle;
    angle.mode=pcs->ppcs->vkcf_level==56 && ctx->pd_pass==PD_PASS_1 && ctx->hbd_md &&
        pcs->slice_type!=I_SLICE && !intra_region_blk && !pc_tree->is_region_root &&
        pc_tree->tree_type!=CHROMA_PART && !ctx->inter_mode_cache[0] ?
        vkcf_angle_policy(detail_owner):0;
    if(angle.mode){
        angle.mask=vkcf_angle_mask(pcs->ppcs,ctx);
        if(!angle.mask || svt_av2_is_lossless_segment(pcs,ctx->blk_ptr->segment_id))angle.mode=0;
        else{
            angle.failed=angle.protected_dirs=angle.failures=angle.trials=angle.removed=angle.rejected=0;
            angle.ns=0;
            if(!(angle.mode&1u))memset(angle.tags,0,sizeof(angle.tags));
        }
    }
    VkcfDipTrace dip={0};
'@
Update-Source $path 'dip.mode && cand_class_it==CAND_CLASS_0?&dip:NULL);' @'
dip.mode && cand_class_it==CAND_CLASS_0?&dip:NULL,
                       angle.mode && cand_class_it==CAND_CLASS_0?&angle:NULL);
'@
Update-Source $path '            uint64_t dip_start=0;' @'
            unsigned angle_dirs=0;
            uint64_t angle_start=0;
            if(angle && cand_idx<512 && !cand->mbmi.use_intrabc[0]){
                angle_dirs=vkcf_angle_dirs(cand->mbmi.mode);
                if(angle_dirs){
                    ++angle->trials;
                    const bool prior=(angle->failed&angle_dirs)==angle_dirs ||
                                     (angle->mode>=3 && angle->failures>=2);
                    if(tot_processed_cand && ctx->mds0_best_cost!=UINT64_MAX && prior &&
                       (angle->mask&angle_dirs)==angle_dirs && !(angle->protected_dirs&angle_dirs)){
                        ++angle->removed;
                        if(angle->mode&1u)continue;
                        angle->tags[cand_idx/32]|=1u<<(cand_idx%32);
                        angle_start=vkcf_me_clock();
                    }
                }
            }
            uint64_t dip_start=0;
'@
Update-Source $path '            if(dip_start){' @'
            if(angle_dirs){
                if(angle_start){
                    angle->ns+=vkcf_me_clock()-angle_start;
                    angle->rejected+=rejected;
                }else if(rejected){
                    angle->failed|=angle_dirs;
                    ++angle->failures;
                }else angle->protected_dirs|=angle_dirs;
            }
            if(dip_start){
'@
Update-Source $path '    if(dip.trials){' @'
    if(angle.mode && angle.trials){
        const unsigned win=vkcf_angle_dirs(cand_bf->cand->mbmi.mode)!=0;
        unsigned miss=0;
        if(win && !(angle.mode&1u)){
            const uintptr_t first=(uintptr_t)ctx->fast_cand_array,addr=(uintptr_t)cand_bf->cand;
            const uintptr_t delta=addr-first,index=delta/sizeof(ModeDecisionCandidate);
            if(addr<first || delta%sizeof(ModeDecisionCandidate) || index>=fast_candidate_total_count)miss=2;
            else if(index<512)miss=(angle.tags[index/32]>>(index%32))&1u;
        }
        vkcf_angle_record(detail_owner,pcs->ppcs->temporal_layer_index,angle.trials,angle.removed,
                          angle.rejected,win,miss,angle.ns);
    }
    if(dip.trials){
'@
