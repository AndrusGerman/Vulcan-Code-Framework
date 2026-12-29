#requires -Version 7.0
# Reconcile the detailed fast loop without counting the same candidate twice.
# All durations are cumulative worker milliseconds, including rejected work.
param([Parameter(Mandatory)][string]$Profile)
$ErrorActionPreference='Stop'
$p=Get-Content -LiteralPath $Profile -Raw|ConvertFrom-Json
if($p.failures -ne 0 -or $p.mismatches -ne 0 -or !$p.pd1.calls -or !$p.decisions.pd1.inter_picture){
    throw 'Expected a successful detailed AV2 profile'
}
function Read-FastBucket($Item,[string]$Name){
    foreach($field in 'tested','pruned','pixels'){
        $v=$Item.$field
        if(($v -isnot [int] -and $v -isnot [long]) -or $v -lt 0){throw "Bad $field in $Name"}
    }
    foreach($field in 'prediction_ms','distortion_ms','decision_ms','pruned_ms'){
        $v=$Item.$field
        if($v -isnot [ValueType] -or $v -is [bool] -or ![double]::IsFinite($v) -or $v -lt 0){throw "Bad $field in $Name"}
    }
    $total=$Item.prediction_ms+$Item.distortion_ms+$Item.decision_ms
    if($Item.pruned -gt $Item.tested -or $Item.pruned_ms -gt $total+0.001 -or
       (!$Item.tested -and ($total -or $Item.pixels))){throw "Impossible work for $Name"}
    [pscustomobject]@{family=$Name;tested=$Item.tested;pixels=$Item.pixels;pruned=$Item.pruned
        predictionMs=$Item.prediction_ms;distortionMs=$Item.distortion_ms;decisionMs=$Item.decision_ms
        workerMs=$total;prunedWorkerMs=$Item.pruned_ms}
}
function Assert-FastSum($Items,$Parent,[string]$Name){
    foreach($field in 'tested','pixels','pruned','predictionMs','distortionMs','decisionMs','prunedWorkerMs'){
        $measured=($Items|Measure-Object $field -Sum).Sum
        $tolerance=if($field -like '*Ms'){0.003}else{0}
        if([Math]::Abs($measured-$Parent.$field) -gt $tolerance){throw "Mismatched $Name/$field"}
    }
}
$base=$p.shortlist.pd1.inter_picture
$rows=@()
foreach($name in 'intra_directional','intra_other','intra_mrl','intrabc'){
    $rows+=Read-FastBucket $base.$name $name
}
foreach($type in 'single','compound'){
    $parent=Read-FastBucket $base.("inter_$type") $type
    $groups=@()
    foreach($entry in $p.("${type}_motion").pd1.inter_picture.PSObject.Properties){
        if($entry.Name -in 'anchor_match','within_one','rank_proposed'){continue}
        $row=Read-FastBucket $entry.Value "$type.$($entry.Name)"
        $groups+=$row
        if($row.family -eq 'single.warped_or_other' -and $p.warp_motion){
            $parts=@(foreach($sub in $p.warp_motion.pd1.inter_picture.PSObject.Properties){
                Read-FastBucket $sub.Value "warp.$($sub.Name)"
            })
            Assert-FastSum $parts $row 'warp'
            $rows+=$parts
        }else{$rows+=$row}
    }
    Assert-FastSum $groups $parent $type
}
$stages=[ordered]@{}
$parts=$p.decisions.pd1.inter_picture.PSObject.Properties.Value
foreach($field in 'setup_mv_ms','shortlist_ms','refine_ms','final_rd_ms','winner_ms'){
    foreach($part in $parts){
        $v=$part.$field
        if($v -isnot [ValueType] -or $v -is [bool] -or ![double]::IsFinite($v) -or $v -lt 0){throw "Bad stage $field"}
    }
    $stages[$field]=($parts|Measure-Object $field -Sum).Sum
}
$total=($rows|Measure-Object workerMs -Sum).Sum
if(!$total -or $total -gt $stages.shortlist_ms+0.01){throw 'Shortlist coverage mismatch'}
[pscustomobject]@{
    stages=$stages;tested=($rows|Measure-Object tested -Sum).Sum;pruned=($rows|Measure-Object pruned -Sum).Sum
    fastWorkerMs=$total;prunedWorkerMs=($rows|Measure-Object prunedWorkerMs -Sum).Sum
    families=@($rows|Where-Object tested|Sort-Object prunedWorkerMs -Descending)
}
