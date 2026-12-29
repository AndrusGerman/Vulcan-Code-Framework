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
$phases=$null
if($null -ne $p.pd1_phases){
    $phases=[ordered]@{}
    $calls=@{}
    $durations=@{}
    foreach($family in 'setup','intra','inter_empty','inter_residual'){
        $keys=if($family -eq 'setup'){'initial','mv_table','prepare_search','me_refine','prune_subpel','pme','configure'}
              else{'prediction','prepare_tx','luma_or_intra','chroma','finish'}
        $totals=[ordered]@{calls=0L;pixels=0L}
        foreach($field in $keys){$totals[$field]=0.0}
        foreach($area in 'le_8x8','le_16x16','le_32x32','le_64x64','larger'){
            $entry=$p.pd1_phases.$family.$area
            $ref=$p.decisions.pd1.inter_picture.$area
            foreach($field in 'calls','pixels'){
                $x=$entry.$field
                if(($x -isnot [int] -and $x -isnot [long]) -or $x -lt 0){throw "Invalid $family/$area/$field"}
                $totals[$field]+=$x
            }
            $elapsed=0.0
            foreach($field in $keys){
                $x=$entry.worker_ms.$field
                if($x -isnot [ValueType] -or $x -is [bool] -or ![double]::IsFinite($x) -or $x -lt 0){
                    throw "Invalid PD1 phase time $family/$area/$field"
                }
                $elapsed+=$x
                $totals[$field]+=$x
            }
            if($entry.pixels -lt $entry.calls -or (!$entry.calls -and ($entry.pixels -or $elapsed))){
                throw "Unaccounted PD1 work $family/$area"
            }
            if($family -eq 'setup'){
                if($entry.calls -ne $ref.blocks -or [Math]::Abs($elapsed-$ref.setup_mv_ms) -gt 0.01){
                    throw "Unbalanced setup $area"
                }
            }else{
                $calls[$area]+=$entry.calls
                $durations[$area]+=$elapsed
                if($calls[$area] -gt $ref.finalists -or $durations[$area] -gt $ref.final_rd_ms+0.01){
                    throw "Overlapping final phases $area"
                }
            }
        }
        $phases[$family]=[pscustomobject]$totals
    }
    if(!$phases.setup.calls -or !($phases.intra.calls+$phases.inter_empty.calls+$phases.inter_residual.calls)){
        throw 'Empty PD1 phases'
    }
}
$search=$null
if($null -ne $p.pd1_search){
    if(!$phases){throw 'Missing search parent'}
    $search=[ordered]@{}
    $parents=[ordered]@{me_integer='me_refine';me_center='me_refine';me_subpel='me_refine'
        me_after_pruning='prune_subpel';pme_integer='pme';pme_subpel='pme'}
    $accounted=@{}
    foreach($name in $parents.Keys){
        $totals=[ordered]@{calls=0L;changed=0L;pixels=0L;worker_ms=0.0;unchanged_ms=0.0}
        foreach($area in 'le_8x8','le_16x16','le_32x32','le_64x64','larger'){
            $rec=$p.pd1_search.$name.$area
            foreach($key in 'calls','pixels','changed'){
                $v=$rec.$key
                if(($v -isnot [int] -and $v -isnot [long]) -or $v -lt 0){throw "Invalid $name/$area/$key"}
                $totals[$key]+=$v
            }
            foreach($key in 'worker_ms','unchanged_ms'){
                $v=$rec.$key
                if($v -isnot [ValueType] -or $v -is [bool] -or ![double]::IsFinite($v) -or $v -lt 0){
                    throw "Invalid search time $name/$area/$key"
                }
                $totals[$key]+=$v
            }
            if($rec.changed -gt $rec.calls -or $rec.pixels -lt $rec.calls -or
               (!$rec.calls -and ($rec.pixels -or $rec.worker_ms)) -or $rec.unchanged_ms -gt $rec.worker_ms -or
               (!$rec.changed -and $rec.unchanged_ms -ne $rec.worker_ms) -or
               ($rec.calls -eq $rec.changed -and $rec.unchanged_ms)){
                throw "Inconsistent search $name/$area"
            }
            $parent=$parents[$name]
            $accounted["$parent/$area"]+=$rec.worker_ms
            if($accounted["$parent/$area"] -gt $p.pd1_phases.setup.$area.worker_ms.$parent+0.001){
                throw "Overlapping searches $parent/$area"
            }
        }
        $search[$name]=[pscustomobject]$totals
    }
}
[pscustomobject]@{
    search=$search;phases=$phases;stages=$stages;tested=($rows|Measure-Object tested -Sum).Sum;pruned=($rows|Measure-Object pruned -Sum).Sum
    fastWorkerMs=$total;prunedWorkerMs=($rows|Measure-Object prunedWorkerMs -Sum).Sum
    families=@($rows|Where-Object tested|Sort-Object prunedWorkerMs -Descending)
}
