param([string]$AV2)
$ErrorActionPreference='Stop'
$tx="$AV2/Source/Lib/Codec/tx_loop.c"
Update-Source $tx 'void av2_full_loop_core(PictureControlSet* pcs, ModeDecisionContext* ctx, ModeDecisionCandidateBuffer* cand_bf,' @'
#include "vkcf_hooks.h"
extern unsigned vkcf_screen_variance(const PictureControlSet*, ModeDecisionContext*, const MB_MODE_INFO*,
                                     const PictureBufferDesc*, const BlockLocation*, uint64_t*, bool);
void av2_full_loop_core(PictureControlSet* pcs, ModeDecisionContext* ctx, ModeDecisionCandidateBuffer* cand_bf,
'@
Update-Source $tx '        uint64_t  pred_sse      = 0;
        {' @'
        uint64_t  pred_sse      = 0;
        void *const rd_owner=pcs->scs->static_config.vkcf_session;
        const unsigned rd_policy=pcs->ppcs->vkcf_level==56 && ctx->hbd_md && xd->bd==AVM_BITS_10 && xd->tree_type!=CHROMA_PART ?
            vkcf_rd_distortion(rd_owner):0;
        const bool rd_direct=rd_policy==1;
        const bool rd_inter=rd_policy && is_inter_block(&cand_bf->cand->mbmi,xd->tree_type);
        // svt_aom_full_cost only reads the prediction error for inter.
        // A coefficient-free inter block has the same reconstruction as
        // its predictor, as checked by SVT's own assertion below.
        const bool unused_pred=rd_policy && !rd_inter && !is_inter;
        const bool same_recon=rd_inter && is_inter && !cand_bf->block_has_coeff;
        unsigned rd_flags=(same_recon?2u:0u)|(unused_pred?4u:0u);
        unsigned rd_checked=0,rd_errors=0;
        const unsigned rd_area=rd_policy?
            md_dist_extent(pcs,0,0,ctx->blk_org_x,ctx->blk_geom->bwidth)*
            md_dist_extent(pcs,0,1,ctx->blk_org_y,ctx->blk_geom->bheight):0;
        if(!rd_direct || !unused_pred){
'@
Update-Source $tx '            pred_sse += spatial_full_dist_type_fun(src->y_buffer,
                                                   input_origin_index,
                                                   src->y_stride,
                                                   cand_bf->pred->y_buffer,
                                                   0,
                                                   cand_bf->pred->y_stride,
                                                   y_w,
                                                   y_h);' @'
            uint64_t vkcf_y_sse=0;
            const bool gpu_sse=rd_inter && is_inter && y_w==ctx->blk_geom->bwidth &&
                y_h==ctx->blk_geom->bheight && !cand_bf->pred_without_opfl &&
                vkcf_screen_variance(pcs,ctx,&cand_bf->cand->mbmi,src,loc,&vkcf_y_sse,true);
            if(gpu_sse)rd_flags|=1u;
            if(rd_direct && gpu_sse)pred_sse=vkcf_y_sse;
            else {
                pred_sse=spatial_full_dist_type_fun(src->y_buffer,input_origin_index,src->y_stride,
                                                    cand_bf->pred->y_buffer,0,cand_bf->pred->y_stride,y_w,y_h);
                if(gpu_sse){++rd_checked;rd_errors+=vkcf_y_sse!=pred_sse;}
            }
'@
Update-Source $tx '        // buffer depth (16-bit when hbd_md, 8-bit otherwise), so source and kernel follow hbd_md.
        {' @'
        // buffer depth (16-bit when hbd_md, 8-bit otherwise), so source and kernel follow hbd_md.
        if(rd_direct && same_recon){
            cand_bf->full_dist=pred_sse;
            if(ctx->mds_do_chroma && ctx->has_uv && blk_width_uv)*cand_bf->full_cost=pred_sse;
        }else{
'@
Update-Source $tx '        // dc_sign/cul_level feedback: the encode above left this block' @'
        if(rd_flags){
            if(rd_direct && unused_pred)pred_sse=cand_bf->full_dist;
            if(!rd_direct && same_recon){++rd_checked;rd_errors+=pred_sse!=cand_bf->full_dist;}
            const unsigned passes=(unsigned)same_recon+(unsigned)unused_pred+(rd_flags&1u);
            vkcf_rd_record(rd_owner,rd_flags,passes*rd_area,rd_checked,rd_errors);
        }
        // dc_sign/cul_level feedback: the encode above left this block
'@
