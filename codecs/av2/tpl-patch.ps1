param([string]$AV2)
$ErrorActionPreference='Stop'
$f="$AV2/Source/Lib/Codec"
$src="$f/src_ops_process.c"
Update-Source "$f/pcs.h" '    uint32_t *vkcf_map;' @'
    uint32_t *vkcf_map;
    void *vkcf_tpl;
'@
Update-Source "$f/pcs.c" '    object_ptr->vkcf_map = NULL;' @'
    object_ptr->vkcf_map = NULL;
    object_ptr->vkcf_tpl = NULL;
'@
Update-Source $src 'static void tpl_mc_flow_dispenser_sb_generic(EncodeContext* enc_ctx, SequenceControlSet* scs,' @'
#include "vkcf_hooks.h"
#include <stdlib.h>
// TPL searches use the original packed luma, not the 8-bit PA pictures.
// Publish one immutable table before scheduling workers. Its lifetime ends
// at the frame barrier, including when the picture recurs in another group.
typedef struct VkcfTplFrame {
    unsigned w,h,cells,refs,mode,block;
    VkcfTplPlane planes[8];
    uint32_t* starts;
    VkcfTplScore* scores;
} VkcfTplFrame;
static void vkcf_tpl_release(PictureParentControlSet* p){
    free(p->vkcf_tpl);
    p->vkcf_tpl=NULL;
}
static VkcfTplFrame* vkcf_tpl_prepare(PictureParentControlSet* p,SequenceControlSet* scs){
    void* owner=scs->static_config.vkcf_session;
    const TplControls* tc=&p->tpl_ctrls;
    const unsigned mode=vkcf_tpl_mode(owner);
    const bool wide=mode>=7 && tc->dispenser_search_level==1 && tc->subpel_depth==FULL_PEL &&
        tc->max_mv_starts==3 && tc->use_sad_in_src_search;
    if(!mode||scs->static_config.encoder_bit_depth!=SVT_TEN_BIT||
       p->tpl_src_data_ready||p->slice_type==I_SLICE||p->tpl_data.tpl_slice_type==I_SLICE||
       (!wide&&(tc->dispenser_search_level!=0||tc->subpel_depth!=HALF_PEL||tc->max_mv_starts!=1))||
       tc->subpel_search_type!=USE_2_TAPS||!p->pa_me_data||!p->tpl_data.base_pcs)return NULL;
    PictureBufferDesc* src=tpl_source_picture(p);
    const unsigned w=p->enhanced_pic->width,h=p->enhanced_pic->height;
    const unsigned n=p->av2_cm->ref_frames_info.num_total_refs;
    if(!src||!src->packed_flag||!src->y_buffer||!w||!h||w>8192||h>8192||((w|h)&15u)||
       src->width<w||src->height<h||src->y_stride<w||!n||n>7||n>p->pa_me_data->max_cand)return NULL;
    const unsigned cells=(w/16)*(h/16),slots=cells*n;
    VkcfTplFrame* t=(VkcfTplFrame*)calloc(1,sizeof(*t)+slots*(sizeof(uint32_t)+sizeof(VkcfTplScore)));
    if(!t)return NULL;
    t->w=w;t->h=h;t->cells=cells;t->refs=n;
    t->starts=(uint32_t*)(t+1);
    t->scores=(VkcfTplScore*)(t->starts+slots);
    for(unsigned i=0;i<slots;i++)t->starts[i]=0x80008000u;
    t->planes[0].pixels=(const uint16_t*)src->y_buffer;t->planes[0].stride=src->y_stride;
    t->planes[0].poc=p->picture_number;t->planes[0].view=p->view_id;
    unsigned valid=0;
    for(unsigned r=0;r<n;r++){
        const int group=p->tpl_data.ref_tpl_group_idx[r];
        if(group>0&&!p->tpl_data.base_pcs->tpl_valid_pic[group])continue;
        const PictureBufferDesc* ref=(const PictureBufferDesc*)p->tpl_data.tpl_ref_ds_ptr_array[r].picture_ptr;
        if(!ref||!ref->packed_flag||!ref->y_buffer||ref->width<w||ref->height<h||ref->y_stride<w)continue;
        t->planes[r+1].pixels=(const uint16_t*)ref->y_buffer;t->planes[r+1].stride=ref->y_stride;
        t->planes[r+1].poc=p->tpl_data.tpl_ref_ds_ptr_array[r].picture_number;
        t->planes[r+1].view=p->view_id;
        valid|=1u<<r;
    }
    const unsigned block=wide?32:16;
    t->block=block;
    unsigned used=0;
    for(unsigned sb=0;sb<p->b64_total_count && valid;sb++){
        const MeCandidate* list=p->pa_me_data->me_results[sb];
        if(!list)continue;
        unsigned bx=get_b64_org_x(p,sb),by=get_b64_org_y(p,sb);
        for(unsigned y=by;y<by+64&&y+block<=h;y+=block)for(unsigned x=bx;x<bx+64&&x+block<=w;x+=block){
            unsigned off=svt_aom_get_me_block_offset(x,y,wide?BLOCK_32X32:BLOCK_16X16,p->enable_me_8x8,p->enable_me_16x16);
            const MeCandidate* cand=list+off*p->pa_me_data->max_cand;
            for(unsigned r=0;r<n;r++){
                if(!(valid&(1u<<r))||!svt_aom_me_cand_valid(&cand[r]))continue;
                int dx=cand[r].mv.x,dy=cand[r].mv.y;
                int rx=(int)x+dx,ry=(int)y+dy;
                // Only use samples fully inside the visible picture, including the halo.
                const int margin=wide?0:1;
                if(rx<margin||ry<margin||rx+(int)block+margin>(int)w||ry+(int)block+margin>(int)h||
                   dx<-4096||dx>4095||dy<-4096||dy>4095)continue;
                t->starts[r*cells+(y/16)*(w/16)+x/16]=(uint16_t)dx|((uint32_t)(uint16_t)dy<<16);
                used|=1u<<r;
            }
        }
    }
    for(unsigned r=0;r<n;r++)if(!(used&(1u<<r)))t->planes[r+1].pixels=NULL;
    if(used&&wide){
        // Four 16x16 slots share a 32x32 origin. Speculate the above/left
        // PA starts and zero. Actual neighbours are checked at consumption.
        const unsigned pitch=w/16;
        for(unsigned r=0;r<n;r++)if(used&(1u<<r)){
            uint32_t* v=t->starts+r*cells;
            for(unsigned y=0;y+32<=h;y+=32)for(unsigned x=0;x+32<=w;x+=32){
                const unsigned i=(y/16)*pitch+x/16;
                if(v[i]==0x80008000u)continue;
                const uint32_t a=y?v[i-2*pitch]:0x80008000u;
                const uint32_t b=x?v[i-2]:0x80008000u;
                if(a!=v[i])v[i+1]=a;
                if(b!=v[i]&&b!=a)v[i+pitch]=b;
                if(v[i]&&a&&b)v[i+pitch+1]=0;
            }
        }
        t->mode=vkcf_tpl_search32(owner,w,h,t->planes,n,t->starts,t->scores);
    }else t->mode=used?vkcf_tpl_search(owner,w,h,t->planes,n,t->starts,t->scores):0;
    if(!t->mode){free(t);return NULL;}
    return t;
}
static void tpl_mc_flow_dispenser_sb_generic(EncodeContext* enc_ctx, SequenceControlSet* scs,
'@
Update-Source $src '    uint32_t size      = size_array[dispenser_search_level];' @'
    const VkcfTplFrame* const gpu_tpl=(const VkcfTplFrame*)pcs->vkcf_tpl;
    unsigned tpl_used=0,tpl_diff=0,tpl_native=0;
    unsigned tpl_sad=0,tpl_winners=0,tpl_sad_diff=0;
    uint32_t size      = size_array[dispenser_search_level];
'@
Update-Source $src '                    unsigned int err;
                    const MV     rel = tpl_av2_subpel_search(
                        pcs->av2_cm, tpl_xd, &pcs->tpl_ctrls, vfp, ref_patch, ref_stride, src16, size, &limits, &err);' @'
                    unsigned int err;
                    MV rel;
                    const VkcfTplScore* match=NULL;
                    if(gpu_tpl && size==gpu_tpl->block && (size==32||cand_count==1) && (unsigned)ref<gpu_tpl->refs &&
                       mb_origin_x+size<=gpu_tpl->w && mb_origin_y+size<=gpu_tpl->h &&
                       !((mb_origin_x|mb_origin_y)&(size-1)) &&
                       gpu_tpl->planes[0].pixels==(const uint16_t*)src_pic->y_buffer &&
                       gpu_tpl->planes[0].stride==src_pic->y_stride &&
                       gpu_tpl->planes[1+ref].pixels==(const uint16_t*)ref_pic_ptr->y_buffer &&
                       gpu_tpl->planes[1+ref].stride==ref_pic_ptr->y_stride){
                        const unsigned slot=ref*gpu_tpl->cells+(mb_origin_y/16)*(gpu_tpl->w/16)+mb_origin_x/16;
                        const uint32_t key=(uint16_t)(cand_x[i]>>3)|((uint32_t)(uint16_t)(cand_y[i]>>3)<<16);
                        for(unsigned j=0;j<(size==32?4u:1u);j++){
                            const unsigned pos=slot+(j&1u)+(j>>1)*(gpu_tpl->w/16);
                            const VkcfTplScore* score=gpu_tpl->scores+pos;
                            if(key!=0x80008000u && gpu_tpl->starts[pos]==key &&
                               (size==32?((score->index&255u)==12 && score->err<=67108864u):
                                         ((score->index&255u)<25 && score->err<=16777216u))){
                                match=score;
                                break;
                            }
                        }
                    }
                    if(!match || !(gpu_tpl->mode&1u)){
                        rel=tpl_av2_subpel_search(pcs->av2_cm,tpl_xd,&pcs->tpl_ctrls,vfp,
                                                  ref_patch,ref_stride,src16,size,&limits,&err);
                    }
                    if(match){
                        const int idx=(int)(match->index&255u);
                        const int row=(idx/5-2)*4,col=(idx%5-2)*4;

                        ++tpl_used;
                        if(!(gpu_tpl->mode&1u))tpl_diff+=err!=match->err||rel.row!=row||rel.col!=col;
                        else {err=match->err;rel.row=(int16_t)row;rel.col=(int16_t)col;}
                    }else ++tpl_native;
'@
Update-Source $src '        result_model_store(pcs, &tpl_stats, ref_idx, ref_mvs, mb_origin_x, mb_origin_y, size);
    }' @'
        result_model_store(pcs, &tpl_stats, ref_idx, ref_mvs, mb_origin_x, mb_origin_y, size);
    }
    if(gpu_tpl&&gpu_tpl->block==32&&tpl_used)vkcf_tpl_wide_count(scs->static_config.vkcf_session,tpl_used,tpl_sad);
    if(tpl_sad)vkcf_tpl_sad_count(scs->static_config.vkcf_session,tpl_sad,tpl_sad_diff,tpl_winners);
    if((tpl_used||tpl_native) && vkcf_tpl_mode(scs->static_config.vkcf_session))vkcf_tpl_count(scs->static_config.vkcf_session,tpl_used,tpl_diff,tpl_native);
'@
Update-Source $src '                    if (err < best_err) {
                        best_err  = err;' @'
                    if (err < best_err) {
                        gpu_final=match && gpu_tpl->mode>=5 && (match->index&0x80000000u) &&
                            pcs->tpl_ctrls.use_sad_in_src_search ? match : NULL;
                        best_err  = err;
'@
Update-Source $src '            int64_t inter_cost;' @'
            int64_t inter_cost;
            bool gpu_winner=false;
'@
Update-Source $src '                unsigned int         best_err  = UINT32_MAX;' @'
                unsigned int         best_err  = UINT32_MAX;
                const VkcfTplScore* gpu_final=NULL;
'@
Update-Source $src '                // Prediction: AVM filter for sub-pel, else straight from the patch' @'
                // Keep the motion vectors for TPL dependency propagation. Delay
                // construction of the winning predictor until every cost is known.
                if(gpu_final){
                    ++tpl_sad;
                    if(gpu_tpl->mode&1u){
                        inter_cost=(gpu_final->index>>8)&262143u;
                        if(inter_cost<best_inter_cost){
                            best_ref_poc=pcs->tpl_data.tpl_ref_ds_ptr_array[ref].picture_number;
                            best_rf_idx=ref;
                            best_inter_cost=inter_cost;
                            final_best_mv=best_mv;
                            gpu_winner=true;
                        }
                        continue;
                    }
                }
                // Prediction: AVM filter for sub-pel, else straight from the patch
'@
Update-Source $src '                    inter_cost = vfp->sdf(src16, size, pred, pred_stride);' @'
                    inter_cost = vfp->sdf(src16, size, pred, pred_stride);
                    if(gpu_final)tpl_sad_diff+=inter_cost!=((gpu_final->index>>8)&262143u);
'@
Update-Source $src '                    best_ref_poc    = pcs->tpl_data.tpl_ref_ds_ptr_array[ref].picture_number;' @'
                    gpu_winner=gpu_final!=NULL;
                    best_ref_poc    = pcs->tpl_data.tpl_ref_ds_ptr_array[ref].picture_number;
'@
Update-Source $src '            if (best_rf_idx != -1) {
                uint16_t eob = 0;' @'
            if (best_rf_idx != -1) {
                uint16_t eob = 0;
                if(gpu_winner){
                    const PictureBufferDesc* selected=(const PictureBufferDesc*)pcs->tpl_data.tpl_ref_ds_ptr_array[best_rf_idx].picture_ptr;
                    ++tpl_winners;
                    uint16_t* dest=!(gpu_tpl->mode&1u)?pred16:best_pred16;
                    tpl_inter_pred_from_ref(selected,&sf,mb_origin_x,mb_origin_y,size,final_best_mv,bd,patch,dest);
                    if(!(gpu_tpl->mode&1u))tpl_sad_diff+=memcmp(best_pred16,dest,size*size*sizeof(*dest))!=0;
                }
'@
Update-Source $src '        pcs->tpl_disp_coded_sb_count = 0;' @'
        pcs->tpl_disp_coded_sb_count = 0;
        pcs->vkcf_tpl=vkcf_tpl_prepare(pcs,scs);
'@
Update-Source $src '            if (svt_get_empty_object(context_ptr->sbo_output_fifo_ptr, &out_results_wrapper) != SVT_ErrorNone) {
                return;' @'
            if (svt_get_empty_object(context_ptr->sbo_output_fifo_ptr, &out_results_wrapper) != SVT_ErrorNone) {
                vkcf_tpl_release(pcs);
                return;
'@
Update-Source $src '    // padding current recon picture' @'
    vkcf_tpl_release(pcs);
    // padding current recon picture
'@
