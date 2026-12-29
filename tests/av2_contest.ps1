#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
$profile=@{open_me=@{frames=7}}
Assert-Av2Contest $profile 0
$profile.contest_gpu=$data=@{mode=6;frames=7;tiles=84;checked=336;errors=0;bins=@(
    @{blocks=44;generated=52;ms=2.3;intra=6}
    @{blocks=18;generated=29;ms=0.7;intra=2}
    @{blocks=1;generated=5;ms=0.2;intra=0}
)}
Assert-Av2Contest $profile 6
function Assert-InvalidContestValue($target,$key,$bad){
    $old=$target[$key]
    $target[$key]=$bad
    try{Assert-Av2Contest $profile $data.mode}catch{return}finally{$target[$key]=$old}
    throw "Invalid $key was accepted"
}
foreach($key in 'checked','frames','tiles','errors'){Assert-InvalidContestValue $data $key 1}
foreach($key in 'blocks','generated','ms','intra'){Assert-InvalidContestValue $data.bins[0] $key $null}
Assert-InvalidContestValue $data.bins[1] intra 19
Assert-InvalidContestValue $data.bins[1] generated 17
Assert-InvalidContestValue $data.bins[1] ms ([double]::NaN)
$data.checked=0
foreach($b in $data.bins){$b.ms=0;$b.intra=0}
foreach($mode in 5,3,1){
    $data.mode=$mode
    Assert-Av2Contest $profile $mode
    $idx=(5-$mode)/2
    Assert-InvalidContestValue $data.bins[$idx] intra 1
    if($idx -gt 0){Assert-InvalidContestValue $data.bins[0] generated 1}
    $data.bins[$idx].blocks=$data.bins[$idx].generated=0
}
Assert-InvalidContestValue $data mode 1
'Contest profiles validated'
