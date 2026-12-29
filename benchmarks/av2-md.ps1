#requires -Version 7.0
# Only compare disjoint md_encode_block intervals. These are aggregate
# worker times and exclude the rest of SVT, not percentages of wall time.
param(
    [Parameter(Mandatory)][string]$Profile,
    [ValidateSet('pd0','pd1')][string]$Pass='pd1',
    [ValidateSet('inter_picture','intra_picture')][string]$Picture='inter_picture',
    [switch]$ByArea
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
