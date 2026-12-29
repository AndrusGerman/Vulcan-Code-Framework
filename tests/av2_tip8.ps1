#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
$p=@{tip_moments=@{frames=5};tip_rows=@{workers=2}}
Assert-Av2Tip8 $p 0
$r=@{mode=1;frames=4;tiles=100;queries=90;eligible=76;early=38;moving=10;fractional=54
     edges=10;changed=4;errors=0;avoided=76}
$p.tip8_gpu=$r
Assert-Av2Tip8 $p 1
function Assert-Rejected($field,$invalid){
    $old=$r[$field]
    $r[$field]=$invalid
    try{Assert-Av2Tip8 $p 1}catch{return}finally{$r[$field]=$old}
    throw "Accepted invalid $field"
}
foreach($key in @($r.Keys)){Assert-Rejected $key $null}
foreach($entry in @{mode=2;frames=6;tiles=85;queries=84;edges=-1;errors=1;moving=39;fractional=77;avoided=75;early=12.25}.GetEnumerator()){
    Assert-Rejected $entry.Key $entry.Value
}
$r.mode=2
$r.avoided=0
Assert-Av2Tip8 $p 2
'TIP8 validation passed'
