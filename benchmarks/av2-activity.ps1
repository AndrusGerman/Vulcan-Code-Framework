#requires -Version 7.0
# Use VKCF_AV2_ACTIVITY=1 in the environment of av2-loop.ps1.
param([Parameter(Mandatory)][string]$Directory)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
. "$PSScriptRoot/av2-clock.ps1"
Assert-Av2Timing $Directory
$names='motion','temporal_filter','tpl','mode_decision','deblock','cdef','restoration','entropy','source_ops'
$bins='uncovered','one','two','three_four','five_eight','more'
foreach($row in (Import-Csv -LiteralPath "$Directory/times.csv")){
    $key="$($row.round)-$($row.mode)"
    $p=Get-Content -LiteralPath "$Directory/$key.json" -Raw|ConvertFrom-Json
    $a=$p.activity
    $span=$a.span_ms
    if($a.dropped -or $span -le 0 -or $span -gt 1000*[double]$row.seconds+1){throw "Incomplete trace $key"}
    $sum=0.0
    foreach($bin in $bins){$sum+=$a.task_bins_ms.$bin}
    if([math]::Abs($sum-$span) -gt 0.001){throw "Missing time bins $key"}
    $n=0
    $work=0.0
    foreach($name in ($names+@('lock_wait','submit_fence'))){
        $v=$a.areas.$name
        $n+=$v.count
        if($v.wall_ms -lt 0 -or $v.wall_ms -gt $span -or $v.worker_ms -lt $v.wall_ms -or
           $v.worker_ms -gt $v.peak*$v.wall_ms+0.001){throw "Invalid interval union $key/$name"}
        if($name -in $names){
            $work+=$v.worker_ms
            if($v.alone_ms -gt $v.wall_ms -or $v.count -ne $p.stages.$name.calls -or
               [math]::Abs($v.worker_ms-$p.stages.$name.ms) -gt 0.001){throw "Worker counter mismatch $key/$name"}
        }
    }
    if($n -ne $a.intervals -or $a.md_single_task_ms -gt $a.areas.mode_decision.alone_ms -or
       $a.wait_without_md_ms -gt $a.wait_union_ms -or $a.wait_union_ms -gt $span){throw "Broken trace $key"}
    [pscustomobject]@{
        run=$key; span_s=$span/1000; meanTasks=$work/$span; onePct=100*$a.task_bins_ms.one/$span
        uncoveredPct=100*$a.task_bins_ms.uncovered/$span; mdPct=100*$a.areas.mode_decision.wall_ms/$span
        mdOnlyPct=100*$a.areas.mode_decision.alone_ms/$span; mdSinglePct=100*$a.md_single_task_ms/$span
        temporalOnlyPct=100*$a.areas.temporal_filter.alone_ms/$span; tplOnlyPct=100*$a.areas.tpl.alone_ms/$span
        waitPct=100*$a.wait_union_ms/$span; waitOutsideMdPct=100*$a.wait_without_md_ms/$span
    }
}
