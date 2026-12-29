#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
function New-AngleTrace([int]$mode){
    $audit=($mode%2 -eq 0)
    $layers=foreach($i in 0..7){
        @{blocks=0;trials=0;rejected=0;wins=0;misses=0;excluded=0;excluded_worker_ms=0.0}
    }
    $l=$layers[0]
    $l.blocks=2;$l.trials=45;$l.excluded=20;$l.wins=1
    if($audit){$l.rejected=19;$l.misses=1;$l.excluded_worker_ms=0.03}
    @{angle_gpu=@{mode=$mode;frames=3;quadrants=48;checked=48*[int]$audit;errors=0;layers=$layers}
      open_me=@{frames=3}; contest_gpu=@{mode=5;tiles=12}}
}
$count=0
foreach($mode in 1..4){
    Assert-Av2Angle (New-AngleTrace $mode) $mode
    foreach($case in 'mode','coverage','check','vote','noMap','layers','identity','timing','overlap','unused','trials','holes'){
        $p=New-AngleTrace $mode
        $a=$p.angle_gpu
        $l=$a.layers[0]
        switch($case){
            mode {$a.mode++}
            coverage {$a.quadrants++}
            check {$a.checked++}
            vote {$a.errors++}
            noMap {$p.contest_gpu.mode=0}
            layers {$a.layers=$a.layers[0..6]}
            identity {$l.misses=2}
            timing {$l.excluded_worker_ms=[double]::NaN}
            overlap {$l.rejected=20}
            unused {$l.excluded=$l.rejected=$l.misses=0}
            trials {$l.trials=1}
            holes {$l.excluded=$null}
        }
        $caught=$false
        try { Assert-Av2Angle $p $mode } catch {$caught=$true}
        if(!$caught){throw "Accepted inconsistent $case for policy $mode"}
        $count++
    }
}
"Rejected $count inconsistent directional traces"
