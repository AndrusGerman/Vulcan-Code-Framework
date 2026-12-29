#requires -Version 7.0
# Only compare disjoint md_encode_block intervals. These are aggregate
# worker times and exclude the rest of SVT, not percentages of wall time.
param(
    [Parameter(Mandatory)][string]$Profile,
    [ValidateSet('pd0','pd1')][string]$Pass='pd1',
    [ValidateSet('inter_picture','intra_picture')][string]$Picture='inter_picture',
    [switch]$ByArea,
    [switch]$Compound
)
$ErrorActionPreference='Stop'
$j=Get-Content -Raw -LiteralPath $Profile|ConvertFrom-Json
if(!$j.decisions -or $j.failures -or $j.mismatches){throw 'Invalid profile or VKCF_AV2_DETAIL=1 missing'}
Set-StrictMode -Version Latest
$groups=$j.decisions.$Pass.$Picture
$areas='le_8x8','le_16x16','le_32x32','le_64x64','larger'
$phases='setup_mv_ms','shortlist_ms','refine_ms','final_rd_ms','winner_ms'
$rows=foreach($size in $areas){
    $g=$groups.$size
    if($g.blocks -lt 0 -or $g.generated -lt 0 -or $g.finalists -lt 0){throw 'Invalid block counts'}
    foreach($phase in $phases){
        $ms=$g.$phase
        if($null -eq $ms -or $ms -lt 0 -or ![double]::IsFinite($ms)){throw 'Invalid phase duration'}
        if(!$g.blocks){if($ms){throw 'Time without blocks'};continue}
        [pscustomobject]@{phase=$phase;area=$size;blocks=$g.blocks;ms=$ms}
    }
}
$total=($rows|Measure-Object ms -Sum).Sum
if(!$total){throw 'Empty measurement for selected picture type'}
if($Compound){
    if($ByArea){throw 'Compound motion categories are aggregated over all areas'}
    $parts=$j.compound_motion.$Pass.$Picture
    $target=$j.shortlist.$Pass.$Picture.inter_compound
    $names='skip','refinemv','other_motion','deferred_opfl','fractional','integer'
    foreach($field in 'tested','pruned','pixels','decision_ms','prediction_ms','distortion_ms','pruned_ms'){
        $sum=0
        foreach($name in $names){
            $v=$parts.$name.$field
            if($null -eq $v -or $v -lt 0 -or ![double]::IsFinite($v)){throw "Invalid $name $field"}
            $sum+=$v
        }
        if([math]::Abs($sum-$target.$field) -gt 0.001){throw "Compound total mismatch for $field"}
    }
    if(!$target.tested){throw 'No compound motion in the selected pass'}
    if($parts.rank_proposed.tested){$names+='rank_proposed'}
    foreach($name in $names){
        $part=$parts.$name
        if($part.pruned -gt $part.tested -or $part.tested -gt $target.tested){throw "Invalid count for $name"}
        $ms=$part.prediction_ms+$part.distortion_ms+$part.decision_ms
        [pscustomobject]@{
            category=$name;subset=($name -eq 'rank_proposed');tested=$part.tested;rejected=$part.pruned
            predictionMs=[math]::Round($part.prediction_ms,2);workerMs=[math]::Round($ms,2)
            percentOfMeasured=[math]::Round(100*$ms/$total,3)
        }
    }
    return
}
$keys=if($ByArea){'phase','area'}else{'phase'}
$summary=foreach($group in ($rows|Group-Object -Property $keys)){
    $ms=($group.Group|Measure-Object ms -Sum).Sum
    $blocks=($group.Group|Measure-Object blocks -Sum).Sum
    [pscustomobject]@{
        pass=$Pass;picture=$Picture;stage=$group.Group[0].phase.Replace('_ms','')
        area=if($ByArea){$group.Group[0].area}else{'all'}
        blocks=$blocks;workerMs=[Math]::Round($ms,2);percentOfMeasured=[Math]::Round(100*$ms/$total,2)
        usPerBlock=[Math]::Round(1000*$ms/$blocks,3)
    }
}
$summary|Sort-Object workerMs -Descending
