param([string]$AV2,[switch]$FFmpeg)
$ErrorActionPreference='Stop'
function Update-Source($path,$find,$replacement,[int]$count=1){
    $file=(Resolve-Path -LiteralPath $path).Path
    $src=[IO.File]::ReadAllText($file).Replace("`r","")
    if(([regex]::Matches($src,[regex]::Escape($find))).Count -ne $count){throw "SVT source mismatch $path $find"}
    [IO.File]::WriteAllText($file,$src.Replace($find,$replacement))
}
if($FFmpeg){
    $f='libavcodec/libsvtav2.c'
    Update-Source $f 'typedef struct SvtContext {' "#include `"vkcf_hooks.h`"`ntypedef struct SvtContext {"
    Update-Source $f '// User options.' @'
int vkcf_mode;
    char *vkcf_report;
    void *vkcf_session;
    // User options.
'@
    Update-Source $f 'svt_ret = svt_av2_enc_set_parameter(' @'
svt_enc->vkcf_session = vkcf_me_open(svt_enc->vkcf_mode, svt_enc->vkcf_report);
    if (!svt_enc->vkcf_session)
        return AVERROR(ENOMEM);
    svt_enc->enc_params.vkcf_session = svt_enc->vkcf_session;
    svt_ret = svt_av2_enc_set_parameter(
'@
    Update-Source $f 'av_frame_free(&svt_enc->frame);' @'
if (vkcf_me_close(svt_enc->vkcf_session))
        av_log(avctx, AV_LOG_ERROR, "VKCF audit or report failed\n");
    svt_enc->vkcf_session = NULL;
    av_frame_free(&svt_enc->frame);
'@
    Update-Source $f 'static const AVOption options[] = {' @'
static const AVOption options[] = {
    { "vkcf_me", "0 SIMD, 1 auto, 2 Vulkan HME, 3 audit HME, 4 field, 5 audit field, 6 sprint, 7 tree, 8 fast tree, 9 GDF, 10 audit GDF, 11 fusion, 12 adaptive, 13 turbo, 14 temporal, 15 audit temporal, 16 macro, 17 macro inter, 18 vector, 19 vector fast, 20 audit open ME, 21 open ME, 22 macro ME, 23 unified, 24 unified fast, 25 guided, 26 guided fast, 27 audit guided, 28 flow, 29 flow fast, 30 audit flow, 31 pairs, 32 pairs fast, 33 audit pairs, 34 angles, 35 angles fast, 36 audit angles, 37 balanced tree, 38 fast balanced tree, 39 precision, 40 fast precision, 41 audit precision, 42 leaves, 43 fast leaves, 44 CDEF, 45 audit CDEF, 46 precision CDEF, 47 CDEF luma, 48 audit CDEF luma, 49 precision luma, 50 YUV CDEF, 51 audit YUV CDEF, 52 precision YUV, 53 flow YUV, 54 ranked, 55 ranked flow, 56 vector anchors, 57 flow with anchors, 58 reconstructed center, 59 audit center, 60 half-pel, 61 audit half-pel, 62 screen, 63 audit screen, 64 screen flow, 65 affine gate, 66 affine flow, 67 audit affine, 68 affine fast, 69 dual, 70 audit dual, 71 dual flow", OFFSET(vkcf_mode), AV_OPT_TYPE_INT, { .i64 = 0 }, 0, 71, VE },
    { "vkcf_report", "New JSON file for HME statistics", OFFSET(vkcf_report), AV_OPT_TYPE_STRING, { 0 }, 0, 0, VE },
'@
    & "$PSScriptRoot/color-patch.ps1"
    return
}
Copy-Item "$PSScriptRoot/hooks.h" "$AV2/Source/API/vkcf_hooks.h"
Update-Source "$AV2/Source/API/svt_av2_enc.h" '} SvtAv2EncConfiguration;' "    void *vkcf_session;`n} SvtAv2EncConfiguration;"
Update-Source "$AV2/Source/Lib/Globals/enc_settings.c" 'config_ptr->enc_mode                     = ENC_M5;' "config_ptr->vkcf_session = NULL;`n    config_ptr->enc_mode                     = ENC_M5;"
Update-Source "$AV2/Source/Lib/Globals/enc_handle.c" 'scs->static_config.enc_mode           = config_struct->enc_mode;' "scs->static_config.vkcf_session = config_struct->vkcf_session;`n    scs->static_config.enc_mode           = config_struct->enc_mode;"
$f="$AV2/Source/Lib/Codec"
& "$PSScriptRoot/field-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/precision-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/center-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/gdf-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/cdef-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/temporal-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/decision-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/screen-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/warp-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/warp-ref-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/filter-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/gdf-apply-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/joint-patch.ps1" -AV2 $AV2
Update-Source "$f/me_context.h" "typedef struct MeContext {`n    Dctor dctor;" "typedef struct MeContext {`n    Dctor dctor;`n    void *vkcf_session;"
$m="$f/motion_estimation.c"
Update-Source $m 'static void hme_level_0(' "#include `"vkcf_hooks.h`"`nstatic void hme_level_0("
Update-Source $m 'svt_sad_loop_kernel(' 'vkcf_me_search(me_ctx->vkcf_session,svt_sad_loop_kernel,' 4
Update-Source $m 'init_me_hme_data(me_ctx);' "init_me_hme_data(me_ctx);`n    me_ctx->vkcf_session = pcs->scs->static_config.vkcf_session;"
foreach($index in 0,1){
    $call=@('hme_b64(pcs, b64_origin_x, b64_origin_y, me_ctx, input_ptr);','integer_search_b64(pcs, me_ctx, b64_origin_x, b64_origin_y, input_ptr);')[$index]
    Update-Source $m $call "{ uint64_t tick = vkcf_me_clock(); $call vkcf_me_time(me_ctx->vkcf_session,$index,tick); }"
}

& "$PSScriptRoot/open-me-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/pair-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/direction-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/local-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/shortlist-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/budget-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/pipeline-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/tip-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/tip-rows-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/planes-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/dlf-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/lr-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/rd-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/tpl-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/pool-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/storage-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/gate-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/rank-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/tx-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/dip-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/blend-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/refinemv-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/tip8-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/contest-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/angle-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/key-angle-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/early-ref-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/stop-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/seed-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/direct-cdef-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/frame-storage-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/mi-layout-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/worker-storage-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/finish-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/branch-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/warp-profile-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/warp-reuse-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/intra-gate-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/fan-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/quota-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/pd1-phase-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/pd1-search-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/phase-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/margin-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/scout-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/origin-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/ray-patch.ps1" -AV2 $AV2
& "$PSScriptRoot/root-patch.ps1" -AV2 $AV2
