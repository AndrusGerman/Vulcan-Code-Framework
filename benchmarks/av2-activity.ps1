#requires -Version 7.0
# Use VKCF_AV2_ACTIVITY=1 in the environment of av2-loop.ps1.
param([Parameter(Mandatory)][string]$Directory)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
. "$PSScriptRoot/av2-clock.ps1"
Assert-Av2Timing $Directory
$baseNames='motion','temporal_filter','tpl','mode_decision','deblock','cdef','restoration','entropy','source_ops'
$bins='uncovered','one','two','three_four','five_eight','more'
foreach($row in (Import-Csv -LiteralPath "$Directory/times.csv")){
    $key="$($row.round)-$($row.mode)"
    $p=Get-Content -LiteralPath "$Directory/$key.json" -Raw|ConvertFrom-Json
    $names=$baseNames
    if('resources' -in $p.stages.PSObject.Properties.Name){
        $names+='resources','analysis','picture_decision','initial_rate','picture_manager','rate_control','mode_config','packetization'
    }
    $a=$p.activity
    $span=$a.span_ms
    if($a.dropped -or $span -le 0 -or $span -gt 1000*[double]$row.seconds+1){throw "Incomplete trace $key"}
    if('mode_config' -in $p.PSObject.Properties.Name){
        $cfg=$p.mode_config
        $items=$p.stages.mode_config.calls
        $total=0.0
        foreach($group in ('init','source_tools','motion_field','tip_disabled tip_bidir tip_single_side',
                            'tip_first_skip tip_first_normal','tables','post')){
            $count=0
            foreach($section in ($group -split ' ')){
                $count+=$cfg.$section.calls
                $total+=$cfg.$section.ms
            }
            if($count -ne $items){throw "Configuration counter mismatch $key/$group"}
        }
        if($total -gt $p.stages.mode_config.ms+0.001){throw "Configuration intervals overlap $key"}
    }
    $tip=$null
    if('tip_gpu' -in $p.PSObject.Properties.Name -and $p.tip_gpu.mode){
        $t=$p.tip_gpu
        if($t.differences -or $t.compute.calls -gt $p.stages.mode_config.calls -or
           $t.proposed -gt $t.compute.calls -or $t.skipped -gt $t.proposed -or
           $t.skipped -gt $p.mode_config.tip_disabled.calls -or $t.gain -gt $t.single -or
           $t.compute.ms -gt $p.stages.mode_config.ms+0.001 -or
           ($t.mode -eq 2 -and ($t.skipped -or $t.checked -ne $t.blocks))){
            throw "Invalid TIP counts $key"
        }
        $gpu=$null
        if('queue_timing' -in $p.PSObject.Properties.Name){
            $gpu=$p.queue_timing.tip.gpu_ms
            if($p.queue_timing.tip.samples -ne $t.compute.calls){throw "Incomplete TIP timestamps $key"}
        }
        $tip=[pscustomobject]@{probes=$t.compute.calls;skipped=$t.skipped;hostMs=$t.compute.ms;gpuMs=$gpu
            kept=$p.mode_config.tip_bidir.calls+$p.mode_config.tip_single_side.calls
            potentialGainPct=if($t.single){100*$t.gain/$t.single}else{0}}
    }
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
        tip=$tip
        exclusiveMs=($names|ForEach-Object { [pscustomobject]@{stage=$_;ms=$a.areas.$_.alone_ms} }|Sort-Object ms -Descending)
        run=$key; span_s=$span/1000; meanTasks=$work/$span; onePct=100*$a.task_bins_ms.one/$span
        uncoveredPct=100*$a.task_bins_ms.uncovered/$span; mdPct=100*$a.areas.mode_decision.wall_ms/$span
        mdOnlyPct=100*$a.areas.mode_decision.alone_ms/$span; mdSinglePct=100*$a.md_single_task_ms/$span
        temporalOnlyPct=100*$a.areas.temporal_filter.alone_ms/$span; tplOnlyPct=100*$a.areas.tpl.alone_ms/$span
        waitPct=100*$a.wait_union_ms/$span; waitOutsideMdPct=100*$a.wait_without_md_ms/$span
    }
}
