#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
function New-FinalTrace([int]$Mode){
    $audit=[int](!($Mode%2))
    @{key_angle_gpu=@{mode=3};stop_gpu=@{mode=9;frames=15;quadrants=122400}
      final_gpu=@{mode=$Mode;frames=15;quadrants=122400;checked=122400*$audit;errors=0
        layers=@(1..8|ForEach-Object {
            $layer=@{eligible=7;votes=4;changed=$audit;worker_ms=2.01*$audit}
            if($Mode -gt 4){$layer.node_pixels=4096}else{$layer.removed=9}
            $layer
        })}}
}
Assert-Av2Final @{} 0
Assert-Av2LoopInputs @('case-stop9','case-stop9-final4','case-stop9-final3','case-stop9-final3-direct1') '' '' ''
foreach($label in 'case-stop9-final2','case-stop9-final4','case-stop9-final6','case-stop9-final8','case-stop9-final3-direct1','case-stop9-final7-direct1'){
    try{Assert-Av2LoopInputs @($label) '' '' ''}catch{continue}
    throw "No peer for $label"
}
$count=0
foreach($mode in 1..8){
    Assert-Av2Final (New-FinalTrace $mode) $mode
    foreach($case in 'disabled','wrong','noKey','noStop','missing','empty','frames','quadrants','checked','bad',
                     'layers','negative','missingMs','ms','active','inactive','votes','removed','tooMany','changed','type','units','fraction'){
        $p=New-FinalTrace $mode
        $f=$p.final_gpu
        $l=$f.layers[0]
        $expect=$mode
        switch($case){
            disabled {$expect=0}
            wrong {$f.mode++}
            noKey {$p.key_angle_gpu.mode=1}
            noStop {$p.stop_gpu.mode=7}
            missing {$p.Remove('final_gpu')}
            empty {foreach($i in $f.layers){$i.votes=$i.removed=$i.changed=$i.worker_ms=0}}
            frames {$f.frames--}
            quadrants {$f.quadrants++}
            checked {$f.checked++}
            bad {$f.errors++}
            layers {$f.layers=$f.layers[0..6]}
            negative {$l.changed=-1}
            missingMs {$l.Remove('worker_ms')}
            ms {$l.worker_ms=[double]::NaN}
            active {if($mode%2){$l.changed=1}else{$l.worker_ms=0}}
            inactive {$l.votes=$l.changed=0;$l.worker_ms=1;if($mode -gt 4){$l.node_pixels=0}else{$l.removed=0}}
            votes {$l.votes=8}
            removed {if($mode -gt 4){$l.node_pixels=768}else{$l.removed=3}}
            tooMany {if($mode -gt 4){$l.node_pixels=65792}else{$l.removed=2049}}
            units {if($mode -gt 4){$l.removed=4}else{$l.node_pixels=4096}}
            fraction {if($mode -gt 4){$l.node_pixels=4097}else{$l.removed=4.1}}
            changed {$l.changed=5}
            type {$l.eligible='7'}
        }
        try{Assert-Av2Final $p $expect}catch{$count++;continue}
        throw "Accepted invalid final refinement $case/$mode"
    }
}
"Rejected $count inconsistent final refinement profiles"
