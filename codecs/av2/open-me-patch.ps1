param([string]$AV2)
$f="$AV2/Source/Lib/Codec"
Update-Source "$f/pd_process.c" 'SvtErrorType svt_aom_send_picture_out(SequenceControlSet* scs, PictureParentControlSet* pcs,' @'
#include "vkcf_hooks.h"
static void vkcf_prepare_search(PictureParentControlSet* pcs) {
    void* session=pcs->scs->static_config.vkcf_session;
    if(!vkcf_av2_open_enabled(session) || pcs->slice_type==I_SLICE || pcs->is_overlay ||
       pcs->frame_resize_enabled || pcs->scs->static_config.num_views>1 ||
       pcs->scs->b64_size!=64 || ME_BLOCK_COUNT!=85 || !pcs->pa_ref_pic_wrapper ||
       svt_aom_is_pic_skipped(pcs))return;
    const unsigned count=pcs->av2_cm->ref_frames_info.num_total_refs;
    if(!count || count>7)return;
    VkcfMePlane planes[8]={0};
    const PictureBufferDesc* src=pcs->enhanced_pic;
    for(unsigned i=0;i<=count;i++){
        const ObjectWrapper* wrapper=i?pcs->ref_pa_pic_ptr_array[i-1]:pcs->pa_ref_pic_wrapper;
        if(!wrapper || !wrapper->object_ptr)return;
        const PaReferenceObject* ref=(const PaReferenceObject*)wrapper->object_ptr;
        const PictureBufferDesc* buf=ref->input_padded_pic;
        if(!src || !buf || !buf->y_buffer || buf->width!=src->width || buf->height!=src->height ||
            buf->y_stride<src->width || (!i && src->y_stride!=buf->y_stride))return;
        planes[i].data=buf->y_buffer;
        planes[i].stride=buf->y_stride;
        planes[i].id=ref->picture_number;
    }
    vkcf_av2_open_prepare(session,pcs,planes,count,src->width,src->height,
                          pcs->vkcf_map,pcs->vkcf_capacity,&pcs->vkcf_level);
}
SvtErrorType svt_aom_send_picture_out(SequenceControlSet* scs, PictureParentControlSet* pcs,
'@
Update-Source "$f/pd_process.c" '    for (uint32_t segment_index = 0; segment_index < pcs->me_segments_total_count; ++segment_index) {' @'
    // All PA refs are now pinned and ready. Publish one immutable table
    // before the first segment enters the motion worker FIFO.
    vkcf_prepare_search(pcs);
    for (uint32_t segment_index = 0; segment_index < pcs->me_segments_total_count; ++segment_index) {
'@
# The table is published before any segment enters the work queue. Its
# storage is immutable until every non-empty segment has reported completion.
foreach($name in 'motion_estimation.h','motion_estimation.c'){
    Update-Source "$f/$name" 'SvtErrorType svt_aom_motion_estimation_b64(' 'SvtErrorType svt_aom_motion_estimation_b64(const void* vkcf_view,'
}
Update-Source "$f/temporal_filtering.c" 'svt_aom_motion_estimation_b64(centre_pcs,' 'svt_aom_motion_estimation_b64(NULL, centre_pcs,'
Update-Source "$f/me_process.c" '                    // 64x64 Block Loop' @'
                    const uint32_t vkcf_blocks=(x_b64_end_index-x_b64_start_index)*(y_b64_end_index-y_b64_start_index);
                    const void* vkcf_view=vkcf_blocks ? vkcf_av2_open_segment(scs->static_config.vkcf_session,pcs) : NULL;
                    // 64x64 Block Loop
'@
Update-Source "$f/me_process.c" '                            svt_aom_motion_estimation_b64(' '                            svt_aom_motion_estimation_b64(vkcf_view,'
Update-Source "$f/me_process.c" '                            if (in_results_ptr->task_type == TASK_PAME) {
                                svt_block_on_mutex(pcs->me_processed_b64_mutex);
                                pcs->me_processed_b64_count++;
                                // We need to finish ME for all SBs to do GM
                                if (pcs->me_processed_b64_count == pcs->b64_total_count) {
                                    if (pcs->gm_ctrls.enabled && (!pcs->gm_ctrls.pp_enabled || pcs->gm_pp_detected)) {
                                        svt_aom_global_motion_estimation(pcs, input_pic);
                                    }
                                }

                                svt_release_mutex(pcs->me_processed_b64_mutex);
                            }
                        }
                    }' @'
                        }
                    }
                    if (vkcf_blocks) {
                        // The common CPU and GPU paths use the same completion barrier.
                        svt_block_on_mutex(pcs->me_processed_b64_mutex);
                        pcs->me_processed_b64_count+=vkcf_blocks;
                        if (pcs->me_processed_b64_count==pcs->b64_total_count) {
                            vkcf_av2_open_release(scs->static_config.vkcf_session,pcs);
                            if (pcs->gm_ctrls.enabled && (!pcs->gm_ctrls.pp_enabled || pcs->gm_pp_detected)) {
                                svt_aom_global_motion_estimation(pcs,input_pic);
                            }
                        }
                        svt_release_mutex(pcs->me_processed_b64_mutex);
                    }
'@
Update-Source "$f/motion_estimation.c" '    me_ctx->vkcf_session = pcs->scs->static_config.vkcf_session;' @'
    me_ctx->vkcf_session = pcs->scs->static_config.vkcf_session;
    if(vkcf_view && me_ctx->me_type==ME_OPEN_LOOP &&
       vkcf_av2_open_read(me_ctx->vkcf_session,vkcf_view,b64_origin_x/64,b64_origin_y/64,
                            me_ctx->num_of_ref_to_search,ME_BLOCK_COUNT,
                            me_ctx->p_sb_best_sad,me_ctx->p_sb_best_mv)){
        if(prune_ref && me_ctx->me_hme_prune_ctrls.enable_me_hme_ref_pruning)
            me_prune_ref(me_ctx);
    }else{
'@
Update-Source "$f/motion_estimation.c" '    if (me_ctx->me_type != ME_MCTF) {
        construct_me_candidate_array(pcs, me_ctx, b64_index);' @'
    }
    if (me_ctx->me_type != ME_MCTF) {
        construct_me_candidate_array(pcs, me_ctx, b64_index);
'@
