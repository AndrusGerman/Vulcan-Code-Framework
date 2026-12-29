param([string]$AV2)
$f="$AV2/Source/Lib/Codec"
$pick="$f/avm_compat/av2/encoder/pickcdef"
Update-Source "$pick.h" '    uint16_t cand_mask[2];' @'
    uint16_t cand_mask[2];
    void *vkcf_session;
    const uint32_t *vkcf_dirs, *vkcf_costs, *vkcf_uv;
    unsigned vkcf_stride, vkcf_audit, vkcf_cols[2];
'@
# Store the map behind the immutable luma shadow. It is published before
# segment workers run and released by the existing shadow destructor.
Update-Source "$f/enc_cdef.c" 'void svt_aom_cdef_build_shadows(SequenceControlSet* scs, PictureControlSet* pcs) {' @'
#include "vkcf_hooks.h"
static unsigned vkcf_cdef_width(PictureControlSet* pcs) {
    AV2_COMMON* cm=pcs->ppcs->av2_cm;
    unsigned width=cm->mi_params.mi_cols*MI_SIZE, height=cm->mi_params.mi_rows*MI_SIZE;
    if((width|height)&7u || !width || !height || cm->seq_params.bit_depth!=AVM_BITS_10 ||
        pcs->ppcs->cdef_search_ctrls.cdef_pick_method==CDEF_PICK_FROM_Q ||
        !vkcf_cdef_enabled(pcs->scs->static_config.vkcf_session))return 0;
    return width;
}
void svt_aom_cdef_build_shadows(SequenceControlSet* scs, PictureControlSet* pcs) {
'@
Update-Source "$f/enc_cdef.c" '        SVT_MALLOC_NO_CHECK(pcs->cdef_shadow_recon[pli], sz);' @'
        const unsigned map_width=pli==0?vkcf_cdef_width(pcs):0;
        const int trials=map_width && vkcf_cdef_enabled(scs->static_config.vkcf_session)>=2 &&
            ppcs->cdef_search_ctrls.cdef_pick_method==CDEF_FAST_SEARCH_LVL3;
        const int chroma=trials && num_planes==3 && av2cm->seq_params.subsampling_x==1 &&
            av2cm->seq_params.subsampling_y==1 && vkcf_cdef_enabled(scs->static_config.vkcf_session)==3;
        size_t extra=map_width?sizeof(uint32_t)*(1+(size_t)(map_width/8)*(height/8)*(chroma?31:trials?11:1)):0;
        SVT_MALLOC_NO_CHECK(pcs->cdef_shadow_recon[pli], sz+extra);
'@
Update-Source "$f/enc_cdef.c" '        cdef_load_plane(pcs->cdef_shadow_src[pli], stride, height, input_pic, pli, is_16bit);
    }
}' @'
        cdef_load_plane(pcs->cdef_shadow_src[pli], stride, height, input_pic, pli, is_16bit);
    }
    // All three immutable planes must be ready before dispatch.
    unsigned map_width=vkcf_cdef_width(pcs);
    if(map_width){
        int stride,height;
        cdef_plane_dims(av2cm,0,mi_cols,mi_rows,&stride,&height);
        const int level=vkcf_cdef_enabled(scs->static_config.vkcf_session);
        const int trials=level>=2 && ppcs->cdef_search_ctrls.cdef_pick_method==CDEF_FAST_SEARCH_LVL3;
        VkcfCdefUv uv={0};
        if(trials && level==3 && num_planes==3 && av2cm->seq_params.subsampling_x==1 && av2cm->seq_params.subsampling_y==1){
            uv.u=pcs->cdef_shadow_recon[1];uv.u_src=pcs->cdef_shadow_src[1];
            uv.v=pcs->cdef_shadow_recon[2];uv.v_src=pcs->cdef_shadow_src[2];
            uv.mask=ppcs->cdef_search_ctrls.cand_mask[1];
        }
        uint32_t* tail=(uint32_t*)(pcs->cdef_shadow_recon[0]+(size_t)stride*height);
        tail[0]=vkcf_cdef_dispatch(scs->static_config.vkcf_session,pcs->cdef_shadow_recon[0],
                                   stride,map_width,height,tail+1,trials?pcs->cdef_shadow_src[0]:NULL,
                                   ppcs->cdef_search_ctrls.cand_mask[0],
                                   3+(clamp(av2cm->quant_params.base_qindex-2*MAXQ_OFFSET,0,255)>>6),uv.u?&uv:NULL);
    }
}
'@
Update-Source "$f/enc_cdef.c" '    ctx.cand_mask[0] = ppcs->cdef_search_ctrls.cand_mask[0];' @'
    ctx.vkcf_dirs=ctx.vkcf_costs=ctx.vkcf_uv=NULL;
    unsigned map_width=vkcf_cdef_width(pcs);
    if(map_width){
        const uint32_t* tail=(const uint32_t*)(pcs->cdef_shadow_recon[0]+(size_t)frame.strides[0]*frame.heights[0]);
        if(tail[0]){
            ctx.vkcf_session=scs->static_config.vkcf_session;
            ctx.vkcf_stride=map_width/8;
            ctx.vkcf_dirs=tail+1;
            ctx.vkcf_audit=(tail[0]&2)!=0;
            const size_t blocks=(size_t)ctx.vkcf_stride*(frame.heights[0]/8);
            ctx.vkcf_cols[0]=(tail[0]>>8)&255u;
            ctx.vkcf_cols[1]=tail[0]>>16;
            if(tail[0]&4)ctx.vkcf_costs=tail+1+blocks;
            if(tail[0]&8)ctx.vkcf_uv=tail+1+(1+ctx.vkcf_cols[0])*blocks;
        }
    }
    ctx.cand_mask[0] = ppcs->cdef_search_ctrls.cand_mask[0];
'@
Update-Source "$pick.c" 'void av2_cdef_search(const YV12_BUFFER_CONFIG* frame, const YV12_BUFFER_CONFIG* ref, AV2_COMMON* cm, MACROBLOCKD* xd,' @'
#include "vkcf_hooks.h"
void av2_cdef_search(const YV12_BUFFER_CONFIG* frame, const YV12_BUFFER_CONFIG* ref, AV2_COMMON* cm, MACROBLOCKD* xd,
'@
Update-Source "$pick.c" '                if (pli == 0 && ctx->cand_mask[0] && !(ctx->cand_mask[0] == 1 && ctx->cand_mask[1] == 1)) {' @'
                if(pli==0 && ctx->vkcf_dirs && !(ctx->cand_mask[0]==1 && ctx->cand_mask[1]==1)){
                    if(ctx->vkcf_audit)av2_cdef_find_dirs(in,dlist,var,cdef_count,coeff_shift,dir);
                    unsigned errors=0;
                    for(int n=0;n<cdef_count;n++){
                        unsigned bx=dlist[n].bx, by=dlist[n].by;
                        uint32_t pair=ctx->vkcf_dirs[(fbr*8+by)*ctx->vkcf_stride+fbc*8+bx];
                        if(ctx->vkcf_audit)errors+=(pair!=(((uint32_t)var[by][bx]<<3)|(uint32_t)dir[by][bx]));
                        else{dir[by][bx]=pair&7;var[by][bx]=pair>>3;}
                    }
                    vkcf_cdef_used(ctx->vkcf_session,cdef_count,errors);
                    dirinit=1;
                }else if (pli == 0 && ctx->cand_mask[0] && !(ctx->cand_mask[0] == 1 && ctx->cand_mask[1] == 1)) {
'@
Update-Source "$pick.c" '                    int pri_strength, sec_strength;
                    get_cdef_filter_strengths(pick_method, &pri_strength, &sec_strength, gi);' @'
                    uint64_t vkcf_sse=0;
                    const bool vkcf_trial=(pli==0?ctx->vkcf_costs:ctx->vkcf_uv)!=NULL && gi<10;
                    if(vkcf_trial){
                        // gi was admitted by cand_mask. Compact chroma always
                        // includes the identity cost at column zero for lossless.
                        const unsigned cols=ctx->vkcf_cols[pli>0];
                        unsigned col=(unsigned)gi;
                        if(cols<10){
                            unsigned lower=((unsigned)cand_mask | (pli>0)) & ((1u<<gi)-1u);
                            col=0;
                            for(;lower;lower&=lower-1)++col;
                        }
                        // Accumulate only the active 8x8s before the single
                        // normalization, including large 128 and 256 blocks.
                        for(int n=0;n<cdef_count;n++){
                            unsigned block=(fbr*8+dlist[n].by)*ctx->vkcf_stride+fbc*8+dlist[n].bx;
                            if(pli==0)vkcf_sse+=ctx->vkcf_costs[block*cols+col];
                            else vkcf_sse+=ctx->vkcf_uv[(2*block+pli-1)*cols+(dlist[n].chroma_lossless?0:col)];
                        }
                        vkcf_sse>>=2*coeff_shift;
                        if(!ctx->vkcf_audit){
                            if(pli<2)mse[pli][fb][gi]=vkcf_sse;
                            else mse[1][fb][gi]+=vkcf_sse;
                            vkcf_cdef_cost(ctx->vkcf_session,pli,0);
                            continue;
                        }
                    }
                    int pri_strength, sec_strength;
                    get_cdef_filter_strengths(pick_method, &pri_strength, &sec_strength, gi);
'@
Update-Source "$pick.c" '                    // Store per-strength MSE by absolute fb index; the unfiltered (gi==0)' @'
                    if(vkcf_trial && ctx->vkcf_audit)
                        vkcf_cdef_cost(ctx->vkcf_session,pli,vkcf_sse!=curr_mse);
                    // Store per-strength MSE by absolute fb index; the unfiltered (gi==0)
'@
