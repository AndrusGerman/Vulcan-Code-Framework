param([string]$AV2)
$t="$AV2/Source/Lib/Codec/avm_compat/av2/common/tip.c"
Update-Source $t '// Build an 8x8 block in the TIP frame
static AVM_INLINE void tip_build_inter_predictors_8x8(' @'
#include "vkcf_hooks.h"
// A worker binds a stack view only for the synchronous TIP row job.
// Validate both post-setup projections. Hole filling may have changed them.
static __declspec(thread) VkcfTip8* vkcf_tip8_view;
static uint32_t vkcf_tip8_lookup(const AV2_COMMON* cm,MACROBLOCKD* xd,const MV* mv,
    int x,int y,int w,int h,const ReferenceArea* area){
    VkcfTip8* v=vkcf_tip8_view;
    if(!v || !v->mode)return UINT32_MAX;
    ++v->queries;
    if(w!=8 || h!=8 || ((x|y)&7) || x<0 || y<0 || x+8>(int)v->w || y+8>(int)v->h ||
       xd->bd!=10 || cm->features.tip_frame_mode!=TIP_FRAME_AS_REF){
        ++v->off_grid;return UINT32_MAX;
    }
    const unsigned pos=(y/8)*(v->w/8)+(x/8);
    const uint32_t word=v->result[pos];
    if((word&31u)>24 || (word>>6)>16368u){
        ++v->off_grid;return UINT32_MAX;
    }
    unsigned fractional=0;
    for(unsigned r=0;r<2;r++){
        const struct buf_2d* p=&xd->plane[0].pre[r];
        const uint32_t packed=(uint16_t)mv[r].col | ((uint32_t)(uint16_t)mv[r].row<<16);
        if(v->mv[2*pos+r]!=packed || v->ref[r]!=p->buf0 || v->stride[r]!=(unsigned)p->stride ||
           !cm->tip_ref.ref_scale_factor[r] || av2_is_scaled(cm->tip_ref.ref_scale_factor[r])){
            ++v->changed;return UINT32_MAX;
        }
        // Require the interior, unscaled eight-tap footprint used by the GPU.
        const int px=x+(mv[r].col>>3),py=y+(mv[r].row>>3);
        if(px<4 || py<4 || px+12>(int)v->w || py+12>(int)v->h ||
           area[r].pad_block.x0!=px-3 || area[r].pad_block.x1!=px+12 ||
           area[r].pad_block.y0!=py-3 || area[r].pad_block.y1!=py+12 ||
           mv[r].row<=MV_LOW+32 || mv[r].col<=MV_LOW+32 ||
           mv[r].row>=MV_UPP-16 || mv[r].col>=MV_UPP-16){
            ++v->off_grid;return UINT32_MAX;
        }
        fractional|=packed&0x70007u;
    }
    ++v->eligible;
    v->early+=(word>>5)&1u;
    v->moving+=(word&31u)!=12;
    v->fractional+=fractional!=0;
    return word;
}
// Build an 8x8 block in the TIP frame
static AVM_INLINE void tip_build_inter_predictors_8x8(
'@
Update-Source $t '  uint16_t *refinemv_ref0 = NULL;' @'
  uint32_t vkcf_tip8_word=UINT32_MAX;
  int vkcf_tip8_live=0;
  uint16_t *refinemv_ref0 = NULL;
'@
Update-Source $t '    apply_mv_refinement(cm, xd, plane, mbmi, bw, bh, mi_x, mi_y, mc_buf, mv,
                        calc_subpel_params_func, comp_pixel_x, comp_pixel_y,
                        dst_ref0, dst_ref1, &refinemv_ref0, &refinemv_ref1,
                        best_mv_ref, bw, bh, ref_area);' @'
    vkcf_tip8_word=vkcf_tip8_lookup(cm,xd,mv,comp_pixel_x,comp_pixel_y,bw,bh,ref_area);
    vkcf_tip8_live=vkcf_tip8_word!=UINT32_MAX && vkcf_tip8_view->mode==1;
    if(!vkcf_tip8_live){
        apply_mv_refinement(cm, xd, plane, mbmi, bw, bh, mi_x, mi_y, mc_buf, mv,
                            calc_subpel_params_func, comp_pixel_x, comp_pixel_y,
                            dst_ref0, dst_ref1, &refinemv_ref0, &refinemv_ref1,
                            best_mv_ref, bw, bh, ref_area);
    }
    if(vkcf_tip8_word!=UINT32_MAX){
        const int k=vkcf_tip8_word&31;
        const int dr=8*(k/5-2),dc=8*(k%5-2);
        const int early=(vkcf_tip8_word>>5)&1;
        if(vkcf_tip8_live){
            xd->svt_rmv_centre_exit=early;
            best_mv_ref[0].row+=dr;best_mv_ref[0].col+=dc;
            best_mv_ref[1].row-=dr;best_mv_ref[1].col-=dc;
            // Only the winning predictor is needed for optical flow.
            if((vkcf_tip8_word>>6)>=6 && is_optflow_refinement_enabled(cm,xd,mbmi,plane,1)){
                InterPredParams params[2];
                const int stride=REFINEMV_SUBBLOCK_WIDTH+2*(SUBBLK_REF_EXT_LINES+SMVR_SEARCH_EXT_LINES);
                for(int r=0;r<2;r++){
                    av2_init_inter_params(&params[r],12,12,comp_pixel_y,comp_pixel_x,0,0,bd,0,
                        cm->tip_ref.ref_scale_factor[r],&xd->plane[0].pre[r],BILINEAR);
                    params[r].original_pu_width=8;params[r].original_pu_height=8;
                    params[r].conv_params=get_conv_params_no_round(0,0,xd->tmp_conv_dst,MAX_SB_SIZE,0,bd);
                    params[r].use_ref_padding=1;params[r].ref_area=&ref_area[r];
                }
                av2_refinemv_build_predictors(xd,mi_x,mi_y,mc_buf,calc_subpel_params_func,
                    dst_ref0,dst_ref1,stride,best_mv_ref[0],best_mv_ref[1],params);
                refinemv_ref0=dst_ref0+2*stride+2;
                refinemv_ref1=dst_ref1+2*stride+2;
            }
        }else{
            const int stride=REFINEMV_SUBBLOCK_WIDTH+2*(SUBBLK_REF_EXT_LINES+SMVR_SEARCH_EXT_LINES);
            vkcf_tip8_view->errors+=xd->svt_rmv_centre_exit!=early ||
                best_mv_ref[0].row!=mv[0].row+dr || best_mv_ref[0].col!=mv[0].col+dc ||
                best_mv_ref[1].row!=mv[1].row-dr || best_mv_ref[1].col!=mv[1].col-dc ||
                !refinemv_ref0 || !refinemv_ref1 ||
                get_highbd_sad(refinemv_ref0,stride,refinemv_ref1,stride,bd,8,8)!=(vkcf_tip8_word>>6);
        }
    }
'@
Update-Source $t '  if (do_opfl) {
    if (do_pred) {
      assert(opfl_dst_stride == bw);
      InterPredParams params0, params1;
      av2_opfl_build_inter_predictor(cm, xd, plane, mbmi, bw, bh, mi_x, mi_y,' @'
  if(vkcf_tip8_live && (vkcf_tip8_word>>6)<sad_thres)do_opfl=0;
  if (do_opfl) {
    if (do_pred) {
      assert(opfl_dst_stride == bw);
      InterPredParams params0, params1;
      av2_opfl_build_inter_predictor(cm, xd, plane, mbmi, bw, bh, mi_x, mi_y,
'@
Update-Source $t '    const unsigned int sad = get_highbd_sad(dst0, opfl_dst_stride, dst1,' '    const unsigned int sad = vkcf_tip8_live?(vkcf_tip8_word>>6):get_highbd_sad(dst0, opfl_dst_stride, dst1,'
Update-Source $t '    int rows,cols,unit;' @'
    int rows,cols,unit;
    const VkcfTip8* tip8;
    void* owner;
'@
Update-Source $t '    MACROBLOCKD *xd=job->worker[id];' @'
    MACROBLOCKD *xd=job->worker[id];
    VkcfTip8 view=*job->tip8;
    VkcfTip8* previous=vkcf_tip8_view;
    vkcf_tip8_view=view.mode?&view:NULL;
'@
Update-Source $t '                            job->unit,MAX_BLOCK_SIZE_WITH_SAME_MV,0);
    }' @'
                            job->unit,MAX_BLOCK_SIZE_WITH_SAME_MV,0);
    }
    vkcf_tip8_view=previous;
    if(view.queries)vkcf_tip8_record(job->owner,&view);
'@
Update-Source $t 'static int vkcf_build_rows(AV2_COMMON *cm,MACROBLOCKD *xd,void *owner){' 'static int vkcf_build_rows(AV2_COMMON *cm,MACROBLOCKD *xd,void *owner,const VkcfTip8* tip8){'
Update-Source $t '    job.cm=cm;' '    job.cm=cm;job.tip8=tip8;job.owner=owner;'
Update-Source $t '    AV2_COMMON *const cm, PictureBufferDesc *source_pic, void *owner) {' '    AV2_COMMON *const cm, PictureBufferDesc *source_pic, void *owner,const VkcfTip8* tip8) {'
Update-Source $t 'if(!vkcf_build_rows(cm,xd,owner))' 'if(!vkcf_build_rows(cm,xd,owner,tip8))'
Update-Source $t 'static int vkcf_skip_tip(AV2_COMMON *cm, PictureBufferDesc *src, void *owner,' 'static int vkcf_skip_tip(AV2_COMMON *cm, PictureBufferDesc *src, void *owner,VkcfTip8* tip8,'
Update-Source $t '  SVT_CALLOC_NO_CHECK(vectors, (size_t)w * h / 32, sizeof(*vectors));' @'
  const int request=cm->has_both_sides_refs && cm->seq_params.enable_tip_refinemv &&
      cm->seq_params.enable_refinemv && vkcf_tip8_policy(owner);
  const unsigned count=w*h/64;
  SVT_CALLOC_NO_CHECK(vectors,(size_t)count*(request?3:2),sizeof(*vectors));
'@
Update-Source $t '  const int skip = vkcf_tip_extended(owner,w,h,(const uint16_t*)src->y_buffer,src->y_stride,' @'
  if(request){tip8->mv=vectors;tip8->result=vectors+2*count;tip8->capacity=count;}
  const int skip = vkcf_tip_predict(owner,w,h,(const uint16_t*)src->y_buffer,src->y_stride,
'@
Update-Source $t '                                 cm->has_both_sides_refs != 0, map, pitch, rows, map_words);
  SVT_FREE(vectors);' @'
                                 cm->has_both_sides_refs != 0, map, pitch, rows, map_words,tip8);
  if(!request)SVT_FREE(vectors);
'@
Update-Source $t '      if (cm->features.tip_frame_mode && vkcf_skip_tip(cm, source_pic, owner, map, pitch, rows, map_words)) {' @'
      VkcfTip8 tip8={0};
      if (cm->features.tip_frame_mode && vkcf_skip_tip(cm, source_pic, owner, &tip8, map, pitch, rows, map_words)) {
'@
Update-Source $t '        decide_tip_setting_and_setup_tip_frame(cm, source_pic, owner);
      }' @'
        decide_tip_setting_and_setup_tip_frame(cm, source_pic, owner,&tip8);
      }
      if(tip8.mv)SVT_FREE(tip8.mv);
'@
