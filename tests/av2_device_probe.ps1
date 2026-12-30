#requires -Version 7.0
# Single diagnostic. Use an independently verified AV2 bitstream as oracle.
# Run in a new pwsh process. This is never a throughput sample.
param([Parameter(Mandatory)][string]$Source,
      [Parameter(Mandatory)][string]$Reference,
      [Parameter(Mandatory)][string]$OutputDir,
      [Parameter(Mandatory)][ValidateRange(0,3)][int]$Isolation,
      [ValidateRange(1,8)][int]$Batch=1,
      [ValidateSet(5,7,9)][int]$Policy=5,
      [ValidateRange(0,18)][int]$Rank=0,
      [ValidateRange(0,14)][int]$StopMode=0,
      [ValidateRange(0,6)][int]$Quota=0,
      [ValidateRange(0,8)][int]$Margin=0,
      [ValidateRange(0,6)][int]$Scout=0,
      [ValidateRange(0,2)][int]$Origin=0,
      [ValidateRange(0,6)][int]$Ray=0,
      [switch]$AuditTipPack,
      [ValidateRange(0,36)][int]$RootMode=0,
      [ValidateSet(1,8,9,14,23,25,27,29)][int]$BudgetMode=1,
      [ValidateRange(0,4)][int]$TfProfile=0,
      [ValidateSet(1,3)][int]$TipMode=3,
      [switch]$VerifyTemporal,
      [ValidateRange(0,8)][int]$Phase=0,
      [ValidateRange(0,6)][int]$Fan=0,
      [ValidateRange(0,6)][int]$IntraGate=0,
      [ValidateRange(0,2)][int]$GdfPlanes=0,
      [ValidateRange(-1,4)][int]$WarpCache=-1,
      [ValidateRange(0,8)][int]$FinalMode=0,
      [switch]$FrameStorage,
      [switch]$WorkerStorage,
      [ValidateRange(0,2)][int]$MiLayout=0,
      [switch]$Direct,
      [switch]$DlfPool,
      [ValidateRange(0,6)][int]$SeedMode=0,
      [ValidateRange(0,4)][int]$Early=0,
      [ValidateRange(0,4)][int]$KeyAngle=0,
      [ValidateRange(0,4)][int]$Angle=0,
      [ValidateRange(0,6)][int]$Lp=0,
      [switch]$FrameApi,
      [switch]$Compact,
      [switch]$Stage,
      [switch]$StreamBands,
      [string]$Encoder="$PSScriptRoot/../bin/vkcf.exe")
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-clock.ps1"
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
$transfer=if($StreamBands){2}else{[int][bool]$Stage}
$src=(Resolve-Path -LiteralPath $Source).Path
$exe=(Resolve-Path -LiteralPath $Encoder).Path
$hash=(Get-FileHash -LiteralPath $Reference).Hash
$dir=(New-Item -ItemType Directory -Path $OutputDir).FullName
$prefix="$dir/diagnostic"
$settings=@{
    VK_LOADER_LAYERS_DISABLE='~implicit~'
    VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
    VK_LAYER_VALIDATE_SYNC='1'
    VK_LAYER_SYNCVAL_FULL_VALIDATION='1'
    VK_LOADER_DEBUG='layer'
    VKCF_AV2_CDEF_ROWS='6'
    VKCF_AV2_CDEF_COMPACT=[int][bool]$Compact
    VKCF_AV2_CDEF_STAGE=$transfer
    VKCF_AV2_CDEF_FUSED="$Batch"
    VKCF_AV2_JOINT='1'
    VKCF_AV2_CDEF_ISOLATE="$Isolation"
    VKCF_AV2_DIAGNOSTIC='1'
    VKCF_AV2_ACTIVITY='1'
    VKCF_AV2_TIMELINE='1'
    VKCF_AV2_FINAL="$FinalMode"
    VKCF_AV2_WARP_CACHE=if($WarpCache -ge 0){"$WarpCache"}else{''}
    VKCF_AV2_STOP="$StopMode"
    VKCF_AV2_CDEF_DIRECT="$(if($DlfPool){2}else{[int][bool]$Direct})"
    VKCF_AV2_SEED="$SeedMode"
    VKCF_AV2_EARLY_REF="$Early"
    VKCF_AV2_KEY_ANGLE="$KeyAngle"
    VKCF_AV2_ANGLE="$Angle"
    VKCF_AV2_RANK="$Rank"
    VKCF_AV2_CONTEST="$Policy"
    VKCF_AV2_LOCAL='3'
    VKCF_AV2_TIP="$TipMode"
    VKCF_AV2_TF_PROFILE="$TfProfile"
    VKCF_AV2_TF_VERIFY=[int][bool]$VerifyTemporal
    VKCF_AV2_TIP_PACK=if($AuditTipPack){'2'}else{'1'}
    VKCF_AV2_RECON='1'
    VKCF_AV2_BUDGET="$BudgetMode"
    VKCF_AV2_ROWS='6'
    VKCF_AV2_LR='1'
    VKCF_AV2_MOMENTS='1'
    VKCF_AV2_FIT='3'
    VKCF_AV2_RD='1'
    VKCF_AV2_TPL='7'
    VKCF_AV2_FRAME_STORAGE=[int][bool]$FrameStorage
    VKCF_AV2_WORKER_STORAGE=[int][bool]$WorkerStorage
    VKCF_AV2_MI_LAYOUT=$MiLayout
    VKCF_AV2_MAPPED='1'
    VKCF_AV2_POOLS='2'
    VKCF_AV2_PLANES='1'
    VKCF_AV2_QUOTA=$Quota
    VKCF_AV2_MARGIN=$Margin
    VKCF_AV2_SCOUT=$Scout
    VKCF_AV2_ORIGIN=$Origin
    VKCF_AV2_RAY=$Ray
    VKCF_AV2_ROOT=$RootMode
    VKCF_AV2_PHASE=$Phase
    VKCF_AV2_FAN=$Fan
    VKCF_AV2_INTRA_GATE=$IntraGate
    VKCF_AV2_GDF_PLANES=$GdfPlanes
    VKCF_AV2_GDF_REUSE=if($GdfPlanes -eq 2){'2'}else{'1'}
}
$old=@{}
$since=Get-Date
Assert-Av2Driver ($since.AddMinutes(-10)) $dir 'preflight'
try{
    foreach($k in $settings.Keys){
        $old[$k]=[Environment]::GetEnvironmentVariable($k)
        [Environment]::SetEnvironmentVariable($k,$settings[$k])
    }
    $flags=@()
    if($FrameApi){$flags+='--av2-frames'}
    try{
        & $exe --codec av2 $src "$prefix.ivf" --segundos 0 --modo dual-flujo --lp $Lp --preset 5 --crf 132 --perfil @flags *> "$prefix.log"
        $rc=$LASTEXITCODE
    }finally{
        Start-Sleep -Seconds 2
        Assert-Av2Driver $since $dir "route$Isolation"
    }
    if($rc -or (Select-String -LiteralPath "$prefix.log" -Pattern 'VUID|SYNC-HAZARD|Validation Error|ErrorDeviceLost|VKCF device lost') -or
       !(Select-String -LiteralPath "$prefix.log" -Pattern 'Inserted device layer "VK_LAYER_KHRONOS_validation"') -or
       (Select-String -LiteralPath "$prefix.log" -Pattern 'Insert(ed)? (device|instance) layer "(?!VK_LAYER_KHRONOS_validation)')){
        Get-Content -LiteralPath "$prefix.log" -Tail 7
        throw "Invalid Vulkan diagnostic or layer configuration ($rc)"
    }
    $p=Get-Content -LiteralPath "$prefix.json" -Raw|ConvertFrom-Json
    $trace=$p.device_trace
    if($p.gpu -notmatch 'NVIDIA' -or $p.failures -or $p.mismatches -or $p.open_me.pending -or
       !$p.open_me.frames -or !$trace.batch -or $trace.batch -ne $trace.completed -or
       $trace.submitted -ne $trace.batch -or $trace.device_lost -or $trace.host -ne 'idle' -or
       [bool]$p.host_timing.frame_api -ne [bool]$FrameApi){throw 'Incomplete NVIDIA trace'}
    Assert-Av2History $p
    Assert-Av2LayerBudget $p $BudgetMode
    Assert-Av2TemporalProfile $p $TfProfile -Live:$VerifyTemporal
    $header=Get-Content "$prefix.ivf" -AsByteStream -TotalCount 32
    Assert-Av2GdfPlanes $p $GdfPlanes ([BitConverter]::ToUInt16($header,12)) ([BitConverter]::ToUInt16($header,14))
    if($GdfPlanes -and ($p.gdf_reuse.differences -or !$p.gdf_reuse.pixels -or
        $p.gdf_reuse.mode -ne $GdfPlanes -or $p.gdf_reuse.checked -ne [int]($GdfPlanes -eq 2)*$p.gdf_reuse.pixels)){
        throw 'GDF reconstruction coverage mismatch'
    }
    Assert-Av2Gap $p
    Assert-Av2Storage $p 1
    Assert-Av2FrameStorage $p ([int][bool]$FrameStorage)
    Assert-Av2MiLayout $p $MiLayout
    Assert-Av2WorkerStorage $p ([int][bool]$WorkerStorage)
    Assert-Av2Contest $p $Policy
    Assert-Av2Rank $p $Rank
    Assert-Av2Angle $p $Angle
    Assert-Av2Final $p $FinalMode
    Assert-Av2Stop $p $StopMode $WarpCache
    Assert-Av2Quota $p $Quota
    Assert-Av2Margin $p $Margin
    Assert-Av2Scout $p $Scout
    Assert-Av2Origin $p $Origin
    Assert-Av2Ray $p $Ray
    Assert-Av2Seed $p $RootMode -Spatial
    Assert-Av2TipPack $p -Audit:$AuditTipPack
    Assert-Av2Phase $p $Phase
    Assert-Av2Fan $p $Fan
    Assert-Av2IntraGate $p $IntraGate
    Assert-Av2Direct $p $(if($DlfPool){2}else{[int][bool]$Direct})
    Assert-Av2Seed $p $SeedMode
    Assert-Av2Early $p $Early
    Assert-Av2KeyAngle $p $KeyAngle
    if($KeyAngle -and ($p.open_me.pipeline_builds -ne 1 -or $p.open_me.pipeline_setup_ms -le 0 -or
       ![double]::IsFinite($p.open_me.pipeline_setup_ms) -or $p.open_me.pipeline_setup_ms -gt $p.setup_ms)){
        throw 'Incorrect shared motion pipeline initialization'
    }
    Assert-Av2CdefBatch $p $Batch $transfer ([int][bool]$Compact)
    $map=[int]$p.cdef_gpu.submits
    $joint=[int]$p.joint_gpu.compute.calls
    if([int]$p.cdef_isolation.mode -ne $Isolation -or [bool]$map -eq [bool]($Isolation -band 1) -or
       [bool]$joint -eq [bool]($Isolation -band 2) -or $p.cdef_gpu.incomplete_rows -or
       $p.queue_timing.cdef.samples -ne $map+$joint -or !$p.stages.cdef.calls){throw 'Incorrect CDEF routing'}
    if((Get-FileHash -LiteralPath "$prefix.ivf").Hash -ne $hash){throw 'Bitstream changed'}
    $result=[pscustomobject]@{
        phase=$Phase;margin=$Margin;scout=$Scout;origin=$Origin;ray=$Ray;rootMode=$RootMode;quota=$Quota;fan=$Fan;intraGate=$IntraGate;gdfPlanes=$GdfPlanes;since=$since;device=$p.gpu;trace=$trace;route=$Isolation;staged=[bool]$transfer;streamed=[bool]$StreamBands;batch=$Batch;policy=$Policy
        compact=[bool]$Compact;rank=$Rank;angle=$Angle;keyAngle=$KeyAngle;early=$Early;direct=($Direct -or $DlfPool);dlfPool=[bool]$DlfPool;seedMode=$SeedMode;stopMode=$StopMode;warpCache=$WarpCache;rounds=$p.joint_gpu.rounds;pairEvaluations=$p.joint_gpu.pair_evaluations
        denseBytes=$p.cdef_gpu.dense_bytes;copiedBytes=$p.cdef_gpu.copied_bytes
        map=$map;joint=$joint;maxCdefMs=$p.queue_timing.cdef.peak_ms
        peakMs=($p.queue_timing.psobject.Properties.Value.peak_ms|Measure-Object -Maximum).Maximum
        source=(Get-FileHash -LiteralPath $src).Hash;sha256=$hash
    }
    $result|ConvertTo-Json -Depth 4|Set-Content -LiteralPath "$dir/verified.json"
    $result
}finally{
    foreach($k in $old.Keys){[Environment]::SetEnvironmentVariable($k,$old[$k])}
}
