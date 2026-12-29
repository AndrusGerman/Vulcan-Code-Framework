#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
$count=0
foreach($mode in 1,2,3,4){
    $r=@{mode=$mode;frames=2;tiles=96;queries=30;aligned=20;pairs=10;matches=8;reversed=2;avoided=8*($mode%2);errors=0}
    if($mode -ge 3){$r+=@{early_tiles=40;probes=61;centres=20;forced=2;windows_avoided=40*($mode%2)}}
    $p=@{tip_moments=@{frames=2};refinemv_gpu=$r}
    Assert-Av2Rmv $p $mode
    foreach($field in @($r.Keys)){
        foreach($value in $null,-1,1.25){
            $invalid=$r.Clone()
            $invalid[$field]=$value
            $p.refinemv_gpu=$invalid
            $caught=$false
            try {Assert-Av2Rmv $p $mode} catch {$caught=$true}
            if(!$caught){throw "Accepted inconsistent $field"}
            $count++
        }
    }
    $mutations=@{frames=1;tiles=1;queries=19;aligned=9;pairs=7;matches=0;reversed=9;avoided=4;errors=1}
    if($mode -ge 3){$mutations+=@{early_tiles=97;probes=20;centres=0;forced=45;windows_avoided=3}}
    foreach($field in $mutations.Keys){
        $invalid=$r.Clone()
        $invalid[$field]=$mutations[$field]
        $p.refinemv_gpu=$invalid
        $caught=$false
        try {Assert-Av2Rmv $p $mode} catch {$caught=$true}
        if(!$caught){throw "Accepted inconsistent $field"}
        $count++
    }
}
"Rejected $count inconsistent refinement profiles"
