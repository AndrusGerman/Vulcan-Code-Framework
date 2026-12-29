#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
$base='dual-flujo-rank17-contest5-angle1-key3-stop13-warp0'
Assert-Av2Margin @{} 0
foreach($name in "$base-margin1-phase1","$base-margin1-intra1","$base-margin9","test-margin2","$base-quota3-margin3"){
    try{Get-Av2BranchMode $name|Out-Null}catch{continue}
    throw "Accepted $name"
}
$count=0
foreach($mode in 1..8){
    foreach($reverse in 0,1){
    $route=Get-Av2BranchMode "$base-margin$mode"
    if($route.base -ne $base -or $route.margin -ne $mode -or $route.intra+$route.quota+$route.fan+$route.phase){throw 'Route'}
    $audit=[int]($mode%2 -eq 0)
    foreach($case in 'valid','off','policy','frames','tiles','check','error','cross','empty','grades','large','small',
                     'outside','negative','fraction','layers','badKey','worker','unused','winners','inactive','angular'){
        $layers=@()
        foreach($l in 0..7){
            $layers+=,@(foreach($i in 0..6){@{blocks=0;candidates=0;intra_winners=0;worker_ms=0.0}})
        }
        $i=3+3*$reverse-[int][Math]::Floor(($mode-1)/2)
        if($mode -ge 7){$i=if($reverse){6}else{2}}
        $b=$layers[5][$i]
        $b.blocks=3;$b.candidates=36;$b.worker_ms=1.3*$audit;$b.intra_winners=if($audit){1}else{3*$reverse}
        $m=@{mode=$mode;frames=1;quadrants=16;checked=16*$audit;errors=0;layers=$layers}
        $p=@{mode=71;stop_gpu=@{mode=13;cache_override=0};key_angle_gpu=@{mode=3};angle_gpu=@{mode=1}
            open_me=@{frames=1};contest_gpu=@{mode=5;tiles=4};margin_gpu=$m}
        if($mode -ge 7){$p.fan_gpu=@{mode=$mode-2}}
        $expected=$mode
        switch($case){
            angular {$p.fan_gpu=@{mode=1}}
            off {$expected=0}
            policy {$m.mode=9}
            frames {$m.frames++}
            tiles {$m.quadrants=8}
            check {$m.checked=1}
            error {$m.errors=1}
            cross {$p.phase_gpu=@{mode=1}}
            empty {$b.blocks=$b.intra_winners=$b.candidates=$b.worker_ms=0}
            grades {$layers[0]=@()}
            large {$b.intra_winners=4}
            small {$b.candidates=2}
            outside {$layers[3][0].candidates=1}
            negative {$b.blocks=-1}
            fraction {$b.candidates=3.5}
            layers {$m.layers=@()}
            badKey {$p.key_angle_gpu.mode=1}
            worker {$b.worker_ms=if($audit){-1}else{1}}
            unused {$layers[1][1].worker_ms=1}
            winners {$b.intra_winners=if($audit){-1}else{1}}
            inactive {$layers[7][0].blocks=1;$layers[7][0].candidates=4}
        }
        try{Assert-Av2Margin $p $expected}catch{if($case -eq 'valid'){throw};$count++;continue}
        if($case -ne 'valid'){throw "Margin case accepted $case"}
    }
    }
}
"AV2 spatial margin OK, $count invalid reports rejected"
