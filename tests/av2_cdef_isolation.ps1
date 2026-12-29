#requires -Version 7.0
# Verify four ways of routing CDEF without changing the other Vulkan work.
# Run in a fresh pwsh process with the separately built CPU-only Search.
param([Parameter(Mandatory)][string]$Driver,
      [Parameter(Mandatory)][string]$Source,
      [Parameter(Mandatory)][string]$OutputDir,
      [ValidateRange(0,8)][int]$FusedBatch=0,
      [switch]$Compact,
      [switch]$Stage,
      [switch]$StreamBands,
      [string]$Build="$PSScriptRoot/../build",
      [ValidateRange(0,60)][int]$Seconds=0,
      [switch]$MotionAudit,
      [switch]$KeyAudit,
      [switch]$EarlyAudit,
      [switch]$FrameStorage,
      [switch]$WorkerStorage,
      [ValidateRange(0,2)][int]$MiLayout=0,
      [switch]$DirectAudit,
      [switch]$ExpectFallback,
      [switch]$SeedAudit,
      [switch]$StopAudit,
      [switch]$AffineAudit,
      [switch]$AngleAudit,
      [switch]$WarpAudit)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
$transfer=if($StreamBands){2}else{[int][bool]$Stage}
if($StreamBands -and !$FusedBatch){throw 'Streamed CDEF requires a fused batch'}
if($Compact -and !$FusedBatch){throw 'Compact CDEF requires a fused batch'}
if(([int][bool]$MotionAudit+[int][bool]$WarpAudit+[int][bool]$AngleAudit+[int][bool]$KeyAudit+[int][bool]$EarlyAudit+[int][bool]$StopAudit+[int][bool]$SeedAudit+[int][bool]$DirectAudit) -gt 1){throw 'Select one motion audit at a time'}
if($AffineAudit){$StopAudit=$true}
if($ExpectFallback -and !$DirectAudit){throw 'Fallback check needs direct audit'}
if($DirectAudit -and !$StreamBands){throw 'Direct audit needs streamed CDEF'}
$icd=(Resolve-Path -LiteralPath $Driver).Path
$src=(Resolve-Path -LiteralPath $Source).Path
$dir=(New-Item -ItemType Directory -Path $OutputDir).FullName
$bin=(Resolve-Path -LiteralPath "$Build/sw-av2").Path
if(!(Test-Path -LiteralPath "$bin/vkcf.dll")){throw 'Build av2_sw_runtime first'}
foreach($name in 'vkcf.exe','vkcf-ffmpeg.exe','vkcf-av2-frames.dll'){
    Copy-Item -LiteralPath "$PSScriptRoot/../bin/$name" -Destination $bin -Force
}
$settings=@{
    VK_DRIVER_FILES=$icd
    VK_ICD_FILENAMES=$icd
    VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
    VK_LAYER_VALIDATE_SYNC='1'
    VK_LAYER_SYNCVAL_FULL_VALIDATION='1'
    VK_LOADER_DEBUG='layer'
    VK_LAYER_ENABLES=$null
    VKCF_AV2_CDEF_ROWS='6'
    VKCF_AV2_CDEF_COMPACT=[int][bool]$Compact
    VKCF_AV2_CDEF_STAGE=$transfer
    VKCF_AV2_CDEF_FUSED="$FusedBatch"
    VKCF_AV2_JOINT='1'
    VKCF_AV2_CDEF_ISOLATE='0'
    VKCF_AV2_DIAGNOSTIC='1'
    VKCF_AV2_TIMELINE='1'
    VKCF_AV2_CONTEST='7'
    VKCF_AV2_STOP='0'
    VKCF_AV2_CDEF_DIRECT='0'
    VKCF_AV2_SEED='0'
    VKCF_AV2_EARLY_REF='0'
    VKCF_AV2_KEY_ANGLE=if($EarlyAudit -or $StopAudit -or $SeedAudit){'3'}else{'0'}
    VKCF_AV2_ANGLE=if($KeyAudit -or $EarlyAudit -or $StopAudit -or $SeedAudit){'1'}else{'0'}
    VKCF_AV2_RANK=if($AngleAudit -or $KeyAudit -or $EarlyAudit -or $StopAudit -or $SeedAudit){'17'}else{'0'}
    VKCF_AV2_LOCAL='3'
    VKCF_AV2_TIP='3'
    VKCF_AV2_RECON='1'
    VKCF_AV2_BUDGET='1'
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
    VKCF_AV2_GDF_REUSE='1'
}
$old=@{}
$reference=$null
try{
    foreach($k in $settings.Keys){
        $old[$k]=[Environment]::GetEnvironmentVariable($k)
        [Environment]::SetEnvironmentVariable($k,$settings[$k])
    }
    # For the motion audit leave CDEF on SVT in all three runs.
    $runs=if($AffineAudit){0,6,8,10,5,7,9}elseif($DirectAudit){0,1}elseif($SeedAudit){0,2,4,6,1,3,5}elseif($AngleAudit -or $KeyAudit -or $EarlyAudit -or $StopAudit){0,2,4,1,3}elseif($MotionAudit){0,10,9}elseif($WarpAudit){0,14,16,18,13,15,17}else{3,2,1,0}
    foreach($run in $runs){
        $case=if($DirectAudit){0}elseif($MotionAudit -or $WarpAudit -or $AngleAudit -or $KeyAudit -or $EarlyAudit -or $StopAudit -or $SeedAudit){3}else{$run}
        if($StopAudit){$env:VKCF_AV2_STOP="$run"}
        if($DirectAudit){$env:VKCF_AV2_CDEF_DIRECT="$run"}
        if($SeedAudit){$env:VKCF_AV2_SEED="$run"}
        if($EarlyAudit){$env:VKCF_AV2_EARLY_REF="$run"}
        if($KeyAudit){$env:VKCF_AV2_KEY_ANGLE="$run"}
        if($AngleAudit){$env:VKCF_AV2_ANGLE="$run"}
        if($WarpAudit){$env:VKCF_AV2_RANK="$run"}
        $policy=if($MotionAudit){$run}elseif($WarpAudit -or $AngleAudit -or $KeyAudit -or $EarlyAudit -or $StopAudit -or $SeedAudit){5}else{7}
        $env:VKCF_AV2_CONTEST="$policy"
        $prefix=if($DirectAudit){"$dir/direct$run"}elseif($SeedAudit){"$dir/seed$run"}elseif($StopAudit){"$dir/stop$run"}elseif($EarlyAudit){"$dir/early$run"}elseif($KeyAudit){"$dir/key$run"}elseif($AngleAudit){"$dir/angle$run"}elseif($MotionAudit){"$dir/contest$run"}elseif($WarpAudit){"$dir/rank$run"}else{"$dir/route$case"}
        $env:VKCF_AV2_CDEF_ISOLATE="$case"
        & "$bin/vkcf.exe" --codec av2 $src "$prefix.ivf" --segundos $Seconds --modo dual-flujo --lp 3 --preset 5 --crf 132 --perfil --av2-frames *> "$prefix.log"
        if($LASTEXITCODE -or (Select-String -LiteralPath "$prefix.log" -Pattern 'VUID|SYNC-HAZARD|Validation Error') -or
           !(Select-String -LiteralPath "$prefix.log" -Pattern 'Inserted device layer "VK_LAYER_KHRONOS_validation"')){
            Get-Content -LiteralPath "$prefix.log" -Tail 9
            throw "Integration failure in route $case"
        }
        $p=Get-Content -LiteralPath "$prefix.json" -Raw|ConvertFrom-Json
        Assert-Av2FrameStorage $p ([int][bool]$FrameStorage)
        Assert-Av2MiLayout $p $MiLayout
        Assert-Av2WorkerStorage $p ([int][bool]$WorkerStorage)
        Assert-Av2Contest $p $policy
        Assert-Av2CdefBatch $p $FusedBatch $transfer ([int][bool]$Compact)
        Assert-Av2History $p
        $trace=$p.device_trace
        if(!$trace.batch -or $trace.batch -ne $trace.submitted -or $trace.batch -ne $trace.completed -or
           $trace.device_lost -or $trace.host -ne 'idle'){throw "Trace mismatch in $case"}
        $map=[int]$p.cdef_gpu.submits
        $joint=[int]$p.joint_gpu.compute.calls
        if($p.failures -or $p.mismatches -or $p.open_me.pending -or !$p.open_me.frames -or !$p.stages.cdef.calls -or
           [int]$p.cdef_isolation.mode -ne $case -or [bool]$map -eq [bool]($case -band 1) -or
           [bool]$joint -eq [bool]($case -band 2) -or $p.cdef_gpu.incomplete_rows -or
           $p.queue_timing.cdef.samples -ne $map+$joint){throw "Routing mismatch in $case"}
        $hash=(Get-FileHash -LiteralPath "$prefix.ivf").Hash
        if($StopAudit){
            Assert-Av2Rank $p 17
            Assert-Av2Angle $p 1
            Assert-Av2KeyAngle $p 3
            Assert-Av2Stop $p $run
            if(!$run){$reference=$hash;continue}
            if(!($run%2) -and $reference -ne $hash){throw "Shortlist stop audit changed video in $run"}
            [pscustomobject]@{mode=$run;checked=$p.stop_gpu.checked;bytes=(Get-Item -LiteralPath "$prefix.ivf").Length
                excluded=($p.stop_gpu.classes|Measure-Object excluded -Sum).Sum
                missed=($p.stop_gpu.classes|Measure-Object missed -Sum).Sum}
            continue
        }
        if($SeedAudit){
            Assert-Av2Rank $p 17
            Assert-Av2Angle $p 1
            Assert-Av2KeyAngle $p 3
            Assert-Av2Seed $p $run
            if(!$run){$reference=$hash;continue}
            if(!($run%2) -and $reference -ne $hash){throw "Partition tree audit changed video in $run"}
            [pscustomobject]@{mode=$run;checked=$p.seed_gpu.checked;bytes=(Get-Item -LiteralPath "$prefix.ivf").Length
                accepted=($p.seed_gpu.layers|Measure-Object accepted -Sum).Sum
                matches=($p.seed_gpu.layers|Measure-Object matches -Sum).Sum}
            continue
        }
        if($EarlyAudit){
            Assert-Av2Rank $p 17
            Assert-Av2Angle $p 1
            Assert-Av2KeyAngle $p 3
            Assert-Av2Early $p $run
            if(!$run){$reference=$hash;continue}
            if(!($run%2) -and $reference -ne $hash){throw "Early reference audit changed video in $run"}
            [pscustomobject]@{mode=$run;checked=$p.early_gpu.checked;bytes=(Get-Item -LiteralPath "$prefix.ivf").Length
                filtered=($p.early_gpu.layers|Measure-Object filtered -Sum).Sum
                hits=($p.early_gpu.layers|Measure-Object hits -Sum).Sum}
            continue
        }
        if($KeyAudit){
            Assert-Av2Rank $p 17
            Assert-Av2Angle $p 1
            Assert-Av2KeyAngle $p $run
            if($p.open_me.pipeline_builds -ne 1 -or $p.open_me.pipeline_setup_ms -le 0 -or
               $p.open_me.pipeline_setup_ms -gt $p.setup_ms){throw 'Unexpected motion pipeline setup'}
            if(!$run){$reference=$hash;continue}
            if(!($run%2) -and $reference -ne $hash){throw "Key audit changed video in $run"}
            $p.key_angle_gpu
            continue
        }
        if($AngleAudit){
            Assert-Av2Rank $p 17
            Assert-Av2Angle $p $run
            if(!$run){$reference=$hash;continue}
            if(!($run%2) -and $reference -ne $hash){throw "Angular audit changed video in $run"}
            [pscustomobject]@{mode=$run;checked=$p.angle_gpu.checked;bytes=(Get-Item -LiteralPath "$prefix.ivf").Length
                excluded=($p.angle_gpu.layers|Measure-Object excluded -Sum).Sum
                missed=($p.angle_gpu.layers|Measure-Object misses -Sum).Sum}
            continue
        }
        if($WarpAudit){
            Assert-Av2Rank $p $run
            if(!$run){$reference=$hash;continue}
            if(!($run%2) -and $reference -ne $hash){throw "Warp audit changed video in $run"}
            & "$PSScriptRoot/../benchmarks/av2-rank.ps1" -Profile "$prefix.json"
            continue
        }
        if($MotionAudit){continue}
        if($DirectAudit){Assert-Av2Direct $p $run -ExpectFallback:$ExpectFallback}
        if($reference -and $hash -ne $reference){throw "CDEF changed video in $case"}
        $reference=$hash
        [pscustomobject]@{route=$case;device=$p.gpu;mapSubmits=$map;jointSubmits=$joint;sha256=$hash}
    }
    if($MotionAudit){
        & "$PSScriptRoot/../benchmarks/av2-contest.ps1" -Baseline "$dir/contest0.ivf" -Audit "$dir/contest10.ivf" -Active "$dir/contest9.ivf"
    }
}finally{
    foreach($k in $old.Keys){[Environment]::SetEnvironmentVariable($k,$old[$k])}
}
