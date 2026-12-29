param([string]$AV2)
$ErrorActionPreference='Stop'
# Instrument only successful FIFO iterations. Snapshot the session before
# publishing or releasing an input. Other workers may recycle the PCS.
function Add-PipelineClock([string]$file,[string]$kernel,[int]$stage,[string]$anchor,[string]$owner='scs'){
    $path="$AV2/Source/Lib/Codec/${file}_process.c"
    $src=[IO.File]::ReadAllText($path).Replace("`r","")
    $start=$src.IndexOf("SvtErrorType svt_aom_${kernel}_kernel_iter(void* context) {")
    if($start -lt 0){throw "Missing pipeline stage $file"}
    $end=$src.IndexOf("`n}",$start)
    $body=$src.Substring($start,$end-$start)
    $stop=$body.LastIndexOf('return SVT_ErrorNone;')
    $a=[regex]::Match($body,$anchor)
    if(!$a.Success -or $stop -le $a.Index+$a.Length){throw "Unexpected pipeline stage $file"}
    $next=$body.Insert($stop,"vkcf_me_time(vkcf_pipeline_owner,$stage,vkcf_pipeline_start);`n    ")
    $capture="void *vkcf_pipeline_owner=$owner->static_config.vkcf_session;"
    if($file -eq 'rc'){
        $capture='void *vkcf_pipeline_owner=NULL;'
        $next=[regex]::Replace($next,'scs  = p?pcs->scs;',('$0'+"`n            vkcf_pipeline_owner=scs->static_config.vkcf_session;"))
        if([regex]::Matches($next,'vkcf_pipeline_owner=scs').Count -ne 2){throw 'Rate control branches'}
    }
    $next=$next.Insert($a.Index+$a.Length,"`n    $capture`n    const uint64_t vkcf_pipeline_start=vkcf_me_clock();")
    Update-Source $path $body ("#include `"vkcf_hooks.h`"`n"+$next)
}
Add-PipelineClock resource_coordination resource_coordination 64 'scs = context_ptr->scs_instance->scs;'
Add-PipelineClock pic_analysis picture_analysis 65 'pcs->enhanced_unscaled_pic = pcs->enhanced_pic;' 'pcs->scs'
Add-PipelineClock pd picture_decision 66 'scs\s*= pcs->scs;'
Add-PipelineClock initial_rc initial_rate_control 67 'const bool resume_drain = [^;]+;' 'pcs->scs'
Add-PipelineClock pic_manager picture_manager 68 'if \(enc_ctx == NULL\) \{[^}]+\}'
Add-PipelineClock rc rate_control 69 'RateControlTaskTypes task_type = rc_tasks->task_type;'
Add-PipelineClock md_config mode_decision_configuration 70 'scs\s*= pcs->scs;'
Add-PipelineClock packetization packetization 71 'scs\s*= pcs->scs;'

# Split the single configuration worker into non-overlapping sections.
$cfg="$AV2/Source/Lib/Codec/md_config_process.c"
# Before temporal units are assembled, the RC byte count belongs to one coded picture.
Update-Source "$AV2/Source/Lib/Codec/packetization_process.c" '    pcs->ppcs->total_num_bits = (uint64_t)output_stream_ptr->n_filled_len << 3;' @'
    pcs->ppcs->total_num_bits = (uint64_t)output_stream_ptr->n_filled_len << 3;
    vkcf_frame_size(vkcf_pipeline_owner,pcs->picture_number,output_stream_ptr->n_filled_len,
        pcs->ppcs->temporal_layer_index,frm_hdr->quantization_params.base_q_idx,
        frm_hdr->frame_type,pcs->ppcs->is_ref,frm_hdr->show_frame,av2cm->features.tip_frame_mode);
'@
function Split-ConfigClock([string]$marker,[string]$id,[string]$tail=''){
    $next="        vkcf_me_time(vkcf_pipeline_owner,$id,vkcf_config_start);`n        vkcf_config_start=vkcf_me_clock();`n"
    Update-Source $cfg $marker ($next+$tail+$marker)
}
Update-Source $cfg '        pcs->min_me_clpx               = 0;' @'
        uint64_t vkcf_config_start=vkcf_pipeline_start;
        pcs->min_me_clpx               = 0;
'@
Split-ConfigClock '        // The 16-bit source of 10-bit encodes' '80'
Split-ConfigClock '        // av2_setup_ref_frame_sides() is called unconditionally first.' '81'
Split-ConfigClock '        av2_enc_setup_tip_frame(pcs->ppcs->av2_cm,' '82'
Split-ConfigClock '        // TIP-first: decide whether the normal encode is skipped' '(!pcs->ppcs->av2_cm->features.tip_frame_mode ? 83 : pcs->ppcs->av2_cm->has_both_sides_refs ? 84 : 85)'
Split-ConfigClock '        if (pcs->tip_first_skip) {' '(pcs->tip_first_skip ? 86 : 87)'
Split-ConfigClock '        // Post the results to the MD processes' '88'
Update-Source $cfg '        vkcf_me_time(vkcf_pipeline_owner,70,vkcf_pipeline_start);' @'
        vkcf_me_time(vkcf_pipeline_owner,89,vkcf_config_start);
        vkcf_me_time(vkcf_pipeline_owner,70,vkcf_pipeline_start);
'@
