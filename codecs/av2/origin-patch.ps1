param([string]$AV2)
$path="$AV2/Source/Lib/Codec/product_coding_loop.c"
$m="$AV2/Source/Lib/Codec/avm_compat/av2/encoder/mcomp2.c"
Copy-Item "$PSScriptRoot/origin.h" "$AV2/Source/API/vkcf_origin.h"
Update-Source $path 'static bool vkcf_get_center(PictureControlSet* pcs,ModeDecisionContext* ctx,' @'
#include "vkcf_origin.h"
static bool vkcf_get_origin(PictureControlSet* pcs,ModeDecisionContext* ctx,
                            const SUBPEL_MOTION_SEARCH_PARAMS* params,unsigned ref,VkcfCenterQuery* q){
    const PictureParentControlSet* p=pcs->ppcs;
    const unsigned x=ctx->blk_org_x,y=ctx->blk_org_y;
    const unsigned w=ctx->blk_geom->bwidth,h=ctx->blk_geom->bheight;
    if(p->vkcf_level!=56 || !p->vkcf_map || !p->enhanced_pic || ref>=7 || !pcs->input_frame16bit ||
       !ctx->hbd_md || !pcs->ref_pic_ptr_array[ref] || !pcs->ref_pic_ptr_array[ref]->object_ptr ||
       !p->vkcf_pitch || !p->vkcf_h || p->vkcf_pitch*16!=p->enhanced_pic->width ||
       p->vkcf_h*16!=p->enhanced_pic->height || ((x|y|w|h)&7u))return false;
    const unsigned mode=vkcf_origin_policy(pcs->scs->static_config.vkcf_session);
    if(!mode)return false;
    const MSBuffers* ms=&params->var_params.ms_buffers;
    const PictureBufferDesc* in=pcs->input_frame16bit;
    const PictureBufferDesc* rec=svt_aom_get_ref_pic16b_buffer(pcs,(MV_REFERENCE_FRAME)ref);
    const ReferenceObject* obj=(const ReferenceObject*)pcs->ref_pic_ptr_array[ref]->object_ptr;
    if(!rec || rec!=obj->reference_picture16b || !in->y_buffer || !rec->y_buffer ||
       rec->width!=p->enhanced_pic->width || rec->height!=p->enhanced_pic->height ||
       in->width<rec->width || in->height<rec->height || x+w>rec->width || y+h>rec->height ||
       ms->second_pred || !ms->src || !ms->ref ||
       params->var_params.w!=w || params->var_params.h!=h ||
       ms->src->stride!=in->y_stride || ms->ref->stride!=rec->y_stride ||
       ms->src->buf!=(const uint16_t*)in->y_buffer+y*in->y_stride+x ||
       ms->ref->buf!=(const uint16_t*)rec->y_buffer+y*rec->y_stride+x)return false;
    return vkcf_origin_query(p->vkcf_map,p->vkcf_capacity,rec->width,rec->height,x,y,w,h,
        (const uint16_t*)in->y_buffer,in->y_stride,(const uint16_t*)rec->y_buffer,rec->y_stride,mode,q)!=0;
}
static bool vkcf_get_center(PictureControlSet* pcs,ModeDecisionContext* ctx,
'@
Update-Source $path '       vkcf_get_center(pcs,ctx,&ms_params,ref,&query)){' @'
       (vkcf_get_origin(pcs,ctx,&ms_params,ref,&query) || vkcf_get_center(pcs,ctx,&ms_params,ref,&query))){
'@
Update-Source $m 'static unsigned vkcf_dist(const VkcfCenterQuery* q,unsigned phase,unsigned* sse){' @'
#include "vkcf_origin.h"
static unsigned vkcf_dist(const VkcfCenterQuery* q,unsigned phase,unsigned* sse){
    if(q->step==4)return vkcf_origin_cost(q,sse);
'@
Update-Source $m '    vkcf_center_used(session,0,var_params->w*var_params->h);' @'
    if(seed->step==4)vkcf_origin_used(session,0,var_params->w*var_params->h);
    else vkcf_center_used(session,0,var_params->w*var_params->h);
'@
Update-Source $m '    if(seed)vkcf_center_used(session,gpu_err!=(uint32_t)*distortion || gpu_sse!=*sse1,' @'
    if(seed && seed->step==4)vkcf_origin_used(session,gpu_err!=(uint32_t)*distortion || gpu_sse!=*sse1,
                                              var_params->w*var_params->h);
    else if(seed)vkcf_center_used(session,gpu_err!=(uint32_t)*distortion || gpu_sse!=*sse1,
'@
