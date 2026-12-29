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
    // reference plan and the number of concurrent coding pictures stay native.
    const bool compact = !is_low_delay && num_views==1 && !overlay && !scs->allintra &&
        !scs->static_config.avif && scs->static_config.pass==0 &&
        scs->static_config.rate_control_mode==SVT_AV2_RC_MODE_CQP_OR_CRF &&
        lp>PARALLEL_LEVEL_3 && mg_size>=8 && vkcf_compact_pools(scs->static_config.vkcf_session);
    const uint32_t n_extra_mg = (compact || lp <= PARALLEL_LEVEL_3 || is_low_delay) ? 0 : 1;
    vkcf_pool_sample(scs->static_config.vkcf_session,0,compact ? (1+mg_size) : 0);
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
