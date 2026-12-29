#requires -Version 7.0
# Summarize disjoint proposals. A winner belongs to the current block,
# which may still lose to a different partition in the enclosing tree.
param([Parameter(Mandatory)][string]$Profile,[switch]$ByLayer)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/av2-review.ps1"
$p=Get-Content -LiteralPath $Profile -Raw|ConvertFrom-Json
$m=[int]$p.rank_gpu.mode
if(!$m -or $p.failures -or $p.mismatches){throw 'Missing or invalid AV2 reference rank trace'}
Assert-Av2Rank $p $m
$audit=$m%2 -eq 0
$groups=if($m -ge 17){'warpmv_class','warp_class','warpmv_previous','warp_previous'}
        elseif($m -ge 13){'warpmv_same','warp_same','warpmv_other','warp_other'}
        elseif($m -ge 9){'matched','distant','refinemv_matched','refinemv_distant'}
        else{'single','non_translation','mixed_pair','weak_pair'}
$rows=foreach($i in 0..7){
    $layer=$p.rank_gpu.layers[$i]
    foreach($k in 0..3){
        [pscustomobject]@{layer=$i;kind=$groups[$k];proposed=$layer.trials[$k]
            rejected=$layer.rejected[$k];won=$layer.winners[$k]}
    }
}
$fields=if($ByLayer){'kind','layer'}else{'kind'}
foreach($set in ($rows|Group-Object -Property $fields)){
    $n=($set.Group|Measure-Object proposed -Sum).Sum
    if(!$n){continue}
    $won=($set.Group|Measure-Object won -Sum).Sum
    [pscustomobject]@{
        mode=$m
        layer=if($ByLayer){$set.Group[0].layer}else{'all'}
        kind=$set.Group[0].kind
        proposed=$n
        skipped=if(!$audit){$n}else{0}
        rejected=if($audit){($set.Group|Measure-Object rejected -Sum).Sum}
        won=if($audit){$won}
        winPercent=if($audit){[math]::Round(100*$won/$n,3)}
    }
}
