#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/av2_seed.ps1"
$base='dual-flujo-rank17-contest5-angle1-key3-stop13-warp0'
Assert-Av2Seed @{} 0 -Spatial
foreach($label in "$base-root37","$base-root00","$base-root07","$base-margin9","$base-phase12","$base-root1-origin1","$base-margin7-root2","other-root1"){
    try{Get-Av2BranchMode $label|Out-Null}catch{continue}
    throw "Accepted $label"
}
$bad=0
foreach($mode in 1..36){
    $label="$base-root$mode"
    $sel=Get-Av2BranchMode $label
    $peer=Get-Av2RequiredPeer $label
    if($sel.base -ne $base -or $sel.root -ne $mode -or $sel.margin -ne 7 -or $sel.ray -or
       ($mode%2 -eq 0 -and $peer -ne "$base-margin7") -or ($mode%2 -and $peer)){throw 'Bad root selector'}
    foreach($case in 'ok','disabled','wrong','cpu','area','base','errors','peer','frames','checked','fan','margin','policy','stop','negative','leaves','tried','badUp','badDown','coverage','fractional','pair','mixed','negativePair','extraPair'){
        $p=New-SeedTrace $mode
        $s=$p.root_gpu=$p.seed_gpu
        $p.Remove('seed_gpu')
        $p.stop_gpu=@{mode=13}
        $p.fan_gpu=@{mode=5}
        $p.margin_gpu=@{mode=7}
        $s.layers[0],$s.layers[2]=$s.layers[2],$s.layers[0]
        $l=$s.layers[0]
        if($mode -ge 19){
            foreach($item in $s.layers){$item.leaves64x32=0;$item.leaves32x64=0}
            $l.leaves32=0
            if($mode -ge 27){
                $l.leaves32=4
                $s.layers[4]=$l.Clone()
                $s.layers[4].leaves32=0
                $s.layers[4].leaves64x32=2
            }elseif($mode -ge 25){$l.leaves64x32=2}
            else{$l.leaves32x64=2}
        }elseif($mode -ge 13){
            foreach($item in $s.layers){$item.expand64=0;$item.shrink64=0}
            $l.expand64=[int]($mode -notin 15,16)
            $l.shrink64=[int]($mode -ge 15)
        }
        $policy=$mode
        switch($case){
            disabled {$policy=0}
            wrong {$s.mode++}
            cpu {$p.pd0.calls=0}
            area {$l.cells++}
            base {$s.layers[0],$s.layers[2]=$s.layers[2],$s.layers[0]}
            errors {$s.errors=1}
            peer {$p.ray_gpu=@{mode=1}}
            frames {$s.frames++}
            checked {$s.checked++}
            fan {$p.fan_gpu.mode=6}
            margin {$p.margin_gpu.mode=8}
            policy {$p.seed_gpu=@{mode=1}}
            stop {$p.stop_gpu.mode=9}
            negative {$l.matches=-1}
            leaves {$l.leaves64++}
            tried {$l.tried=0}
            badUp {$l.expand64=1-[int]$l.expand64}
            badDown {$l.shrink64=1-[int]$l.shrink64}
            pair {$l.leaves32x64=1;$l.leaves64x32=1}
            mixed {$l.leaves32x64=1.25}
            negativePair {$l.leaves64x32=-2}
            extraPair {$l.leaves64x32=4}
            coverage {$l.expand64=2}
            fractional {$l.shrink64=0.75}
        }
        if($case -eq 'ok' -and $mode -ge 25){
            $check=$p|ConvertTo-Json -Depth 10|ConvertFrom-Json
            $which=if($mode -ge 27){4}else{0}
            $check.root_gpu.layers[$which].leaves64x32=0
            $check.root_gpu.layers[$which].leaves32x64=2
            $rejected=$false
            try{Assert-Av2Seed $check $mode -Spatial}catch{$rejected=$true}
            if(!$rejected){throw 'Accepted a vertical pair'}
            $bad++
            if($mode -ge 27){
                $check=$p|ConvertTo-Json -Depth 10|ConvertFrom-Json
                $check.root_gpu.layers[0].leaves32=0
                $check.root_gpu.layers[0].leaves64x32=2
                $rejected=$false
                try{Assert-Av2Seed $check $mode -Spatial}catch{$rejected=$true}
                if(!$rejected){throw 'Accepted a base-layer pair'}
                $bad++
            }
        }
        try{Assert-Av2Seed $p $policy -Spatial}catch{
            if($case -eq 'ok'){throw}
            $bad++
            continue
        }
        if($case -ne 'ok'){throw "Accepted root $mode $case"}
    }
}
"Root profiles OK, rejected $bad invalid cases"
