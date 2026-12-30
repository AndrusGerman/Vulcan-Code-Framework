#requires -Version 7.0
# Single-pass rate calibration only. A result does not count as a speed test.
param(
    [Parameter(Mandatory)][string]$ControlDir,
    [Parameter(Mandatory)][string]$OutputDir,
    [Parameter(Mandatory)][string]$Decoder,
    [Parameter(Mandatory)][ValidatePattern('^[a-z0-9-]+$')][string]$Mode,
    [Parameter(Mandatory)][ValidateRange(0,255)][int[]]$Crfs,
    [string]$FFmpeg="$PSScriptRoot/../ffmpeg/bin/ffmpeg.exe",
    [string]$Encoder="$PSScriptRoot/../bin/vkcf.exe"
)
$ErrorActionPreference='Stop'
$control=(Resolve-Path -LiteralPath $ControlDir).Path
$files=@(Get-Content "$control/inputs.json" -Raw|ConvertFrom-Json)
$exe=(Resolve-Path -LiteralPath $Encoder).Path
$folder=Split-Path $exe
if($files.Count -ne 4 -or $Mode -eq 'cpu'){throw 'Specify a completed control loop and a GPU mode'}
$source=$files[3].Path
$transport=Split-Path -Leaf $files[2].Path
if($transport -notin 'vkcf-av2-frames.dll','vkcf-ffmpeg.exe'){throw 'Unknown AV2 transport'}
$frameApi=$transport -eq 'vkcf-av2-frames.dll'
$frameArgs=@(if($frameApi){'--av2-frames'})
$hashes=Get-FileHash -LiteralPath $exe,"$folder/vkcf.dll","$folder/$transport",$source
if(($hashes.Hash -join '/') -ne ($files.Hash -join '/')){throw 'Encoder or source changed since control loop'}
$inputs=Import-Csv "$control/times.csv"
$base=@($inputs|Where-Object mode -eq 'cpu')
$prior=@($inputs|Where-Object mode -eq $Mode)
if($base.Count -lt 2 -or $prior.Count -ne $base.Count){throw 'Need at least two paired rounds of the selected mode'}
foreach($cases in @($base,$prior)){
    if(@($cases.sha256|Sort-Object -Unique).Count -ne 1){throw 'Unstable control'}
    foreach($case in $cases){
        $video="$control/$($case.round)-$($case.mode).ivf"
        if((Get-FileHash -LiteralPath $video).Hash -ne $case.sha256){throw "Changed control output $video"}
    }
}
$cpu=Get-Content "$control/0-cpu.quality.json" -Raw|ConvertFrom-Json
$gpu=Get-Content "$control/0-$Mode.json" -Raw|ConvertFrom-Json
if($gpu.cdef_isolation -or $gpu.device_trace -or !$gpu.gpu -or $gpu.failures -or $gpu.mismatches -or $cpu.frames -ne [int]$base[0].frames -or
    $cpu.bytes -ne [long]$base[0].bytes -or $null -eq $cpu.vmaf -or ![double]::IsFinite($cpu.vmaf)){
    throw 'Control profile or quality is invalid'
}
# Recreate the profiled path even in a fresh PowerShell session. A
# calibration must not silently test another encoder configuration.
$gop=[int]$gpu.host_timing.requested_mini_gop
if($gop -notin 0,16){throw 'Unsupported mini-GOP'}
foreach($row in @($base)+@($prior)){
    if([int]$row.miniGop -ne $gop -or $row.lp -ne $base[0].lp){throw 'Different GOP or LP in paired controls'}
}
$gopArgs=if($gop){@('--mini-gop','16')}else{@()}
if($gpu.review.mode -or $Mode -match '-review'){throw 'Search controls are diagnostic only'}
$runMode=$Mode
. "$PSScriptRoot/av2-review.ps1"
$direct=0
if($runMode -match '^(.+(?:-rank17-contest5-angle1-key[13](?:-stop(?:[57]|9-final[1357]|(?:9|1[13])(?:-warp[013])?))?|-rank17-contest5-angle1-key3-stop13-warp0-(?:margin[1357]|fan[135])))-direct([12])$'){
    $runMode=$Matches[1]
    $direct=[int]$Matches[2]
}
Assert-Av2Direct $gpu $direct
$branch=Get-Av2BranchMode $runMode
$runMode=$branch.base
$intraGate=$branch.intra
$fan=$branch.fan
$quota=$branch.quota
$margin=$branch.margin
$scout=$branch.scout
$rootMode=$branch.root
Assert-Av2TemporalProfile $gpu $branch.filter
Assert-Av2TipPack $gpu
if($rootMode -in 2,4,6,8,10,12,14,16,18,20,22,24,26,28,30,32,34,36){throw 'Root audit is diagnostic only'}
$ray=$branch.ray
if($ray -in 2,4,6){throw 'Ray audit is diagnostic only'}
$origin=$branch.origin
if($origin -eq 2){throw 'Origin audit is diagnostic only'}
if($scout -in 2,4,6){throw 'Scout audit is diagnostic only'}
Assert-Av2Scout $gpu $scout
Assert-Av2Origin $gpu $origin
Assert-Av2Ray $gpu $ray
Assert-Av2Seed $gpu $rootMode -Spatial
if($margin -in 2,4,6,8){throw 'Margin audit is diagnostic only'}
Assert-Av2Margin $gpu $margin
$phase=$branch.phase
if($phase -in 2,4,6,8){throw 'Phase audit is diagnostic only'}
Assert-Av2Phase $gpu $phase
if($intraGate -in 2,4,6){throw 'Intra audit is diagnostic only'}
Assert-Av2IntraGate $gpu $intraGate
if($quota -in 2,4,6){throw 'Split quota audit is diagnostic only'}
Assert-Av2Quota $gpu $quota
if($fan -in 2,4,6){throw 'Base angular audit is diagnostic only'}
Assert-Av2Fan $gpu $fan
$warpCache=-1
if($runMode -match '^(.+-rank17-contest5-angle1-key[13]-stop(?:9|1[13]))-warp([013])$'){
    $runMode=$Matches[1]
    $warpCache=[int]$Matches[2]
}
$finalMode=0
if($runMode -match '^(.+-rank17-contest5-angle1-key3-stop9)-final([1357])$'){
    $runMode=$Matches[1]
    $finalMode=[int]$Matches[2]
}
Assert-Av2Final $gpu $finalMode
$stopMode=0
if($runMode -match '^(.+-rank17-contest5-angle1-key[13])-stop([13579]|1[13])$'){
    $runMode=$Matches[1]
    $stopMode=[int]$Matches[2]
}
Assert-Av2GdfPlanes $gpu ([int]$gpu.gdf_planes.mode)
Assert-Av2Stop $gpu $stopMode $warpCache
$seedMode=0
if($runMode -match '^(.+-rank17-contest5-angle1-key[13])-seed([135])$'){
    $runMode=$Matches[1]
    $seedMode=[int]$Matches[2]
}
Assert-Av2Seed $gpu $seedMode
$earlyMode=0
if($runMode -match '^(.+-rank17-contest[13579]-angle1-key[13])-early([13])$'){
    $runMode=$Matches[1]
    $earlyMode=[int]$Matches[2]
}
Assert-Av2Early $gpu $earlyMode
$keyAngleMode=0
if($runMode -match '^(.+-contest[13579]-angle1)-key([13])$'){
    $runMode=$Matches[1]
    $keyAngleMode=[int]$Matches[2]
}
Assert-Av2KeyAngle $gpu $keyAngleMode
$angleMode=0
if($runMode -match '^(.+-contest[13579])-angle([13])$'){
    $runMode=$Matches[1]
    $angleMode=[int]$Matches[2]
}
Assert-Av2Angle $gpu $angleMode
$contestMode=0
if($runMode -match '^(.+)-contest([13579])$'){
    $runMode=$Matches[1]
    $contestMode=[int]$Matches[2]
}
Assert-Av2Contest $gpu $contestMode
Assert-Av2CdefBatch $gpu ([int]$gpu.cdef_gpu.fused_batch) (([int]$gpu.cdef_gpu.staged+[int]$gpu.cdef_gpu.streamed)) ([int]$gpu.cdef_gpu.compact)
$tip8Mode=0
if($runMode -match '^(.+)-tip8x1$'){
    $runMode=$Matches[1]
    $tip8Mode=1
}
Assert-Av2Tip8 $gpu $tip8Mode
if($runMode -match '^(.+)-rmv([13])$'){
    $runMode=$Matches[1]
    if([int]$gpu.refinemv_gpu.mode -ne [int]$Matches[2]){throw 'Mismatched refinement policy'}
}elseif($gpu.refinemv_gpu.mode){throw 'Missing or diagnostic refinement policy'}
if($runMode -match '^(.+)-rank([13579]|1[1357])$'){
    $runMode=$Matches[1]
    if([int]$gpu.rank_gpu.mode -ne [int]$Matches[2]){throw 'Mismatched rank policy'}
}elseif($gpu.rank_gpu.mode){throw 'Missing or diagnostic rank policy'}
if($runMode -match '^(.+)-cohere([1-3])$'){
    $runMode=$Matches[1]
    if([int]$gpu.coherence.mode -ne [int]$Matches[2]){throw 'Mismatched coherence policy'}
}elseif($gpu.coherence.mode){throw 'Missing coherence policy'}
if($runMode -match '^(.+)-restore([1-4])$'){
    $runMode=$Matches[1]
    if([int]$gpu.restore_filters.mode -ne [int]$Matches[2]){throw 'Mismatched filter policy'}
}elseif($gpu.restore_filters.mode){throw 'Missing filter policy'}
if($runMode -match '^(.+)-gate([13])$'){
    $runMode=$Matches[1]
    if([int]$gpu.gate_gpu.mode -ne [int]$Matches[2]){throw 'Mismatched candidate gate'}
}elseif($gpu.gate_gpu.mode){throw 'Missing candidate gate'}
if($runMode -match '^(.+)-tpl([1357])$'){
    $runMode=$Matches[1]
    if([int]$gpu.tpl_gpu.mode -ne [int]$Matches[2]){throw 'Mismatched Vulkan TPL search'}
}elseif($gpu.tpl_gpu.mode){throw 'Missing Vulkan TPL search'}
if($runMode -match '^(.+)-split([13])$'){
    $runMode=$Matches[1]
    if([int]$gpu.split_gpu.mode -ne [int]$Matches[2]){throw 'Mismatched Vulkan partition map'}
}elseif($gpu.split_gpu.mode){throw 'Missing Vulkan partition map'}
if($runMode -match '^(.+)-plan([13])$'){
    $runMode=$Matches[1]
    if([int]$gpu.plan_gpu.mode -ne [int]$Matches[2]){throw 'Mismatched Vulkan effort plan'}
}elseif($gpu.plan_gpu.mode){throw 'Missing Vulkan effort plan'}
if($runMode -match '^(.+)-rd1$'){
    $runMode=$Matches[1]
    if([int]$gpu.rd_distortion.mode -ne 1){throw 'Mismatched RD reuse'}
}elseif($gpu.rd_distortion.mode){throw 'Missing RD reuse policy'}
if($runMode -match '^(.+)-fit([13])$'){
    $runMode=$Matches[1]
    if([int]$gpu.fit_gpu.mode -ne [int]$Matches[2]){throw 'Mismatched affine fit'}
}elseif($gpu.fit_gpu.mode){throw 'Missing affine fit mode'}
if($runMode -match '^(.+)-moments1$'){
    $runMode=$Matches[1]
    if($gpu.tip_moments.mode -ne 1){throw 'Mismatched temporal variance policy'}
}elseif($gpu.tip_moments.mode){throw 'Missing temporal variance mode'}
if($runMode -match '^(.+)-mosaic([13])$'){
    $runMode=$Matches[1]
    if([int]$gpu.mosaic_gpu.mode -ne [int]$Matches[2]){throw 'Mismatched partition map'}
}elseif($gpu.mosaic_gpu.mode){throw 'Missing partition map mode'}
if($runMode -match '^(.+)-lr([13])$'){
    $runMode=$Matches[1]
    if([int]$gpu.lr_gpu.mode -ne [int]$Matches[2]){throw 'Mismatched restoration policy'}
}
if($runMode -match '^(.+)-rows([2-8])$'){
    $runMode=$Matches[1]
    if([int]$gpu.tip_rows.workers -ne [int]$Matches[2] -or $gpu.tip_rows.audit){throw 'Mismatched TIP workers'}
}
if($runMode -match '^(.+)-budget([13579]|1[13579]|2[13579])$'){
    $runMode=$Matches[1]
    if([int]$gpu.budget_gpu.mode -ne [int]$Matches[2]){throw 'Mismatched rate budget'}
}
if($runMode -match '^(.+)-recon([1357])$'){
    $runMode=$Matches[1]
    if([int]$gpu.recon_gpu.mode -ne [int]$Matches[2]){throw 'Mismatched reconstruction mode'}
}
if($runMode -match '^(dual(?:-flujo)?(?:-local[1-4])?)-tip([13])$'){
    $runMode=$Matches[1]
    if([int]$gpu.tip_gpu.mode -ne [int]$Matches[2]){throw 'Mismatched TIP mode'}
}
if($runMode -match '^(dual(?:-flujo)?)-local([1-4])$'){
    $runMode=$Matches[1]
    if([int]$gpu.local_gpu.mode -ne [int]$Matches[2]){throw 'Mismatched local mode'}
}
$settings=[ordered]@{
    VKCF_AV2_PLANES=[int][bool]$gpu.planes_saved
    VKCF_AV2_DIAGNOSTIC=0
    VKCF_AV2_CDEF_ISOLATE=0
    VKCF_AV2_CDEF_ROWS=[int]($gpu.cdef_gpu.requested_rows ?? $gpu.cdef_gpu.band_rows)
    VKCF_AV2_CDEF_COMPACT=[int]$gpu.cdef_gpu.compact
    VKCF_AV2_CDEF_STAGE=([int]$gpu.cdef_gpu.staged+[int]$gpu.cdef_gpu.streamed)
    VKCF_AV2_CDEF_FUSED=[int]$gpu.cdef_gpu.fused_batch
    VKCF_AV2_CDEF_DIRECT=$direct
    VKCF_AV2_FINAL=$finalMode
    VKCF_AV2_QUOTA=$quota
    VKCF_AV2_MARGIN=$margin
    VKCF_AV2_SCOUT=$scout
    VKCF_AV2_ORIGIN=$origin
    VKCF_AV2_RAY=$ray
    VKCF_AV2_ROOT=$rootMode
    VKCF_AV2_TF_PROFILE=$branch.filter
    VKCF_AV2_TF_VERIFY=0
    VKCF_AV2_TIP_PACK=[int]$gpu.tip_pack.mode
    VKCF_AV2_PHASE=$phase
    VKCF_AV2_FAN=$fan
    VKCF_AV2_INTRA_GATE=$intraGate
    VKCF_AV2_WARP_CACHE=if($warpCache -ge 0){"$warpCache"}else{''}
    VKCF_AV2_STOP=$stopMode
    VKCF_AV2_SEED=$seedMode
    VKCF_AV2_EARLY_REF=$earlyMode
    VKCF_AV2_KEY_ANGLE=$keyAngleMode
    VKCF_AV2_ANGLE=$angleMode
    VKCF_AV2_CONTEST=$contestMode
    VKCF_AV2_TIP8=$tip8Mode
    VKCF_AV2_RMV=[int]$gpu.refinemv_gpu.mode
    VKCF_AV2_RANK=[int]$gpu.rank_gpu.mode
    VKCF_AV2_COHERENCE=[int]$gpu.coherence.mode
    VKCF_AV2_REVIEW=0
    VKCF_AV2_RESTORE=[int]$gpu.restore_filters.mode
    VKCF_AV2_GATE=[int]$gpu.gate_gpu.mode
    VKCF_AV2_FRAME_STORAGE=[int][bool]$gpu.frame_storage
    VKCF_AV2_WORKER_STORAGE=[int][bool]$gpu.worker_storage
    VKCF_AV2_MI_LAYOUT=[int]$gpu.mi_layout.mode
    VKCF_AV2_MAPPED=[int][bool]$gpu.storage.mapped
    VKCF_AV2_POOLS=[int]$gpu.pools.policy
    VKCF_AV2_TPL=[int]$gpu.tpl_gpu.mode
    VKCF_AV2_SPLIT=[int]$gpu.split_gpu.mode
    VKCF_AV2_PLAN=[int]$gpu.plan_gpu.mode
    VKCF_AV2_RD=[int]$gpu.rd_distortion.mode
    VKCF_AV2_FIT=[int]$gpu.fit_gpu.mode
    VKCF_AV2_MOMENTS=[int]$gpu.tip_moments.mode
    VKCF_AV2_MOSAIC=[int]$gpu.mosaic_gpu.mode
    VKCF_AV2_LR=[int]$gpu.lr_gpu.mode
    VKCF_AV2_ROWS=[int]$gpu.tip_rows.workers
    VKCF_AV2_ROWS_AUDIT=0
    VKCF_AV2_ACTIVITY='1'
    VKCF_AV2_BUDGET=[int]$gpu.budget_gpu.mode
    VKCF_AV2_RECON=[int]$gpu.recon_gpu.mode
    VKCF_AV2_TIP=[int]$gpu.tip_gpu.mode
    VKCF_AV2_JOINT=[int]$gpu.joint_gpu.mode
    VKCF_AV2_LOCAL=[int]$gpu.local_gpu.mode
    VKCF_AV2_GDF_PLANES=[int]$gpu.gdf_planes.mode
    VKCF_AV2_GDF_REUSE=[int]$gpu.gdf_reuse.mode
}
if($settings.VKCF_AV2_MOSAIC -in 2,4 -or $settings.VKCF_AV2_LR -in 2,4 -or $settings.VKCF_AV2_BUDGET -in 2,4,6,8,14 -or $settings.VKCF_AV2_RECON -in 2,4,6,8 -or $settings.VKCF_AV2_TIP -in 2,4 -or $settings.VKCF_AV2_JOINT -eq 2 -or $settings.VKCF_AV2_GDF_PLANES -eq 2 -or $settings.VKCF_AV2_GDF_REUSE -eq 2 -or $settings.VKCF_AV2_LOCAL -in 2,4){
    throw 'Select a direct GPU mode for calibration'
}
$out=(New-Item -ItemType Directory -Path $OutputDir).FullName
$settings|ConvertTo-Json|Set-Content "$out/settings.json"
$hashes|Select-Object Path,Hash|ConvertTo-Json|Set-Content "$out/inputs.json"
$rows=@()
foreach($crf in ($Crfs|Sort-Object -Unique)){
    $prefix=Join-Path $out "$Mode-$crf"
    $previous=@{}
    try{
        foreach($key in $settings.Keys){
            $previous[$key]=[Environment]::GetEnvironmentVariable($key)
            [Environment]::SetEnvironmentVariable($key,[string]$settings[$key])
        }
        & $exe --codec av2 $source "$prefix.ivf" --modo $runMode --preset 5 --segundos 0 --lp $base[0].lp --crf $crf --perfil @gopArgs @frameArgs *> "$prefix.log"
        if($LASTEXITCODE){throw "Encoder failed at CRF $crf"}
    }finally{
        foreach($key in $previous.Keys){[Environment]::SetEnvironmentVariable($key,$previous[$key])}
    }
    $p=Get-Content "$prefix.json" -Raw|ConvertFrom-Json
    Assert-Av2Frames $p $frameApi $cpu.frames
    Assert-Av2FrameStorage $p $settings.VKCF_AV2_FRAME_STORAGE
    Assert-Av2WorkerStorage $p $settings.VKCF_AV2_WORKER_STORAGE
    Assert-Av2MiLayout $p $settings.VKCF_AV2_MI_LAYOUT
    Assert-Av2Direct $p $direct
    Assert-Av2Final $p $finalMode
    Assert-Av2GdfPlanes $p $settings.VKCF_AV2_GDF_PLANES
    Assert-Av2Stop $p $stopMode $warpCache
    Assert-Av2LayerBudget $p $settings.VKCF_AV2_BUDGET
    Assert-Av2Quota $p $quota
    Assert-Av2Margin $p $margin
    Assert-Av2Scout $p $scout
    Assert-Av2Origin $p $origin
    Assert-Av2Ray $p $ray
    Assert-Av2Seed $p $rootMode -Spatial
    Assert-Av2TemporalProfile $p $branch.filter
    Assert-Av2TipPack $p
    if([int]$p.tip_pack.mode -ne [int]$gpu.tip_pack.mode){throw 'Different TIP packing policy'}
    Assert-Av2Phase $p $phase
    Assert-Av2Fan $p $fan
    Assert-Av2IntraGate $p $intraGate
    Assert-Av2Seed $p $seedMode
    Assert-Av2Early $p $earlyMode
    Assert-Av2KeyAngle $p $keyAngleMode
    Assert-Av2Angle $p $angleMode
    Assert-Av2Contest $p $contestMode
    Assert-Av2CdefBatch $p $settings.VKCF_AV2_CDEF_FUSED $settings.VKCF_AV2_CDEF_STAGE $settings.VKCF_AV2_CDEF_COMPACT
    if([bool]$gpu.cdef_gpu -ne [bool]$p.cdef_gpu -or $p.cdef_gpu.band_rows -ne $gpu.cdef_gpu.band_rows -or
       [int]($p.cdef_gpu.requested_rows ?? $p.cdef_gpu.band_rows) -ne $settings.VKCF_AV2_CDEF_ROWS){
        throw 'CDEF calibration profile mismatch'
    }
    Assert-Av2Tip8 $p $tip8Mode
    if($p.mode -ne $gpu.mode -or !$p.gpu -or $p.failures -or $p.mismatches -or $p.open_me.pending -or
       [int][bool]$p.planes_saved -ne $settings.VKCF_AV2_PLANES -or
       [int]$p.host_timing.requested_mini_gop -ne $gop -or
       [int]$p.refinemv_gpu.mode -ne $settings.VKCF_AV2_RMV -or $p.refinemv_gpu.errors -or
       [int]$p.rank_gpu.mode -ne $settings.VKCF_AV2_RANK -or
       [int]$p.coherence.mode -ne $settings.VKCF_AV2_COHERENCE -or
       [int]$p.restore_filters.mode -ne $settings.VKCF_AV2_RESTORE -or
       ($settings.VKCF_AV2_RESTORE -and !$p.restore_filters.highest) -or
       [int][bool]$p.storage.mapped -ne $settings.VKCF_AV2_MAPPED -or
       [int]$p.gate_gpu.mode -ne $settings.VKCF_AV2_GATE -or [int]$p.pools.policy -ne $settings.VKCF_AV2_POOLS -or
       [int]$p.tpl_gpu.mode -ne $settings.VKCF_AV2_TPL -or $p.tpl_gpu.differences -or $p.tpl_gpu.sad_errors -or
       [int]$p.split_gpu.mode -ne $settings.VKCF_AV2_SPLIT -or $p.split_gpu.differences -or
       [int]$p.plan_gpu.mode -ne $settings.VKCF_AV2_PLAN -or $p.plan_gpu.differences -or
       [int]$p.rd_distortion.mode -ne $settings.VKCF_AV2_RD -or $p.rd_distortion.differences -or
       [int]$p.fit_gpu.mode -ne $settings.VKCF_AV2_FIT -or $p.fit_gpu.differences -or
       [int]$p.tip_moments.mode -ne $settings.VKCF_AV2_MOMENTS -or
       ($settings.VKCF_AV2_MOMENTS -and (!$p.screen.queries -or $p.screen.errors)) -or
       [int]$p.mosaic_gpu.mode -ne $settings.VKCF_AV2_MOSAIC -or $p.mosaic_gpu.differences -or
       ($settings.VKCF_AV2_MOSAIC -and !$p.mosaic_gpu.used) -or
       [int]$p.lr_gpu.mode -ne $settings.VKCF_AV2_LR -or $p.lr_gpu.differences -or
       [int]$p.tip_rows.workers -ne $settings.VKCF_AV2_ROWS -or $p.tip_rows.audit -or $p.tip_rows.differences -or
       [int]$p.budget_gpu.mode -ne $settings.VKCF_AV2_BUDGET -or $p.budget_gpu.differences -or
       ($settings.VKCF_AV2_BUDGET -and !$p.budget_gpu.changed) -or
       [int]$p.recon_gpu.mode -ne $settings.VKCF_AV2_RECON -or ($settings.VKCF_AV2_RECON -and !$p.recon_gpu.blocks) -or
       [int]$p.tip_gpu.mode -ne $settings.VKCF_AV2_TIP -or $p.tip_gpu.differences -or
       ($gpu.tip_gpu.compute.calls -and !$p.tip_gpu.compute.calls) -or
       [int]$p.joint_gpu.mode -ne $settings.VKCF_AV2_JOINT -or [int]$p.local_gpu.mode -ne $settings.VKCF_AV2_LOCAL -or
       [int]$p.gdf_reuse.mode -ne $settings.VKCF_AV2_GDF_REUSE -or
       ($gpu.open_me.accepted -and !$p.open_me.accepted) -or ($gpu.tf_gpu.calls -and !$p.tf_gpu.calls)){
        throw "GPU pipeline failure at CRF $crf"
    }
    & "$PSScriptRoot/av2-quality.ps1" -Decoder $Decoder -FFmpeg $FFmpeg -Source $source -Video "$prefix.ivf" -Frames $cpu.frames -PQ:([bool]$cpu.tonemapped1080p)|Out-Null
    $metric=Get-Content "$prefix.quality.json" -Raw|ConvertFrom-Json
    if($metric.frames -ne $cpu.frames -or $null -eq $metric.vmaf -or ![double]::IsFinite($metric.vmaf)){throw 'Incomplete quality check'}
    $ratio=$metric.bytes/$cpu.bytes
    $loss=$cpu.vmaf-$metric.vmaf
    $rows+=[pscustomobject]@{control=$control;cpuCrf=$base[0].crf;mode=$Mode;crf=$crf;frames=$metric.frames;
        bytes=$metric.bytes;ratio=$ratio;vmaf=$metric.vmaf;loss=$loss;psnr=$metric.psnr;
        withinSizeQuality=($loss -lt 1 -and $ratio -le 1.05);sha256=(Get-FileHash "$prefix.ivf").Hash}
    $rows|Export-Csv "$out/calibration.csv"
    $rows[-1]
}
