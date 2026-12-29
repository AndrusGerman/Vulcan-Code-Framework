param([string]$AV2)
$codec="$AV2/Source/Lib/Codec"
Update-Source "$codec/resource_coordination_process.c" '            if(center>=2 || moments){
                const unsigned words=1+(moments?VKCF_MOMENT_WORDS:0)+(moments?19u:center==3?14u:20u)*pcs->vkcf_pitch*pcs->vkcf_h;' @'
            const unsigned dip_mode=vkcf_dip_policy(scs->static_config.vkcf_session);
            if(center>=2 || moments || dip_mode){
                const unsigned words=dip_mode?VKCF_DIP_WORDS(pcs->vkcf_pitch*pcs->vkcf_h):
                    1+(moments?VKCF_MOMENT_WORDS:0)+(moments?19u:center==3?14u:20u)*pcs->vkcf_pitch*pcs->vkcf_h;
'@
Update-Source "$codec/resource_coordination_process.c" '            pcs->vkcf_level = vkcf_av2_field(' @'
            if(dip_mode)pcs->vkcf_map[VKCF_DIP_START(pcs->vkcf_pitch*pcs->vkcf_h)]=0;
            pcs->vkcf_level = vkcf_av2_field(
'@
Update-Source "$codec/pd_process.c" 'static void vkcf_prepare_search(PictureParentControlSet* pcs) {' @'
#include "av2/common/intra_matrix.h"
#if DIP_FEATURES != 11 || DIP_ROWS != 64 || DIP_BITS != 12 || DIP_SCALE != 4
#error Unexpected AV2 DIP matrix format
#endif
static void vkcf_prepare_search(PictureParentControlSet* pcs) {
'@
Update-Source "$codec/pd_process.c" '    vkcf_av2_open_prepare(session,pcs,planes,count,src->width,src->height,
                          pcs->vkcf_map,pcs->vkcf_capacity,&pcs->vkcf_level);' @'
    vkcf_av2_open_prepare_dip(session,pcs,planes,count,src->width,src->height,
                             pcs->vkcf_map,pcs->vkcf_capacity,&pcs->vkcf_level,av2_intra_matrix_weights);
'@
$path="$codec/product_coding_loop.c"
Update-Source $path 'static void md_stage_0(PictureControlSet* pcs, ModeDecisionContext* ctx,' @'
// One local trace per block. It survives rotations of the candidate buffers.
typedef struct VkcfDipTrace {
    unsigned mode, keep, trials, excluded, mask, rejected;
    uint64_t ns;
} VkcfDipTrace;
static unsigned vkcf_dip_bit(const MB_MODE_INFO* m){
    if(m->mode!=DC_PRED || !m->use_intra_dip || m->use_intrabc[0])return 0;
    unsigned v=m->intra_dip_mode;
    if((v&15)>=6 || v>=32)return 0;
    return 1u<<((v&15)+6*(v>>4));
}
static unsigned vkcf_dip_lookup(PictureControlSet* pcs,ModeDecisionContext* ctx,VkcfDipTrace* d){
    const PictureParentControlSet* p=pcs->ppcs;
    if(p->vkcf_level!=56 || !p->vkcf_map || ctx->pd_pass!=PD_PASS_1 || !ctx->hbd_md ||
       !ctx->dip_ctrls.enabled || pcs->slice_type==I_SLICE || ctx->inter_mode_cache[0] ||
       ctx->av2x->e_mbd.tree_type==CHROMA_PART || ctx->av2x->e_mbd.mi[0]->region_type==INTRA_REGION ||
       svt_av2_is_lossless_segment(pcs,ctx->blk_ptr->segment_id))return 0;
    const unsigned cells=p->vkcf_pitch*p->vkcf_h;
    if(!cells || p->vkcf_capacity<VKCF_DIP_WORDS(cells))return 0;
    const uint32_t* grid=p->vkcf_map+VKCF_DIP_START(cells);
    const unsigned policy=*grid++^VKCF_DIP_TAG;
    if(!policy || policy>8 || (policy<=4 && p->temporal_layer_index<2 && !p->is_highest_layer))return 0;
    const unsigned width=p->enhanced_pic->width,height=p->enhanced_pic->height;
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    if(!x || !y || w<16 || h<16 || x%w || y%h || x+w>width || y+h>height ||
       width>16*p->vkcf_pitch || height>16*p->vkcf_h)return 0;
    unsigned bw,bh;
    for(unsigned i=0;vkcf_dip_shape(i,&bw,&bh);i++){
        unsigned cols=width/bw;
        if(bw==w && bh==h){
            unsigned r=grid[(y/h)*cols+x/w];
            if(!r || ((r>>24)&15)>=12)return 0;
            d->keep=policy<=2?(r>>12)&4095u:policy<=4?r&4095u:
                policy>=7 && (r&(1u<<28))?0u:1u<<((r>>24)&15);
            return policy;
        }
        grid+=cols*(height/bh);
    }
    return 0;
}
static void md_stage_0(PictureControlSet* pcs, ModeDecisionContext* ctx,
'@
Update-Source $path 'unsigned local_vote,VkcfRankTrace* rank) {' 'unsigned local_vote,VkcfRankTrace* rank,VkcfDipTrace* dip) {'
Update-Source $path '    VkcfRankTrace trace;' @'
    VkcfDipTrace dip={0};
    dip.mode=vkcf_dip_lookup(pcs,ctx,&dip);
    VkcfRankTrace trace;
'@
Update-Source $path 'buffer_count_for_curr_class,local_vote,trace.mode?&trace:NULL);' @'
buffer_count_for_curr_class,local_vote,trace.mode?&trace:NULL,
                       dip.mode && cand_class_it==CAND_CLASS_0?&dip:NULL);
'@
Update-Source $path '            const bool rejected=fast_loop_core(cand_bf, pcs, ctx, input_pic, loc, measure?samples:NULL);' @'
            uint64_t dip_start=0;
            if(dip && tot_processed_cand){
                unsigned bit=vkcf_dip_bit(&cand->mbmi);
                if(bit){
                    ++dip->trials;
                    if(!(dip->keep&bit)){
                        ++dip->excluded;dip->mask|=bit;
                        if(dip->mode&1u)continue;
                        dip_start=vkcf_me_clock();
                    }
                }
            }
            const bool rejected=fast_loop_core(cand_bf, pcs, ctx, input_pic, loc, measure?samples:NULL);
            if(dip_start){
                dip->ns+=vkcf_me_clock()-dip_start;
                dip->rejected+=rejected;
            }
'@
Update-Source $path '    blk_ptr->mds0_intra_dist             = ctx->mds0_best_intra_dist;' @'
    if(dip.trials){
        unsigned winner=vkcf_dip_bit(&cand_bf->cand->mbmi);
        vkcf_dip_record(detail_owner,pcs->ppcs->temporal_layer_index,dip.trials,dip.excluded,
                        dip.rejected,winner!=0,(dip.mask&winner)!=0,dip.ns);
    }
    blk_ptr->mds0_intra_dist             = ctx->mds0_best_intra_dist;
'@
