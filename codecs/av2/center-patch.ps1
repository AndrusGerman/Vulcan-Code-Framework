param([string]$AV2)
$f="$AV2/Source/Lib/Codec"
Update-Source "$f/md_config_process.c" 'static void prepare_input_picture16b(SequenceControlSet* scs, PictureControlSet* pcs, PictureBufferDesc* input_pic_8bit,' @'
#include "vkcf_hooks.h"
// This point is after the source was packed and all references became ready.
// Publish the immutable map before any MD workers receive this picture.
static void vkcf_publish_center(PictureControlSet* pcs){
    PictureParentControlSet* p=pcs->ppcs;
    if(p->vkcf_level!=56 || !p->vkcf_map || pcs->slice_type==I_SLICE || !pcs->input_frame16bit)return;
    const unsigned cells=p->vkcf_pitch*p->vkcf_h;
    if(!cells || 3*cells+1>p->vkcf_capacity)return;
    uint32_t* out=p->vkcf_map+2*cells;
    out[0]=0;
    void* session=pcs->scs->static_config.vkcf_session;
    if(!vkcf_center_enabled(session))return;
    const PictureBufferDesc* in=pcs->input_frame16bit;
    unsigned w=p->enhanced_pic->width,h=p->enhanced_pic->height;
    if(in->width<w || in->height<h || (w+15)/16!=p->vkcf_pitch || (h+15)/16!=p->vkcf_h)return;
    VkcfCenterPlane planes[3]={{(const uint16_t*)in->y_buffer,in->y_stride}};
    unsigned n=0;
    for(;n<2 && n<p->av2_cm->ref_frames_info.num_total_refs;n++){
        if(!pcs->ref_pic_ptr_array[n] || !pcs->ref_pic_ptr_array[n]->object_ptr)break;
        const ReferenceObject* ref=(const ReferenceObject*)pcs->ref_pic_ptr_array[n]->object_ptr;
        const PictureBufferDesc* rec=ref->reference_picture16b;
        if(!rec || !rec->buffer[0] || rec->width<w || rec->height<h)break;
        planes[1+n].data=(const uint16_t*)rec->buffer[0];
        planes[1+n].stride=rec->y_stride;
    }
    if(n)out[0]=vkcf_center_dispatch(session,planes,n,w,h,out+1,cells);
}
static void prepare_input_picture16b(SequenceControlSet* scs, PictureControlSet* pcs, PictureBufferDesc* input_pic_8bit,
'@
Update-Source "$f/md_config_process.c" '            prepare_input_picture16b(scs, pcs, pcs->ppcs->enhanced_pic, pcs->input_frame16bit);' @'
            prepare_input_picture16b(scs, pcs, pcs->ppcs->enhanced_pic, pcs->input_frame16bit);
            vkcf_publish_center(pcs);
'@
Update-Source "$f/product_coding_loop.c" 'static int md_subpel_search(SUBPEL_STAGE       search_stage, //ME or PME' @'
int vkcf_seed_search(MACROBLOCKD*,const AV2_COMMON*,const SUBPEL_MOTION_SEARCH_PARAMS*,MV,MV*,int*,
                     unsigned int*,int_mv*,const uint32_t*,void*);
static bool vkcf_get_center(PictureControlSet* pcs,ModeDecisionContext* ctx,
                            const SUBPEL_MOTION_SEARCH_PARAMS* params,unsigned ref,uint32_t seed[3]){
    const PictureParentControlSet* p=pcs->ppcs;
    unsigned x=ctx->blk_org_x,y=ctx->blk_org_y,w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    if(p->vkcf_level!=56 || ref>=2 || !p->vkcf_map || !pcs->input_frame16bit ||
       ((x|y|w|h)&31) || !w || !h)return false;
    const unsigned cells=p->vkcf_pitch*p->vkcf_h;
    if(3*cells+1>p->vkcf_capacity)return false;
    const uint32_t* data=p->vkcf_map+2*cells;
    if(ref>=(data[0]&3))return false;
    const unsigned nx=p->enhanced_pic->width/32,ny=p->enhanced_pic->height/32;
    if(x+w>nx*32 || y+h>ny*32)return false;
    const MSBuffers* ms=&params->var_params.ms_buffers;
    const PictureBufferDesc* in=pcs->input_frame16bit;
    const PictureBufferDesc* rec=svt_aom_get_ref_pic16b_buffer(pcs,(MV_REFERENCE_FRAME)ref);
    if(!rec || ms->second_pred || params->var_params.w!=w || params->var_params.h!=h ||
       ms->src->stride!=in->y_stride || ms->ref->stride!=rec->y_stride ||
       ms->src->buf!=(const uint16_t*)in->y_buffer+y*in->y_stride+x ||
       ms->ref->buf!=(const uint16_t*)rec->buffer[0]+y*rec->y_stride+x)return false;
    int64_t sum=0;
    uint64_t sse=0;
    for(unsigned j=y/32;j<(y+h)/32;j++){
        const uint32_t* row=data+1+2*((ny*ref+j)*nx+x/32);
        for(unsigned i=0;i<w/32;i++){
            sum+=(int32_t)row[2*i];
            sse+=row[2*i+1];
        }
    }
    sum=(sum+2)>>2;
    sse=(sse+8)>>4;
    if(sse>UINT32_MAX)return false;
    const int64_t variance=(int64_t)sse-sum*sum/(w*h);
    seed[0]=variance>0?(uint32_t)variance:0;
    seed[1]=(uint32_t)sse;
    seed[2]=data[0]>>2;
    return true;
}
static int md_subpel_search(SUBPEL_STAGE       search_stage, //ME or PME
'@
Update-Source "$f/product_coding_loop.c" '    int besterr = find_best_sub_pixel_tree(
        xd, cm, &ms_params, subpel_start_mv, &best_mv, &not_used, &pred_sse, NULL /* last_mv_search_list */);' @'
    uint32_t seed[3];
    int besterr;
    if(xd->bd==AVM_BITS_10 && !subpel_start_mv.row && !subpel_start_mv.col &&
       vkcf_get_center(pcs,ctx,&ms_params,ref,seed)){
        besterr=vkcf_seed_search(xd,cm,&ms_params,subpel_start_mv,&best_mv,&not_used,&pred_sse,NULL,
                                 seed,pcs->scs->static_config.vkcf_session);
    }else{
        besterr=find_best_sub_pixel_tree(xd,cm,&ms_params,subpel_start_mv,&best_mv,&not_used,&pred_sse,NULL);
    }
'@
$m="$f/avm_compat/av2/encoder/mcomp2.c"
$signature=@'
int av2_find_best_sub_pixel_tree(MACROBLOCKD *xd, const AV2_COMMON *const cm,
                                 const SUBPEL_MOTION_SEARCH_PARAMS *ms_params,
                                 MV start_mv, MV *bestmv, int *distortion,
                                 unsigned int *sse1,
                                 int_mv *last_mv_search_list) {
'@
$new=@'
#include "vkcf_hooks.h"
int vkcf_seed_search(MACROBLOCKD* xd,const AV2_COMMON* cm,
                     const SUBPEL_MOTION_SEARCH_PARAMS* ms_params,MV start_mv,MV* bestmv,
                     int* distortion,unsigned int* sse1,int_mv* last_mv_search_list,
                     const uint32_t* seed,void* session) {
'@
Update-Source $m $signature $new
Update-Source $m '  besterr = upsampled_setup_center_error(xd, cm, bestmv, var_params,
                                         mv_cost_params, sse1, distortion);

  if (ms_params->center_error_out) *ms_params->center_error_out = besterr;' @'
  if (seed && !seed[2]) {
    *distortion = (int)seed[0];
    *sse1 = seed[1];
    besterr = seed[0] + mv_err_cost(*bestmv, mv_cost_params);
    vkcf_center_used(session,0,var_params->w*var_params->h);
  } else {
    besterr = upsampled_setup_center_error(xd,cm,bestmv,var_params,mv_cost_params,sse1,distortion);
    if(seed)vkcf_center_used(session,seed[0]!=(uint32_t)*distortion || seed[1]!=*sse1,
                             var_params->w*var_params->h);
  }

  if (ms_params->center_error_out) *ms_params->center_error_out = besterr;
'@
$wrapper=@'
  return vkcf_seed_search(xd,cm,ms_params,start_mv,bestmv,distortion,sse1,last_mv_search_list,NULL,NULL);
}
'@
$marker='// The 8-bit twin of av2_find_best_sub_pixel_tree(): the search on the 8-bit views'
Update-Source $m $marker ($signature+"`n"+$wrapper+"`n"+$marker)
