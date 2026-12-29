#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
function New-QuotaReport([int]$Mode){
    $a=[int]($Mode%2 -eq 0)
    $b=@(foreach($i in 0..2){
        @{considered=10;votes=4;remaining_pixels=512;better=2*$a;winners=$a;inclusive_worker_ms=1.25*$a
          after=@(if($i -eq 2){1,2,1}else{4,0,0})}
    })
    @{mode=71;stop_gpu=@{mode=13;cache_override=0};key_angle_gpu=@{mode=3};angle_gpu=@{mode=1}
      open_me=@{frames=10};contest_gpu=@{tiles=160}
      split_quota=@{mode=$Mode;frames=10;tiles=160;errors=0;checked=160*$a;shapes=$b}}
}
Assert-Av2Quota @{} 0
$base='dual-flujo-rank17-contest5-angle1-key3-stop13-warp0'
foreach($label in 'fan','intra','quota'){
    foreach($i in 1..6){
        $r=Get-Av2BranchMode "$base-$label$i"
        if($r.base -ne $base -or $r[$label] -ne $i -or $r.fan+$r.quota+$r.intra -ne $i){throw 'Wrong selector'}
    }
}
foreach($name in "$base-fan1-quota5","$base-intra1-fan1","$base-quota7","test-quota2"){
    try{Get-Av2BranchMode $name|Out-Null}catch{continue}
    throw "Unsupported selector $name"
}
$count=0
foreach($mode in 1..6){
    Assert-Av2Quota (New-QuotaReport $mode) $mode
    $peer=Get-Av2RequiredPeer "$base-quota$mode"
    if(($mode%2 -eq 0 -and $peer -ne $base) -or ($mode%2 -eq 1 -and $peer)){throw 'Incorrect control'}
    foreach($case in 'off','policy','tiles','verified','errors','noMap','empty','noWork','tooMany',
                     'invalidWinner','noBetter','underflow','area','size','timing','early','count','cross','badKey','trace'){
        $p=New-QuotaReport $mode
        $q=$p.split_quota
        $s=$q.shapes[0]
        $expected=$mode
        switch($case){
            off {$expected=0}
            policy {$q.mode=7}
            tiles {$q.tiles++}
            verified {$q.checked++}
            errors {$q.errors++}
            noMap {$q.frames=0}
            empty {$q.shapes=@()}
            noWork {foreach($item in $q.shapes){$item.votes=$item.better=$item.winners=$item.remaining_pixels=$item.inclusive_worker_ms=0;$item.after=@(0,0,0)}}
            tooMany {$s.considered=2}
            invalidWinner {$s.winners=3}
            noBetter {$s.better=5}
            underflow {$s.remaining_pixels=-1}
            area {$s.remaining_pixels=12}
            size {$s.remaining_pixels=99000}
            timing {$s.inclusive_worker_ms=if($mode%2){1}else{[double]::NaN}}
            early {$s.after=@(2,2,0)}
            count {$s.after=@(3,0,0)}
            cross {$p.fan_gpu=@{mode=1}}
            badKey {$p.key_angle_gpu.mode=1}
            trace {$s.Remove('winners')}
        }
        try{Assert-Av2Quota $p $expected}catch{$count++;continue}
        throw "Accepted $case $mode"
    }
}
"AV2 split quota OK, $count invalid profiles rejected"
