#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
function New-KeyTrace([int]$mode){
    $audit=$mode%2 -eq 0
    $r=@{mode=$mode;frames=1;quadrants=8160;checked=8160*[int]$audit;errors=0
        upload_bytes=8294400;readback_bytes=8160;host_ms=3.0
        blocks=9;trials=320;excluded=123;wins=2;rejected=0;misses=0;excluded_worker_ms=0.0}
    if($audit){$r.rejected=121;$r.misses=1;$r.excluded_worker_ms=0.2}
    @{angle_gpu=@{mode=1};key_angle_gpu=$r;open_me=@{frames=23};queue_timing=@{open_me=@{samples=24}}}
}
Assert-Av2KeyAngle @{} 0
$count=0
foreach($mode in 1..4){
    Assert-Av2KeyAngle (New-KeyTrace $mode) $mode
    foreach($case in 'mode','coverage','check','errors','map','host','upload','readback','timing',
                     'overlap','unused','trials','holes','disable','odd','timeCount'){
        $p=New-KeyTrace $mode
        $a=$p.key_angle_gpu
        $policy=$mode
        switch($case){
            mode {$a.mode++}
            coverage {$a.quadrants-=1}
            check {$a.checked++}
            errors {$a.errors++}
            map {$p.angle_gpu.mode=0}
            host {$a.host_ms=[double]::NaN}
            upload {$a.upload_bytes=100}
            readback {$a.readback_bytes++}
            timing {$a.excluded_worker_ms=-1}
            overlap {$a.rejected=$a.excluded;$a.misses=1}
            unused {$a.excluded=0}
            trials {$a.trials=100000}
            holes {$a.Remove('wins')}
            disable {$policy=0}
            timeCount {$p.queue_timing.open_me.samples=23}
            odd {if($mode%2){$a.rejected=1}else{$a.misses=3}}
        }
        $caught=$false
        try{Assert-Av2KeyAngle $p $policy}catch{$caught=$true}
        if(!$caught){throw "Accepted invalid key trace for $mode/$case"}
        ++$count
    }
}
"Rejected $count inconsistent key angle histories"
