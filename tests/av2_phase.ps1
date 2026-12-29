#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
$base='dual-flujo-rank17-contest5-angle1-key3-stop13-warp0'
Assert-Av2Phase @{} 0
foreach($name in "$base-fan1-phase1","$base-phase1-intra1","$base-phase9","test-phase2","$base-phase2-quota4"){
    try{Get-Av2BranchMode $name|Out-Null}catch{continue}
    throw "Accepted $name"
}
$count=0
foreach($mode in 1..8){
    $route=Get-Av2BranchMode "$base-phase$mode"
    if($route.base -ne $base -or $route.phase -ne $mode -or $route.intra+$route.quota+$route.fan){throw 'Route'}
    foreach($case in 'valid','off','policy','no_anchors','costs','error','cross','unused','votes','large','small',
                     'outside','matched','neighbors','improved','negative','fraction','empty','absent','badKey','map','audit','size','missing','blend'){
        $s=@{calls=4;pixels=16384;votes=3;covered_pixels=12288;neighbors=2;improved=1;matched=2*[int]($mode%2 -eq 0)}
        $z=@{calls=0;pixels=0;votes=0;covered_pixels=0;neighbors=0;improved=0;matched=0}
        $p=@{mode=71;stop_gpu=@{mode=13;cache_override=0};key_angle_gpu=@{mode=3};angle_gpu=@{mode=1}
            open_me=@{anchors=3;probe_costs=27;anchor_errors=0}
            phase_gpu=@{mode=$mode;me=$s;pme=$z}}
        if($mode -ge 7){
            $s.neighbors=$s.improved=0
            $p.open_me.frames=1
            $p.contest_gpu=@{tiles=4}
            $p.phase_gpu.response=@{frames=1;tiles=4;checked=[int]($mode -eq 8);errors=0}
        }
        $m=$mode
        switch($case){
            off {$m=0}
            policy {$p.phase_gpu.mode='bad'}
            no_anchors {$p.open_me.anchors=$p.open_me.probe_costs=0}
            costs {$p.open_me.probe_costs++}
            error {$p.open_me.anchor_errors++}
            cross {$p.split_quota=@{mode=1}}
            unused {$p.phase_gpu.me=$z}
            votes {$s.calls=2}
            large {$s.pixels=9999999}
            small {$s.covered_pixels=3072}
            outside {$s.pixels=8192}
            matched {$s.matched=if($mode%2){1}else{4}}
            neighbors {$s.neighbors=4}
            improved {$s.improved=3}
            negative {$s.neighbors=-1}
            fraction {$s.calls=4.5}
            empty {$z.pixels=1}
            absent {$p.phase_gpu.Remove('pme')}
            badKey {$p.key_angle_gpu.mode=1}
            map {$p.phase_gpu.response=@{frames=1;tiles=4;checked=0;errors=1}}
            audit {$p.phase_gpu.response=@{frames=1;tiles=4;checked=[int]($mode -eq 7);errors=0}}
            size {$p.phase_gpu.response=@{frames=1;tiles=4;checked=5;errors=0}}
            missing {$p.phase_gpu.response=@{frames=1;tiles=4;errors=0}}
            blend {if($mode -ge 7){$s.neighbors=1}else{$p.phase_gpu.response=@{frames=1}}}
        }
        try{Assert-Av2Phase $p $m}catch{if($case -eq 'valid'){throw};$count++;continue}
        if($case -ne 'valid'){throw "Bad phase accepted $case"}
    }
}
"AV2 half-pixel proposal OK, $count invalid reports rejected"
