#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
function New-FanReport([int]$Mode){
    $audit=[int]($Mode%2 -eq 0)
    @{mode=71;key_angle_gpu=@{mode=3};stop_gpu=@{mode=13;cache_override=0}
      angle_gpu=@{mode=1;frames=32;quadrants=3200;layers=@(@{blocks=100;trials=500;excluded=150;wins=3})}
      fan_gpu=@{mode=$Mode;frames=2;quadrants=200;checked=200*$audit;errors=0;blocks=90;trials=340
                excluded=45;rejected=38*$audit;misses=2*$audit;worker_ms=0.64*$audit}}
}
Assert-Av2Fan @{} 0
$base='trial-rank17-contest5-angle1-key3-stop13-warp0'
$failed=0
foreach($mode in 1..6){
    Assert-Av2Fan (New-FanReport $mode) $mode
    Assert-Av2LoopInputs @($base,"$base-fan$mode") '' '' ''
    if($mode%2 -eq 0){
        try{Assert-Av2LoopInputs @("$base-fan$mode") '' '' ''; $bad=$true}catch{$bad=$false}
        if($bad){throw 'Accepted unpaired base angular audit'}
    }else{Assert-Av2LoopInputs @("$base-fan$mode") '' '' ''}
    foreach($case in 'off','empty','fraction','geometry','duplicated','badCount','badPolicy','badStop','badKey',
                     'unverified','unknown','changed','missing','cross','excluded','timing','overlap','badBlock','miss','stale'){
        $p=New-FanReport $mode
        $f=$p.fan_gpu
        $expected=$mode
        switch($case){
            off {$expected=0}
            empty {$f.frames=0}
            fraction {$f.trials=299.5}
            geometry {$f.quadrants++}
            duplicated {$f.frames=33;$f.quadrants=3300;$f.checked=3300*[int]($mode%2 -eq 0)}
            badCount {$f.rejected=46}
            badPolicy {$p.stop_gpu.cache_override=3}
            badStop {$p.stop_gpu.mode=11}
            badKey {$p.key_angle_gpu.mode=1}
            unverified {$f.checked++}
            unknown {$f.errors=1}
            changed {$f.mode=7}
            missing {$f.Remove('checked')}
            cross {$p.intra_gate=@{mode=5}}
            excluded {$f.excluded=0}
            timing {$f.worker_ms=[double]::NaN}
            overlap {$f.trials=351}
            badBlock {$f.blocks=110}
            miss {$f.misses=if($mode%2){1}else{4}}
            stale {$f.worker_ms=if($mode%2){0.1}else{-1}}
        }
        try{Assert-Av2Fan $p $expected}catch{$failed++;continue}
        throw "Accepted corrupt fan report $mode $case"
    }
}
"AV2 base angular masks OK, $failed invalid reports rejected"
