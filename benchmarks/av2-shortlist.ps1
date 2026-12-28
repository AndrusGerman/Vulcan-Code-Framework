param([Parameter(Mandatory)][string]$Profile,
      [ValidateSet('pd0','pd1')][string]$Pass='pd1')
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$j=Get-Content -LiteralPath $Profile -Raw | ConvertFrom-Json
if('shortlist' -notin $j.PSObject.Properties.Name){throw 'Vuelve a codificar con VKCF_AV2_DETAIL=1 y --perfil'}
$rows=foreach($picture in 'inter_picture','intra_picture'){
    foreach($name in 'inter_single','inter_compound','intra_directional','intra_other','intra_mrl','intrabc'){
        $r=$j.shortlist.$Pass.$picture.$name
        $total=$r.prediction_ms+$r.distortion_ms+$r.decision_ms
        if($r.tested -lt 0 -or $r.pruned -lt 0 -or $r.pruned -gt $r.tested -or $r.pixels -lt $r.tested -or
           $r.prediction_ms -lt 0 -or $r.distortion_ms -lt 0 -or $r.decision_ms -lt 0 -or
           $r.pruned_ms -lt 0 -or $r.pruned_ms -gt ($total+0.001)){throw "Perfil inválido en $name"}
        if(!$r.tested){continue}
        [pscustomobject]@{
            pass=$Pass
            frame=$picture.Split('_')[0]
            group=$name
            tested=$r.tested
            pruned=$r.pruned
            pruned_pct=[Math]::Round(100.0*$r.pruned/$r.tested,2)
            pixels=$r.pixels
            prediction_ms=[Math]::Round($r.prediction_ms,2)
            distortion_ms=[Math]::Round($r.distortion_ms,2)
            decision_ms=[Math]::Round($r.decision_ms,2)
            total_ms=[Math]::Round($total,2)
            pruned_ms=[Math]::Round($r.pruned_ms,2)
        }
    }
}
$rows|Sort-Object -Property total_ms -Descending
