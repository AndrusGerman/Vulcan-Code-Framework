#requires -Version 7.0
# Report potential damage in a shadow run and how much was bypassed
# in a separate real encode. The latter may change subsequent blocks.
param([Parameter(Mandatory)][string]$Baseline,
      [Parameter(Mandatory)][string]$Audit,
      [Parameter(Mandatory)][string]$Active)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/av2-review.ps1"
if((Get-FileHash -LiteralPath $Audit).Hash -ne (Get-FileHash -LiteralPath $Baseline).Hash){
    throw 'Spatial audit changed the baseline video'
}
$settings=$null
$profiles=foreach($file in $Baseline,$Audit,$Active){
    $p=Get-Content -LiteralPath ([IO.Path]::ChangeExtension($file,'json')) -Raw|ConvertFrom-Json
    $identity=@($p.mode,$p.cdef_gpu.band_rows,[int]$p.cdef_gpu.fused_batch,[int]$p.cdef_gpu.staged,$p.open_me.frames,$p.pd1.calls,$p.tpl_gpu.mode) -join '/'
    if($p.failures -or $p.mismatches -or !$p.open_me.frames -or $p.open_me.pending -or
       ($settings -and $settings -ne $identity)){throw 'Incompatible contest profiles'}
    $settings=$identity
    $p
}
$control,$shadow,$live=$profiles
$policy=[int]$live.contest_gpu.mode
if($policy -notin 1,3,5,7,9){throw 'Expected an active policy'}
Assert-Av2Contest $control 0
Assert-Av2Contest $shadow ($policy+1)
Assert-Av2Contest $live $policy
if($shadow.contest_gpu.tiles -ne $live.contest_gpu.tiles){throw 'Inconsistent contest grid'}
$eligible=@($shadow.contest_gpu.bins | Select-Object -Skip ([Math]::Max(0,[int]((5-$policy)/2))))
$blocks=($eligible|Measure-Object blocks -Sum).Sum
if(!$blocks){throw 'No eligible block in audit'}
[pscustomobject]@{
    policy=$policy
    motionAudit=$shadow.contest_gpu.search
    motionActive=$live.contest_gpu.search
    frames=$live.contest_gpu.frames
    checked=$shadow.contest_gpu.checked
    eligible=$blocks
    generated=($eligible|Measure-Object generated -Sum).Sum
    winningIntraPct=100*($eligible|Measure-Object intra -Sum).Sum/$blocks
    intraWorkerMs=($eligible|Measure-Object ms -Sum).Sum
    liveBlocks=($live.contest_gpu.bins|Measure-Object blocks -Sum).Sum
    liveCandidates=($live.contest_gpu.bins|Measure-Object generated -Sum).Sum
    pd0WorkerMs=@($control.pd0.ms,$live.pd0.ms)
    pd1WorkerMs=@($control.pd1.ms,$live.pd1.ms)
    gpuOpenMeMs=@($control.queue_timing.open_me.gpu_ms,$live.queue_timing.open_me.gpu_ms)
    childCpuMs=@($control.host_timing.child_cpu_ms,$live.host_timing.child_cpu_ms)
}
