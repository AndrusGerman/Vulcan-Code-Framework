param([string]$AV2)
$path="$AV2/Source/Lib/Codec/temporal_filtering.c"
Update-Source $path 'SvtErrorType svt_av2_init_temporal_filtering(PictureParentControlSet** pcs_list, PictureParentControlSet* centre_pcs,' @'
#include "vkcf_hooks.h"
// Runs inside the existing preparation mutex. 2 means that all segments
// have their results already, but still must signal the normal completion fence.
static int vkcf_filter_picture(PictureParentControlSet** list, PictureParentControlSet* center, int chroma) {
    const int past=center->past_altref_nframes, future=center->future_altref_nframes;
    const PictureBufferDesc* dst=center->enhanced_pic;
    if (!dst || center->scs->static_config.pred_structure==LOW_DELAY ||
        center->scs->static_config.encoder_bit_depth!=10 || center->scs->subsampling_x!=1 ||
        center->scs->subsampling_y!=1 || !(past+future)) return 0;
    VkcfTfPic pics[5]={0};
    int indices[5]={past}, n=1;
    for(int d=1; n<5 && d<=MAX(past,future); ++d){
        if(d<=past)indices[n++]=past-d;
        if(n<5 && d<=future)indices[n++]=past+d;
    }
    for(int i=0;i<n;++i){
        const PictureBufferDesc* f=list[indices[i]]->enhanced_pic;
        if(!f || f->width!=dst->width || f->height!=dst->height ||
           f!=list[indices[i]]->enhanced_unscaled_pic)return 0;
        pics[i].hi[0]=f->y_buffer; pics[i].hi[1]=f->u_buffer; pics[i].hi[2]=f->v_buffer;
        pics[i].lo[0]=f->y_buffer_bit_inc; pics[i].lo[1]=f->u_buffer_bit_inc; pics[i].lo[2]=f->v_buffer_bit_inc;
        pics[i].stride[0]=f->y_stride; pics[i].stride[1]=f->u_stride; pics[i].stride[2]=f->v_stride;
    }
    for(int c=0;c<(chroma?3:1);++c){
        unsigned pad=dst->border>>(c!=0);
        if(!center->altref_buffer_highbd[c])return 0;
        pics[0].dst[c]=center->altref_buffer_highbd[c]+pad*pics[0].stride[c]+pad;
    }
    return vkcf_av2_temporal(center->scs->static_config.vkcf_session,pics,n-1,dst->width,dst->height,chroma,
                             &center->tf_tot_horz_blks,&center->tf_tot_vert_blks);
}
SvtErrorType svt_av2_init_temporal_filtering(PictureParentControlSet** pcs_list, PictureParentControlSet* centre_pcs,
'@
Update-Source $path '        centre_pcs->temp_filt_prep_done = 1;' @'
        centre_pcs->temp_filt_prep_done = vkcf_filter_picture(pcs_list,centre_pcs,me_context_ptr->me_ctx->tf_chroma) ? 2 : 1;
'@
Update-Source $path '            if (is_highbd && i != centre_pcs->past_altref_nframes) {' @'
            if (centre_pcs->temp_filt_prep_done!=2 && is_highbd && i != centre_pcs->past_altref_nframes) {
'@
Update-Source $path '    if (centre_pcs->scs->static_config.pred_structure == LOW_DELAY) {
        produce_temporally_filtered_pic_ld(pcs_list,' @'
    if (centre_pcs->temp_filt_prep_done==2) {
        // GPU has written the center planes. Retain the segment counter below.
    } else if (centre_pcs->scs->static_config.pred_structure == LOW_DELAY) {
        produce_temporally_filtered_pic_ld(pcs_list,
'@
Update-Source $path '                if (i != centre_pcs->past_altref_nframes) {
                    SVT_FREE_ARRAY(pcs_list[i]->altref_buffer_highbd[PLANE_Y]);' @'
                if (centre_pcs->temp_filt_prep_done!=2 && i != centre_pcs->past_altref_nframes) {
                    SVT_FREE_ARRAY(pcs_list[i]->altref_buffer_highbd[PLANE_Y]);
'@
