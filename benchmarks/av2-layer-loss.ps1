#requires -Version 7.0
# Join display-order quality to coding-order rate control only if both
# profiles contain exactly the same set of pictures and consecutive POCs.
param(
    [Parameter(Mandatory)][string]$Directory,
    [Parameter(Mandatory)][ValidatePattern('^[a-z0-9-]+$')][string]$Mode,
    [ValidateRange(0,1000)][int]$Round=0,
    [switch]$ByMotion
)
$ErrorActionPreference='Stop'
$root=(Resolve-Path -LiteralPath $Directory).Path
$rates=@(& "$PSScriptRoot/av2-layers.ps1" -Cpu "$root/$Round-cpu.json" -Gpu "$root/$Round-$Mode.json" -Pictures)
$quality=@(& "$PSScriptRoot/av2-loss.ps1" -Directory $root -Mode $Mode -Round $Round -Frames)
if(!$rates.Count -or $rates.Count -ne $quality.Count){throw 'Different picture counts'}
if($ByMotion){
    . "$PSScriptRoot/av2-review.ps1"
    $p=Get-Content -LiteralPath "$root/$Round-$Mode.json" -Raw|ConvertFrom-Json
    if($p.budget_gpu.mode -lt 7){throw 'This profile lacks motion statistics'}
    Assert-Av2LayerBudget $p $p.budget_gpu.mode
    $motion=@{}
    foreach($a in $p.rate_trace.allocation){$motion[[string]$a.poc]=$a}
}
$samples=for($i=0;$i -lt $rates.Count;$i++){
    $r=$rates[$i]
    $q=$quality[$i]
    if($null -eq $r.poc -or $r.poc -ne $i -or $q.frame -ne $i){throw "Unaligned presentation order at $i"}
    $sample=[ordered]@{layer=$r.layer;reference=$r.reference;deltaQ=$r.gpuQ-$r.cpuQ;deltaBytes=$r.delta;loss=$q.loss}
    if($ByMotion){
        $a=$motion[[string]$r.poc]
        $sample.pressure=-1
        if($a){
            $busy=($a.word -shr 19) -band 127
            $confidence=($a.word -shr 12) -band 127
            $sample.pressure=[Math]::Min(7,[int]((($busy+1) -shr 1)+[Math]::Floor((100-$confidence)/14)))
        }
        $sample.offset=[int]$a.delta
    }
    [pscustomobject]$sample
}
$keys=if($ByMotion){'pressure','reference'}else{'layer','reference'}
foreach($g in ($samples|Group-Object -Property $keys)){
    $loss=$g.Group|Measure-Object loss -Average -Maximum
    $summary=[ordered]@{}
    if($ByMotion){
        $summary.pressure=$g.Group[0].pressure
        $summary.meanOffset=($g.Group|Measure-Object offset -Average).Average
    }else{$summary.layer=$g.Group[0].layer}
    $summary+=[ordered]@{
        reference=$g.Group[0].reference
        frames=$g.Count
        meanDeltaQ=($g.Group|Measure-Object deltaQ -Average).Average
        deltaBytes=($g.Group|Measure-Object deltaBytes -Sum).Sum
        meanLoss=$loss.Average
        worstLoss=$loss.Maximum
        lostAtLeastOne=@($g.Group|Where-Object loss -ge 1).Count
    }
    [pscustomobject]$summary
}
