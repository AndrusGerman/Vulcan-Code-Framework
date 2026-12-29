#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
function New-SeedTrace([int]$mode){
    $audit=$mode%2 -eq 0
    $r=@{mode=$mode;frames=3;roots=1530;checked=1530*[int]$audit;errors=0
         layers=@(foreach($i in 0..7){
             @{tried=0;accepted=0;used=0;leaves32=0;leaves64=0;leaves128=0;cells=0;matches=0;pd0_worker_ms=0}
         })}
    $r.layers[2]=@{tried=4;accepted=2;used=2*($mode%2);leaves32=4;leaves64=3;leaves128=4
                   cells=320;matches=96*[int]$audit;pd0_worker_ms=2.7*[int]$audit}
    @{open_me=@{frames=3};contest_gpu=@{mode=5;frames=3;tiles=6120};rank_gpu=@{mode=17;tiles=6120}
      seed_gpu=$r;field=@{pd0_replaced=10};pd0=@{calls=20}}
}
Assert-Av2Seed @{} 0
$count=0
foreach($mode in 1..6){
    Assert-Av2Seed (New-SeedTrace $mode) $mode
    foreach($case in 'mode','frames','check','errors','rank','tx','roots','layers','used',
                     'empty','mixed','missing','disable','matches','time','negative','badTime',
                     'contest','early','stop','badType','steal','leaves','geometry','area','cpu','reference'){
        $p=New-SeedTrace $mode
        $a=$p.seed_gpu
        $l=$a.layers[2]
        $policy=$mode
        switch($case){
            mode {$a.mode++}
            frames {$p.open_me.frames++}
            check {$a.checked++}
            errors {$a.errors++}
            rank {$p.rank_gpu.mode=14}
            tx {$p.tx_gpu=@{mode=1}}
            roots {$a.roots++}
            layers {$a.layers=$a.layers[0..3]}
            used {$l.used++}
            empty {$a.layers[2]=$a.layers[0]}
            mixed {$l.tried=1}
            missing {$l.Remove('cells')}
            disable {$policy=0}
            matches {$l.matches=321}
            time {$l.pd0_worker_ms=-0.1}
            negative {$l.matches=-1}
            badTime {$l.pd0_worker_ms=[double]::NaN}
            contest {$p.contest_gpu.mode=3}
            early {$p.early_gpu=@{mode=1}}
            stop {$p.stop_gpu=@{mode=1}}
            badType {$l.pd0_worker_ms='0'}
            steal {$a.layers[0].tried=1}
            leaves {$l.leaves32++}
            geometry {$l.cells=256;$l.leaves128=3}
            area {$l.leaves64=5}
            cpu {$p.pd0.calls=1}
            reference {if($mode%2){$p.field.pd0_replaced=1}else{$l.used=2}}
        }
        $caught=$false
        try{Assert-Av2Seed $p $policy}catch{$caught=$true}
        if(!$caught){throw "Accepted invalid partition trace for $mode/$case"}
        ++$count
    }
}
"Rejected $count inconsistent partition profiles"
