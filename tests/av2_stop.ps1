#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
function New-StopTrace([int]$mode){
    $audit=$mode%2 -eq 0
    $r=@{mode=$mode;frames=3;quadrants=24480;checked=24480*[int]$audit;errors=0
         classes=@(foreach($i in 0..2){
             @{blocks=2;trials=12;excluded=6;rejected=4*[int]$audit;better=[int]$audit
               missed=[int]$audit;excluded_worker_ms=2.7*[int]$audit}
         })}
    if($mode -ge 5){
        foreach($k in @($r.classes[0].Keys)){$r.classes[0][$k]=0}
    }
    if($mode -ge 11){
        $r.reuse=@{queries=10;matches=6;checked=6*[int]$audit;errors=0;rejected=5;pixels=1280}
    }
    @{open_me=@{frames=3};contest_gpu=@{mode=5;frames=3;tiles=6120};rank_gpu=@{mode=17;tiles=6120};stop_gpu=$r}
}
Assert-Av2Stop @{} 0
$count=0
Assert-Av2LoopInputs @('test','test-stop10','test-stop9','test-stop9-direct1') '1' '1' '1'
foreach($mode in 'test-stop10','test-stop12','test-stop14','test-stop9-direct1','test-stop11-direct1','test-stop13-direct1'){
    try{Assert-Av2LoopInputs @($mode) '1' '1' '1'}catch{continue}
    throw "Required peer missing for $mode"
}
foreach($mode in 1..14){
    Assert-Av2Stop (New-StopTrace $mode) $mode
    if($mode -ge 5){
        $fake=New-StopTrace $mode
        $fake.stop_gpu.classes[0]=$fake.stop_gpu.classes[1]
        $caught=$false
        try{Assert-Av2Stop $fake $mode}catch{$caught=$true}
        if(!$caught){throw 'Affine stop should never discard intra predictions'}
    }
    foreach($case in 'mode','coverage','check','errors','rank','tx','tiles','classes','tooMany',
                     'exclude','unused','overlap','missing','disable','miss','time','negative','badTime',
                     'contest','early','audit','badType','missOverlap','unreported'){
        $p=New-StopTrace $mode
        $a=$p.stop_gpu
        $l=$a.classes[2]
        $policy=$mode
        switch($case){
            mode {$a.mode++}
            coverage {$p.open_me.frames++}
            check {$a.checked++}
            errors {$a.errors++}
            rank {$p.rank_gpu.mode=14}
            tx {$p.tx_gpu=@{mode=1}}
            tiles {$a.quadrants++}
            classes {$a.classes=$a.classes[0..1]}
            tooMany {$l.trials=1025}
            exclude {$l.excluded=13}
            unused {foreach($entry in $a.classes){$entry.excluded=$entry.rejected=$entry.better=$entry.missed=$entry.excluded_worker_ms=0}}
            overlap {$l.rejected=5;$l.better=2}
            missing {$l.Remove('missed')}
            disable {$policy=0}
            miss {$l.missed=3}
            time {$l.excluded_worker_ms=-0.1}
            negative {$l.blocks=-1}
            badTime {$l.excluded_worker_ms=[double]::NaN}
            contest {$p.contest_gpu.mode=3}
            early {$p.early_gpu=@{mode=1}}
            audit {if($mode%2){$l.rejected=1}else{$l.rejected=$l.excluded}}
            badType {$l.excluded_worker_ms='0'}
            missOverlap {$l.missed=2;$l.rejected=5;$l.better=0}
            unreported {$l.Remove('excluded_worker_ms')}
        }
        $caught=$false
        try{Assert-Av2Stop $p $policy}catch{$caught=$true}
        if(!$caught){throw "Accepted invalid shortlist trace for $mode/$case"}
        ++$count
    }
}
foreach($mode in 11..14){
    foreach($case in 'missing','empty','excess','checks','mismatch','exclusion','area','fraction','small','type'){
        $p=New-StopTrace $mode
        $r=$p.stop_gpu.reuse
        switch($case){
            missing {$p.stop_gpu.Remove('reuse')}
            empty {$r.Remove('pixels')}
            excess {$r.queries=1}
            checks {$r.checked++}
            mismatch {$r.errors++}
            exclusion {$r.rejected=7}
            area {$r.pixels=1000000}
            fraction {$r.pixels++}
            small {$r.pixels=16}
            type {$r.matches='6'}
        }
        try{Assert-Av2Stop $p $mode}catch{$count++;continue}
        throw "Invalid reuse accepted $mode/$case"
    }
}
"Rejected $count inconsistent stop profiles"
