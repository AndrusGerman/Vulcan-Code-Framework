#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
$base='dual-flujo-rank17-contest5-angle1-key3-stop13-warp0'
Assert-Av2Scout @{} 0
foreach($name in "$base-scout7","$base-scout1-fan1","$base-scout4-phase3","test-scout2","$base-margin7-scout3"){
    try{Get-Av2BranchMode $name|Out-Null}catch{continue}
    throw "Accepted $name"
}
$count=0
foreach($mode in 1..6){
    $r=Get-Av2BranchMode "$base-scout$mode"
    if($r.scout -ne $mode -or $r.margin -ne 7 -or $r.base -ne $base){throw 'Bad selector'}
    $audit=[int]($mode%2 -eq 0)
    if($audit -and (Get-Av2RequiredPeer "$base-scout$mode") -ne "$base-margin7"){throw 'Bad peer'}
    foreach($case in 'ok','off','policy','frames','tiles','checked','errors','fan','empty','grade','base','negative',
                     'winner','fraction','integer','float','time','over','union','invalid','mode'){
        $layers=@()
        foreach($l in 0..7){
            $layers+=,@(foreach($i in 0..6){@{calls=0;selected=0;integer=0;fractional=0;changed=0;winners=0;changed_winners=0;worker_ms=0.0}})
        }
        $b=$layers[4][6]
        $b.calls=$b.selected=4
        $b.integer=4;$b.fractional=3;$b.changed=2;$b.winners=2;$b.changed_winners=1;$b.worker_ms=0.2*$audit
        $m=@{mode=$mode;frames=3;tiles=48;checked=48*$audit;errors=0;layers=$layers}
        $p=@{margin_gpu=@{mode=7;frames=4;quadrants=256};fan_gpu=@{mode=5;frames=1;quadrants=64};scout_gpu=$m}
        $expected=$mode
        switch($case){
            off {$expected=0}
            mode {$m.mode=9}
            policy {$p.margin_gpu.mode=8}
            frames {$m.frames++}
            tiles {$m.tiles++}
            checked {$m.checked++}
            errors {$m.errors=1}
            fan {$p.fan_gpu.mode=6}
            empty {$b.integer=$b.fractional=0}
            grade {$layers[2]=@()}
            base {$layers[0][3].calls=1}
            negative {$b.selected=-1}
            winner {$b.changed_winners=3}
            fraction {$b.fractional=5}
            integer {$b.integer=6}
            float {$b.calls=4.0}
            time {$b.worker_ms=if($audit){-1}else{1}}
            over {$b.calls=3}
            union {$b.changed=4}
            invalid {$layers[2][0].calls=2}
        }
        try{Assert-Av2Scout $p $expected}catch{if($case -eq 'ok'){throw};$count++;continue}
        if($case -ne 'ok'){throw "Accepted scout case $case"}
    }
}
"AV2 scout checks OK, rejected $count invalid profiles"
