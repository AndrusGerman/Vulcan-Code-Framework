param(
    [Parameter(Mandatory)][string]$Profile,
    [ValidateSet('pd0','pd1')][string]$Pass='pd1'
)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$j=Get-Content -LiteralPath $Profile -Raw | ConvertFrom-Json
if('single_motion' -notin $j.PSObject.Properties.Name){throw 'Se necesita VKCF_AV2_DETAIL=1 y --perfil con la versión 2.36 o posterior'}
$rows=foreach($picture in 'inter_picture','intra_picture'){
    $table=$j.single_motion.$Pass.$picture
    $parent=$j.shortlist.$Pass.$picture.inter_single
    $names=@('tools','other_ref','unaligned','zero','integer','half_axis','half_diag','quarter','eighth')
    if('tip' -in $table.PSObject.Properties.Name){
        $names+=@('tip','bawp','interintra','warped_or_other','refinemv','skip','other_mode','filter_search')
    }
    $subsets=@('anchor_match','within_one')
    foreach($column in 'tested','pruned','pixels','prediction_ms','distortion_ms','decision_ms','pruned_ms'){
        $total=0
        foreach($key in $names){$total+=$table.$key.$column}
        $epsilon=if($column.EndsWith('_ms')){0.001}else{0}
        if([math]::Abs($total-$parent.$column) -gt $epsilon){throw "Desglose incompleto de $column en $picture"}
        $moving=$table.integer.$column+$table.half_axis.$column+$table.half_diag.$column+$table.quarter.$column+$table.eighth.$column
        foreach($key in $subsets){
            if($table.$key.$column -gt $moving+$epsilon){throw "Subconjunto inválido de $column en $key"}
        }
    }
    if(!$parent.tested){continue}
    foreach($key in ($names+$subsets)){
        $item=$table.$key
        if($item.tested -lt 0 -or $item.pruned -lt 0 -or $item.pruned -gt $item.tested -or
           $item.pixels -lt $item.tested -or $item.prediction_ms -lt 0 -or $item.distortion_ms -lt 0 -or
           $item.decision_ms -lt 0 -or $item.pruned_ms -lt 0 -or
           $item.pruned_ms -gt $item.prediction_ms+$item.distortion_ms+$item.decision_ms+0.001){
            throw "Perfil inválido en $key"
        }
        [pscustomobject]@{
            pass=$Pass
            frame=$picture.Split('_')[0]
            subset=($key -in $subsets)
            motion=$key
            tested=$item.tested
            pruned=$item.pruned
            pixels=$item.pixels
            pred_pct=[math]::Round(100.0*$item.prediction_ms/[math]::Max(0.000001,[double]$parent.prediction_ms),2)
            pred_ms=[math]::Round($item.prediction_ms,2)
            error_ms=[math]::Round($item.distortion_ms,2)
            pruned_ms=[math]::Round($item.pruned_ms,2)
        }
    }
}
$rows|Sort-Object -Property subset,@{Expression='pred_ms';Descending=$true}
