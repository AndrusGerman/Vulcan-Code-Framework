#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
function New-IntraProfile([int]$mode){
    $audit=$mode%2 -eq 0
    $gate=@{mode=$mode;frames=2;tiles=16;errors=0;checked=16*[int]$audit;grades=@(5,5,2,4)
        bins=@(@{blocks=0;candidates=0;intra_winners=0;worker_ms=0},
               @{blocks=0;candidates=0;intra_winners=0;worker_ms=0},
               @{blocks=2;candidates=40;intra_winners=[int]$audit;worker_ms=1.2*[int]$audit})}
    @{mode=71;stop_gpu=@{mode=13;cache_override=0};tip_moments=@{frames=2;tiles=16};tip_gpu=@{blocks=16};intra_gate=$gate}
}
Assert-Av2IntraGate @{} 0
$base='trial-rank17-contest5-angle1-key3-stop13-warp0'
$failed=0
foreach($mode in 1..6){
    Assert-Av2IntraGate (New-IntraProfile $mode) $mode
    Assert-Av2LoopInputs @($base,"$base-intra$mode") '' '' ''
    if($mode%2 -eq 0){
        try{Assert-Av2LoopInputs @("$base-intra$mode") '' '' ''; $bad=$true}catch{$bad=$false}
        if($bad){throw 'Accepted an unpaired audit'}
    }else{Assert-Av2LoopInputs @("$base-intra$mode") '' '' ''}
    foreach($case in 'disabled','empty','tile','missing','missingTime','coverage','class','timing','counter','cache','winner','errors','bins','grade','policy'){
        $expected=$mode
        $p=New-IntraProfile $mode
        $g=$p.intra_gate
        switch($case){
            disabled {$expected=0}
            empty {$g.frames=$p.tip_moments.frames=0}
            tile {$p.tip_gpu.blocks++}
            missing {$g.Remove('checked')}
            missingTime {$g.bins[0].Remove('worker_ms')}
            coverage {$g.checked++}
            class {$g.grades[0]--}
            timing {$g.bins[2].worker_ms=-1}
            counter {$g.bins[2].candidates=1}
            cache {$p.stop_gpu.cache_override=3}
            winner {$g.bins[2].intra_winners=if($mode%2){1}else{3}}
            errors {$g.errors=1}
            bins {$g.bins=$g.bins[0..1]}
            grade {$g.bins[0].blocks=1;$g.bins[0].candidates=if($mode -le 4){1}else{-1}}
            policy {$p.stop_gpu.mode=11}
        }
        try{Assert-Av2IntraGate $p $expected}catch{$failed++;continue}
        throw "Accepted corrupt profile $mode $case"
    }
}
"AV2 intra gate OK, $failed invalid reports rejected"
