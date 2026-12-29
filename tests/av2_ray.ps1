#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
$base='dual-flujo-rank17-contest5-angle1-key3-stop13-warp0'
Assert-Av2Ray @{} 0
foreach($label in "$base-ray7","$base-ray1-origin1","$base-margin7-ray2","other-ray1"){
    try{Get-Av2BranchMode $label|Out-Null}catch{continue}
    throw "Accepted $label"
}
$bad=0
foreach($mode in 1..6){
    $label="$base-ray$mode"
    $sel=Get-Av2BranchMode $label
    $audit=$mode%2 -eq 0
    $peer=Get-Av2RequiredPeer $label
    if($sel.base -ne $base -or $sel.ray -ne $mode -or $sel.margin -ne 7 -or $sel.scout -or $sel.origin -or
       ($audit -and $peer -ne "$base-margin7") -or (!$audit -and $peer)){throw 'Bad ray selector'}
    foreach($case in 'ok','off','wrong','over','negative','float','miss','bad','low','count','frames','quads','trials',
                     'zero','missing','time','competing','fan','type','margin','error','skew','used'){
        $r=@{mode=$mode;frames=10;quadrants=81600;blocks=100;trials=1300;excluded=700;errors=0
             misses=[int]$audit;checked=81600*[int]$audit;rejected=80*[int]$audit;worker_ms=3.5*[int]$audit}
        $p=@{mode=71;ray_gpu=$r;angle_gpu=@{layers=@(@{wins=30;blocks=120;trials=1700;excluded=200})}
            margin_gpu=@{mode=7};fan_gpu=@{mode=5;frames=10;quadrants=81600;excluded=200};tip_moments=@{mode=1}}
        $expected=$mode
        switch($case){
            off {$expected=0}
            wrong {$r.mode=0}
            over {$r.excluded=1301}
            negative {$r.misses=-1}
            float {$r.checked=1.2}
            miss {$r.misses=31}
            bad {$r.rejected=701}
            low {$r.blocks=0}
            count {$r.blocks=121}
            frames {$r.frames=9}
            quads {$r.quadrants=81610}
            trials {$r.trials=1301}
            zero {$r.excluded=0}
            missing {$r.Remove('checked')}
            time {$r.worker_ms=-2}
            competing {$p.origin_gpu=@{mode=1}}
            fan {$p.fan_gpu.mode=4}
            type {$r.worker_ms='0'}
            margin {$p.margin_gpu.mode=8}
            error {$r.errors=1}
            skew {$r.quadrants=81599}
            used {$r.checked=81600*[int](!$audit)}
        }
        try{Assert-Av2Ray $p $expected}catch{
            if($case -eq 'ok'){throw}
            $bad++
            continue
        }
        if($case -ne 'ok'){throw "Accepted ray $mode $case"}
    }
}
"Ray profiles OK, rejected $bad invalid cases"
