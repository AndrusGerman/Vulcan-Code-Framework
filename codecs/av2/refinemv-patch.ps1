param([string]$AV2)
$codec="$AV2/Source/Lib/Codec"
$rc="$codec/resource_coordination_process.c"
Update-Source $rc '            if(center>=2 || moments || dip_mode){' @'
            const unsigned rmv=vkcf_rmv_policy(scs->static_config.vkcf_session);
            if(center>=2 || moments || dip_mode){
'@
Update-Source $rc '1+(moments?VKCF_MOMENT_WORDS:0)+(moments?19u:center==3?14u:20u)*pcs->vkcf_pitch*pcs->vkcf_h;' '1+(moments?VKCF_MOMENT_WORDS:0)+(moments?19u+(rmv!=0):center==3?14u:20u)*pcs->vkcf_pitch*pcs->vkcf_h;'
Update-Source $rc '            if(dip_mode)pcs->vkcf_map[VKCF_DIP_START(pcs->vkcf_pitch*pcs->vkcf_h)]=0;' @'
            if(dip_mode)pcs->vkcf_map[VKCF_DIP_START(pcs->vkcf_pitch*pcs->vkcf_h)]=0;
            if(rmv || dip_mode)pcs->vkcf_map[VKCF_RMV_INDEX(pcs->vkcf_pitch*pcs->vkcf_h)]=0;
'@
$inter="$codec/enc_inter_prediction.c"
Update-Source $inter 'SvtErrorType svt_aom_inter_pu_prediction_av2(uint8_t hbd_md, ModeDecisionContext* ctx, PictureControlSet* pcs,' @'
#include "vkcf_hooks.h"
VkcfRmvView* svt_vkcf_rmv_scope(VkcfRmvView* next);
SvtErrorType svt_aom_inter_pu_prediction_av2(uint8_t hbd_md, ModeDecisionContext* ctx, PictureControlSet* pcs,
'@
Update-Source $inter '        inter_pu_prediction_hbd(ctx, pcs, cand_bf, &pu);' @'
        const PictureParentControlSet* p=pcs->ppcs;
        const unsigned cells=p->vkcf_pitch*p->vkcf_h;
        const unsigned index=VKCF_RMV_INDEX(cells);
        if(p->vkcf_level==56 && !pu.plane_from && p->vkcf_map && cells && p->vkcf_capacity>=index+cells &&
           p->vkcf_map[index]>VKCF_RMV_TAG && p->vkcf_map[index]<=VKCF_RMV_TAG+4u &&
           (p->vkcf_map[2*cells]&0xffffff40u)==(VKCF_RECON_TAG|VKCF_MOMENTS_PRESENT)){
            VkcfRmvView view={0};
            view.table=p->vkcf_map+index;
            view.worker=xd;
            view.nx=p->vkcf_pitch;
            view.ny=p->vkcf_h;
            view.mode=view.table[0]&7u;
            memcpy(&view.source,p->vkcf_map+1+3*cells,sizeof(view.source));
            VkcfRmvView* prev=svt_vkcf_rmv_scope(&view);
            inter_pu_prediction_hbd(ctx, pcs, cand_bf, &pu);
            svt_vkcf_rmv_scope(prev);
            if(view.queries || view.probes)vkcf_rmv_record(pcs->scs->static_config.vkcf_session,&view);
        }else inter_pu_prediction_hbd(ctx, pcs, cand_bf, &pu);
'@
$r="$codec/avm_compat/av2/common/reconinter.c"
Update-Source $r 'void apply_mv_refinement(const AV2_COMMON *cm, MACROBLOCKD *xd, int plane,' @'
#include "vkcf_hooks.h"
// The stack view is bound solely for the current synchronous prediction.
// Neither the reference pointers nor the counters survive a scope change.
static __declspec(thread) VkcfRmvView* vkcf_rmv_view;
VkcfRmvView* svt_vkcf_rmv_scope(VkcfRmvView* next){
    VkcfRmvView* prev=vkcf_rmv_view;
    vkcf_rmv_view=next;
    return prev;
}
// Only accept a fixed, unscaled zero-motion prediction in a full
// interior tile. If optical flow consumes either window, leave SVT alone.
static int vkcf_rmv_centre(VkcfRmvView* v,const AV2_COMMON* cm,const MACROBLOCKD* xd,
                           const MB_MODE_INFO* mi,const MV* centers,int x,int y,
                           int w,int h,int switchable,const ReferenceArea* area){
    if(!v || v->mode<3 || v->worker!=xd || xd->bd!=10 || mi->ref_frame[0]==TIP_FRAME)return -1;
    ++v->probes;
    if(w!=20 || h!=20 || (centers[0].row|centers[0].col|centers[1].row|centers[1].col) ||
       ((x|y)&15) || x<16 || y<16 || x+32>(int)v->nx*16 || y+32>(int)v->ny*16)return -1;
    uint32_t word=v->table[(y/16)*v->nx+(x/16)];
    if((word&0xffff0000u)!=0x80000000u)return -1;
    int raw=(int)(word&65535u);
    if(raw-(raw>>3)>=800)return -1;
    if(switchable){++v->forced;return -1;}
    if(!xd->svt_skip_opfl && is_optflow_refinement_enabled(cm,xd,mi,0,0))return -1;
    const struct buf_2d* refs=xd->plane[0].pre;
    unsigned rev=(uintptr_t)refs[0].buf0!=v->source.plane[1];
    for(unsigned j=0;j<2;j++){
        const unsigned k=1+(rev^j);
        if(!refs[j].buf0 || (uintptr_t)refs[j].buf0!=v->source.plane[k] ||
           refs[j].stride!=(int)v->source.stride[k] || !xd->block_ref_scale_factors[j] ||
           av2_is_scaled(xd->block_ref_scale_factors[j]) ||
           area[j].pad_block.x0>x-2 || area[j].pad_block.x1<x+18 ||
           area[j].pad_block.y0>y-2 || area[j].pad_block.y1<y+18)return -1;
    }
    ++v->centres;
    return raw;
}
static int vkcf_rmv_lookup(VkcfRmvView* v,const MACROBLOCKD* xd,const MV* centers,
                           int x,int y,int w,int h,const uint16_t* a,const uint16_t* b,
                           int stride,unsigned* cost){
    if(!v || v->worker!=xd || xd->bd!=10)return -1;
    ++v->queries;
    if(w!=20 || h!=20 || centers[0].row!=centers[1].row || centers[0].col!=centers[1].col ||
       ((centers[0].row|centers[0].col)&7))return -1;
    x+=centers[0].col/8;
    y+=centers[0].row/8;
    if(((x|y)&15) || x<16 || y<16 || x+32>(int)v->nx*16 || y+32>(int)v->ny*16)return -1;
    ++v->aligned;
    const struct buf_2d* refs=xd->plane[0].pre;
    const unsigned rev=(uintptr_t)refs[0].buf0!=v->source.plane[1];
    for(unsigned j=0;j<2;j++){
        const unsigned k=1+(rev^j);
        if((uintptr_t)refs[j].buf0!=v->source.plane[k] || !refs[j].buf0 ||
           refs[j].stride!=(int)v->source.stride[k] || refs[j].width<x+20 || refs[j].height<y+20)return -1;
    }
    ++v->pairs;
    uint32_t word=v->table[(y/16)*v->nx+(x/16)];
    if((word&31)>((word>>5)&31) || ((word>>5)&31)>23 || (word>>10)>51150u)return -1;
    // Check native samples as well as identity. This also catches padding,
    // border extension and changed interpolation conventions.
    for(int j=0;j<2;j++){
        const uint16_t* samples=j?b:a;
        const int pitch=refs[j].stride;
        const uint16_t* src=refs[j].buf0+(y-4)*pitch+x-4;
        for(int row=0;row<24;row++){
            const uint16_t* line=samples+row*stride;
            const uint16_t* expected=src+(row?row:1)*pitch+1;
            if(line[0]!=expected[0] || memcmp(line+1,expected,23*sizeof(uint16_t)))return -1;
        }
    }
    ++v->matched;
    v->reversed+=rev;
    *cost=word>>10;
    return rev?23-(int)((word>>5)&31):(int)(word&31);
}
void apply_mv_refinement(const AV2_COMMON *cm, MACROBLOCKD *xd, int plane,
'@
Update-Source $r '  // If we signal the refinemv_flags we do not
  // select sad0 Set sad0 a large value so' @'
  const int vkcf_centre=vkcf_rmv_centre(vkcf_rmv_view,cm,xd,mi,center_mvs,pre_x,pre_y,bw,bh,
                                          switchable_refinemv_flags,ref_area);
  if(vkcf_centre>=0 && vkcf_rmv_view->mode==3){
      // The caller already initialized both MVs and counted the sub-block.
      // No optical-flow consumer will read the disposable predictors.
      xd->svt_rmv_centre_exit=1;
      return;
  }
  // If we signal the refinemv_flags we do not
  // select sad0 Set sad0 a large value so
'@
Update-Source $r '  if (mi->ref_frame[0] == TIP_FRAME) {
    const int tip_sad_thres = bw * bh;' @'
  if(vkcf_centre>=0 && sad0!=vkcf_centre)++vkcf_rmv_view->errors;
  if (mi->ref_frame[0] == TIP_FRAME) {
    const int tip_sad_thres = bw * bh;
'@
Update-Source $r '  avm_refinemv_sad24_highbd(dst_ref0, dst_ref1, dst_stride, bw, bh, sads);' @'
  unsigned vkcf_cost=0;
  VkcfRmvView* view=vkcf_rmv_view;
  const int vkcf_idx=vkcf_rmv_lookup(view,xd,center_mvs,pre_x,pre_y,bw,bh,dst_ref0,dst_ref1,dst_stride,&vkcf_cost);
  const int vkcf_live=vkcf_idx>=0 && (view->mode&1u);
  if(!vkcf_live){
      avm_refinemv_sad24_highbd(dst_ref0, dst_ref1, dst_stride, bw, bh, sads);
      if(vkcf_idx>=0){
          int first=0;
          for(int k=1;k<24;k++)if((sads[k]>>2)<(sads[first]>>2))first=k;
          view->errors+=first!=vkcf_idx || (sads[first]>>2)!=vkcf_cost;
      }
  }else sads[vkcf_idx]=vkcf_cost<<2;
'@
Update-Source $r '  for (int idx = 0; idx < SMVR_SEARCH_NUM_NEIGHBORS; ++idx) {
    const MV offset = { neighbors[idx].row, neighbors[idx].col };' @'
  for (int idx = vkcf_live?vkcf_idx:0; idx < (vkcf_live?vkcf_idx+1:SMVR_SEARCH_NUM_NEIGHBORS); ++idx) {
    const MV offset = { neighbors[idx].row, neighbors[idx].col };
'@
