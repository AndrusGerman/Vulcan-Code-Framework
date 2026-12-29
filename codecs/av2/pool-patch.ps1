param([string]$AV2)
$ErrorActionPreference='Stop'
$enc="$AV2/Source/Lib/Globals/enc_handle.c"
Update-Source $enc '#include "svt_log.h"' @'
#include "svt_log.h"
#include "vkcf_hooks.h"
'@
Update-Source $enc '    const uint32_t n_extra_mg = (lp <= PARALLEL_LEVEL_3 || is_low_delay) ? 0 : 1;' @'
    // Retain SVT's calculated minima, including delayed-I and EOS slots.
    // Only the extra buffered mini-GOP is optional. Worker counts, lookahead,
    // reference plan stay native. Policy 3 also limits concurrent pictures.
    const bool compact = !is_low_delay && num_views==1 && !overlay && !scs->allintra &&
        !scs->static_config.avif && scs->static_config.pass==0 &&
        scs->static_config.rate_control_mode==SVT_AV2_RC_MODE_CQP_OR_CRF &&
        lp>PARALLEL_LEVEL_3 && mg_size>=8 && vkcf_compact_pools(scs->static_config.vkcf_session);
    const uint32_t n_extra_mg = (compact || lp <= PARALLEL_LEVEL_3 || is_low_delay) ? 0 : 1;
    vkcf_pool_sample(scs->static_config.vkcf_session,0,compact ? (1+mg_size) : 0);
'@
# Diagnostic only. Apply the normal two-picture SVT capacity before
# computing dependent FIFO lengths and worker limits. Do not change LP,
# the number of lookahead groups, the reference plan or GOP structure.
Update-Source $enc '        scs->picture_control_set_pool_init_count_child = scs->enc_dec_pool_init_count = clamp(4, min_child, max_child);' @'
        const unsigned concurrent=compact && vkcf_compact_pools(scs->static_config.vkcf_session)==3 ? 2u : 4u;
        scs->picture_control_set_pool_init_count_child = scs->enc_dec_pool_init_count = clamp(concurrent, min_child, max_child);
'@
# Sample private commit before each pool and at the end of initialization.
$probes=@(
    @('        SVT_NEW(enc_handle_ptr->picture_parent_control_set_pool_ptr,','scs->picture_control_set_pool_init_count'),
    @('        SVT_NEW(enc_handle_ptr->me_pool_ptr,','scs->me_pool_init_count'),
    @('        SVT_NEW(enc_handle_ptr->enc_dec_pool_ptr,','scs->enc_dec_pool_init_count'),
    @('        SVT_NEW(enc_handle_ptr->picture_control_set_pool_ptr,','scs->picture_control_set_pool_init_count_child'),
    @('        create_ref_buf_descs(enc_handle_ptr, single_thread);','scs->reference_picture_buffer_init_count'),
    @('        create_pa_ref_buf_descs(enc_handle_ptr, single_thread);','scs->pa_reference_picture_buffer_init_count'),
    @('    SVT_NEW(enc_handle_ptr->input_cmd_resource_ptr,','scs->input_buffer_fifo_init_count'),
    @('    // SvtBufferHeaderType Output Stream','scs->output_stream_buffer_fifo_init_count'),
    @('        SVT_ALLOC_PTR_ARRAY(scs->enc_ctx->packetization_reorder_queue, scs->enc_ctx->packetization_reorder_queue_size);','scs->total_process_init_count'),
    @('    enc_handle_ptr->initialized = return_error == SVT_ErrorNone;','scs->enc_dec_process_init_count')
)
for($i=0;$i -lt $probes.Count;$i++){
    $line=$probes[$i][0]
    $indent=$line.Substring(0,$line.Length-$line.TrimStart().Length)
    Update-Source $enc $line "${indent}vkcf_pool_sample(scs->static_config.vkcf_session,$($i+1),$($probes[$i][1]));`n$line"
}
# Keep the SVT resource manager's logical pool intact. Only its picture
# manager consumes empty references, before publishing them to workers.
$ref="$AV2/Source/Lib/Codec/reference_object.c"
Update-Source $ref '#include "reference_object.h"' @'
#include "reference_object.h"
#include "vkcf_hooks.h"
'@
Update-Source $ref 'SvtErrorType svt_reference_object_creator(Ptr* object_dbl_ptr, Ptr object_init_data_ptr) {' @'
typedef struct VkcfPendingReference {
    ReferenceObject object;
    ReferenceObjectDescInitData init;
} VkcfPendingReference;

// Pending objects own only their calloc allocation. A normal SVT constructor
// replaces this marker with the native destructor before allocating planes.
static void vkcf_pending_dctor(Ptr p) { (void)p; }

SvtErrorType vkcf_prepare_svt_ref(ReferenceObject* obj, void* session) {
    if (obj->dctor != vkcf_pending_dctor) {
        if (vkcf_compact_pools(session)>=2) vkcf_pool_ref(session,2);
        return SVT_ErrorNone;
    }
    VkcfPendingReference* pending=(VkcfPendingReference*)obj;
    const SvtErrorType err=svt_reference_object_ctor(obj,&pending->init);
    if (err==SVT_ErrorNone) vkcf_pool_ref(session,1);
    else vkcf_pool_ref(session,3);
    return err;
}

SvtErrorType svt_reference_object_creator(Ptr* object_dbl_ptr, Ptr object_init_data_ptr) {
    const ReferenceObjectDescInitData* init=(const ReferenceObjectDescInitData*)object_init_data_ptr;
    const SvtAv2EncConfiguration* cfg=init->static_config;
    if (cfg && vkcf_compact_pools(cfg->vkcf_session)>=2 &&
        cfg->encoder_bit_depth==SVT_TEN_BIT && cfg->num_views==1 && cfg->resize_mode==RESIZE_NONE &&
        cfg->level_of_parallelism!=1 && cfg->pass==0 && !cfg->avif && !cfg->enable_overlays &&
        cfg->pred_structure!=LOW_DELAY && cfg->rate_control_mode==SVT_AV2_RC_MODE_CQP_OR_CRF) {
        *object_dbl_ptr=NULL;
        VkcfPendingReference* pending=NULL;
        SVT_CALLOC(pending,1,sizeof(*pending));
        pending->init=*init; // Copy stack descriptor. static_config belongs to scs.
        pending->object.dctor=vkcf_pending_dctor;
        *object_dbl_ptr=&pending->object;
        vkcf_pool_ref(cfg->vkcf_session,0);
        return SVT_ErrorNone;
    }
'@
$mgr="$AV2/Source/Lib/Codec/pic_manager_process.c"
Update-Source $mgr '#include "reference_object.h"' @'
#include "reference_object.h"
SvtErrorType vkcf_prepare_svt_ref(ReferenceObject*, void*);
'@
Update-Source $mgr '            output_status = svt_get_empty_object(context_ptr->recon_coef_fifo_ptr, &enc_dec_wrapper);' @'
            if (ref_pic_wrapper) {
                // Exclusive checkout. A recycled slot already has its buffers.
                output_status=vkcf_prepare_svt_ref((ReferenceObject*)ref_pic_wrapper->object_ptr,
                                                   scs->static_config.vkcf_session);
                if (output_status!=SVT_ErrorNone) {
                    svt_release_object(ref_pic_wrapper);
                    enc_ctx->app_callback_ptr->error_handler(enc_ctx->app_callback_ptr->handle,
                                                            (uint32_t)SVT_ErrorInsufficientResources);
                    preserve_picture_manager_input_on_backpressure(context_ptr,input_pic_demux_wrapper,
                                                                SVT_NoErrorFifoShutdown);
                    return SVT_NoErrorFifoShutdown;
                }
            }
            output_status = svt_get_empty_object(context_ptr->recon_coef_fifo_ptr, &enc_dec_wrapper);
'@
