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
    const unsigned max_refs=vkcf_center_enabled(session)==3?6:2;
    VkcfCenterPlane planes[7]={{(const uint16_t*)in->y_buffer,in->y_stride}};
    unsigned n=0;
    for(;n<max_refs && n<p->av2_cm->ref_frames_info.num_total_refs;n++){
        if(!pcs->ref_pic_ptr_array[n] || !pcs->ref_pic_ptr_array[n]->object_ptr)break;
        const ReferenceObject* ref=(const ReferenceObject*)pcs->ref_pic_ptr_array[n]->object_ptr;
        const PictureBufferDesc* rec=ref->reference_picture16b;
        if(!rec || !rec->buffer[0] || rec->width<w || rec->height<h)break;
        planes[1+n].data=(const uint16_t*)rec->buffer[0];
        planes[1+n].stride=rec->y_stride;
        planes[1+n].poc=ref->ref_poc;
        planes[1+n].view=ref->view_id;
    }
    if(n)out[0]=vkcf_center_dispatch(session,planes,n,w,h,out+1,p->vkcf_capacity-2*cells-1);
}
static void prepare_input_picture16b(SequenceControlSet* scs, PictureControlSet* pcs, PictureBufferDesc* input_pic_8bit,
'@
Update-Source "$f/md_config_process.c" '            prepare_input_picture16b(scs, pcs, pcs->ppcs->enhanced_pic, pcs->input_frame16bit);' @'
            prepare_input_picture16b(scs, pcs, pcs->ppcs->enhanced_pic, pcs->input_frame16bit);
            vkcf_publish_center(pcs);
'@
Update-Source "$f/product_coding_loop.c" 'static int md_subpel_search(SUBPEL_STAGE       search_stage, //ME or PME' @'
int vkcf_seed_search(MACROBLOCKD*,const AV2_COMMON*,const SUBPEL_MOTION_SEARCH_PARAMS*,MV,MV*,int*,
                     unsigned int*,int_mv*,const VkcfCenterQuery*,void*);
static bool vkcf_get_center(PictureControlSet* pcs,ModeDecisionContext* ctx,
                            const SUBPEL_MOTION_SEARCH_PARAMS* params,unsigned ref,VkcfCenterQuery* seed){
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
    const unsigned step=(data[0]&8)?34:2;
    const unsigned first=(ny*ref+y/32)*nx+x/32;
    seed->index=NULL;
    seed->base=data+1;
    seed->step=step;
    seed->stride=nx;
    if(step==34){
        if(20*cells+1>p->vkcf_capacity)return false;
        vkcf_center_request(pcs->scs->static_config.vkcf_session,first,nx,w/32,h/32);
        seed->index=data+1+first;
        for(unsigned j=0;j<h/32;j++)for(unsigned i=0;i<w/32;i++)
            if(!seed->index[j*nx+i])return false;
    }else seed->base+=step*first;
    seed->columns=w/32;
    seed->rows=h/32;
    seed->audit=(data[0]>>2)&1;
    seed->taps=0;
    // Keep the CPU's border extension for any filter that reaches outside
    // the uploaded crop, even if its near-edge samples happen to match.
    if(step==34 && x>=3 && y>=3 && x+w+3<=p->enhanced_pic->width && y+h+3<=p->enhanced_pic->height){
        if(params->var_params.subpel_search_type==USE_4_TAPS)seed->taps=4;
        if(params->var_params.subpel_search_type==USE_8_TAPS)seed->taps=8;
    }
    return true;
}
static int md_subpel_search(SUBPEL_STAGE       search_stage, //ME or PME
'@
Update-Source "$f/product_coding_loop.c" '    int besterr = find_best_sub_pixel_tree(
        xd, cm, &ms_params, subpel_start_mv, &best_mv, &not_used, &pred_sse, NULL /* last_mv_search_list */);' @'
    VkcfCenterQuery query;
    int besterr;
    if(xd->bd==AVM_BITS_10 && !subpel_start_mv.row && !subpel_start_mv.col &&
       vkcf_get_center(pcs,ctx,&ms_params,ref,&query)){
        besterr=vkcf_seed_search(xd,cm,&ms_params,subpel_start_mv,&best_mv,&not_used,&pred_sse,NULL,
                                 &query,pcs->scs->static_config.vkcf_session);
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
// Each tile stores pairs (signed sum, sum of squares) for one or 17
// motion vectors. Evaluate only the positions requested by the SVT tree.
static unsigned vkcf_dist(const VkcfCenterQuery* q,unsigned phase,unsigned* sse){
    int64_t sum=0;
    uint64_t err=0;
    for(unsigned j=0;j<q->rows;j++){
        for(unsigned i=0;i<q->columns;i++){
            unsigned tile=j*q->stride+i;
            unsigned off=q->index?q->index[tile]:tile*q->step;
            const uint32_t* p=q->base+off+2*phase;
            sum+=(int32_t)p[0];
            err+=p[1];
        }
    }
    sum=(sum+2)>>2;
    *sse=(unsigned)((err+8)>>4);
    int64_t variance=(int64_t)*sse-sum*sum/(q->rows*q->columns*1024);
    return variance>0?(unsigned)variance:0;
}
static unsigned vkcf_half_cost(MACROBLOCKD* xd,const AV2_COMMON* cm,const SUBPEL_MOTION_SEARCH_PARAMS* params,
                              const VkcfCenterQuery* q,void* session,MV mv,unsigned phase,
                              MV* bestmv,unsigned* besterr,unsigned* sse1,int* distortion){
    if(!av2_is_subpelmv_in_range(&params->mv_limits,mv))return INT_MAX;
    unsigned sse=0,err=vkcf_dist(q,phase+(q->taps==8?8:0),&sse),different=0;
    if(q->audit){
        unsigned cpu_sse=0;
        unsigned cpu_err=upsampled_pref_error(xd,cm,&mv,&params->var_params,&cpu_sse);
        different=(cpu_err!=err || cpu_sse!=sse);
        err=cpu_err;
        sse=cpu_sse;
    }
    vkcf_half_used(session,q->taps,phase,different,q->rows*q->columns*1024);
    unsigned cost=mv_err_cost(mv,&params->mv_cost_params)+err;
    if(cost<*besterr){
        *besterr=cost;*bestmv=mv;*distortion=(int)err;*sse1=sse;
    }
    return cost;
}
static MV vkcf_first_half(MACROBLOCKD* xd,const AV2_COMMON* cm,const SUBPEL_MOTION_SEARCH_PARAMS* params,
                          const VkcfCenterQuery* q,void* session,MV* bestmv,unsigned* besterr,unsigned* sse1,int* dist){
    const MV neighbor[4]={{0,-4},{0,4},{-4,0},{4,0}};
    unsigned costs[4];
    for(unsigned i=0;i<4;i++)
        costs[i]=vkcf_half_cost(xd,cm,params,q,session,neighbor[i],i+1,bestmv,besterr,sse1,dist);
    MV diag=get_best_diag_step(4,costs[0],costs[1],costs[2],costs[3]);
    unsigned id=5+2*(diag.row>0)+(diag.col>0);
    vkcf_half_cost(xd,cm,params,q,session,diag,id,bestmv,besterr,sse1,dist);
    return diag;
}
int vkcf_seed_search(MACROBLOCKD* xd,const AV2_COMMON* cm,
                     const SUBPEL_MOTION_SEARCH_PARAMS* ms_params,MV start_mv,MV* bestmv,
                     int* distortion,unsigned int* sse1,int_mv* last_mv_search_list,
                     const VkcfCenterQuery* seed,void* session) {
'@
Update-Source $m $signature $new
Update-Source $m '  besterr = upsampled_setup_center_error(xd, cm, bestmv, var_params,
                                         mv_cost_params, sse1, distortion);

  if (ms_params->center_error_out) *ms_params->center_error_out = besterr;' @'
  unsigned gpu_sse=0,gpu_err=seed?vkcf_dist(seed,0,&gpu_sse):0;
  if (seed && !seed->audit) {
    *distortion = (int)gpu_err;
    *sse1 = gpu_sse;
    besterr = gpu_err + mv_err_cost(*bestmv, mv_cost_params);
    vkcf_center_used(session,0,var_params->w*var_params->h);
  } else {
    besterr = upsampled_setup_center_error(xd,cm,bestmv,var_params,mv_cost_params,sse1,distortion);
    if(seed)vkcf_center_used(session,gpu_err!=(uint32_t)*distortion || gpu_sse!=*sse1,
                             var_params->w*var_params->h);
  }

  if (ms_params->center_error_out) *ms_params->center_error_out = besterr;
'@
Update-Source $m '    diag_step = first_level_check(xd, cm, iter_center_mv, bestmv, hstep,' @'
    if(seed && seed->taps && !iter && hstep==4 && !iter_center_mv.row && !iter_center_mv.col){
      diag_step=vkcf_first_half(xd,cm,ms_params,seed,session,bestmv,&besterr,sse1,distortion);
    }else
    diag_step = first_level_check(xd, cm, iter_center_mv, bestmv, hstep,
'@
$wrapper=@'
  return vkcf_seed_search(xd,cm,ms_params,start_mv,bestmv,distortion,sse1,last_mv_search_list,NULL,NULL);
}
'@
$marker='// The 8-bit twin of av2_find_best_sub_pixel_tree(): the search on the 8-bit views'
Update-Source $m $marker ($signature+"`n"+$wrapper+"`n"+$marker)
