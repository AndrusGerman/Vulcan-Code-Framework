#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
$base='dual-flujo-rank17-contest5-angle1-key3-stop13-warp0'
Assert-Av2Origin @{} 0
foreach($label in "$base-origin3","$base-origin1-scout1","$base-margin7-origin2","other-origin1"){
    try{Get-Av2BranchMode $label|Out-Null}catch{continue}
    throw "Accepted $label"
}
$bad=0
foreach($mode in 1,2){
    $label="$base-origin$mode"
    $r=Get-Av2BranchMode $label
    if($r.base -ne $base -or $r.origin -ne $mode -or $r.margin -ne 7 -or $r.scout -or
       (Get-Av2RequiredPeer $label) -ne "$base-margin7"){throw 'Bad origin selector'}
    foreach($case in 'ok','off','wrong','over','negative','float','error','tag','small','large','align','source',
                     'absent','audit','skipped','none','combined'){
        $v=@{mode=$mode;hits=3;large=1;pixels=4352;errors=0;checked=3*($mode-1);skipped_pixels=4352*(2-$mode)}
        $p=@{mode=71;margin_gpu=@{mode=7};tip_moments=@{mode=1;frames=1};origin_gpu=$v}
        $expected=$mode
        switch($case){
            off {$expected=0}
            wrong {$v.mode=3}
            over {$v.large=4}
            negative {$v.large=-1}
            float {$v.hits=3.0}
            error {$v.errors=1}
            tag {$p.margin_gpu.mode=1}
            small {$v.pixels=4096}
            large {$v.pixels=70016}
            align {$v.pixels++}
            source {$p.tip_moments.frames=0}
            absent {$v.Remove('hits')}
            audit {$v.checked++}
            skipped {$v.skipped_pixels++}
            none {$v.hits=$v.pixels=$v.large=$v.checked=$v.skipped_pixels=0}
            combined {$p.scout_gpu=@{mode=1}}
        }
        try{Assert-Av2Origin $p $expected}catch{if($case -eq 'ok'){throw};$bad++;continue}
        if($case -ne 'ok'){throw "Accepted case $case"}
    }
}
"TIP center reuse passed, rejected $bad invalid profiles"
