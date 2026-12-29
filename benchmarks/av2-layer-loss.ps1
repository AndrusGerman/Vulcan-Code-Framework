#requires -Version 7.0
# Join display-order quality to coding-order rate control only if both
# profiles contain exactly the same set of pictures and consecutive POCs.
param(
    [Parameter(Mandatory)][string]$Directory,
    [Parameter(Mandatory)][ValidatePattern('^[a-z0-9-]+$')][string]$Mode,
    [ValidateRange(0,1000)][int]$Round=0
)
$ErrorActionPreference='Stop'
$root=(Resolve-Path -LiteralPath $Directory).Path
$rates=@(& "$PSScriptRoot/av2-layers.ps1" -Cpu "$root/$Round-cpu.json" -Gpu "$root/$Round-$Mode.json" -Pictures)
$quality=@(& "$PSScriptRoot/av2-loss.ps1" -Directory $root -Mode $Mode -Round $Round -Frames)
if(!$rates.Count -or $rates.Count -ne $quality.Count){throw 'Different picture counts'}
$samples=for($i=0;$i -lt $rates.Count;$i++){
    $r=$rates[$i]
    $q=$quality[$i]
    if($null -eq $r.poc -or $r.poc -ne $i -or $q.frame -ne $i){throw "Unaligned presentation order at $i"}
    [pscustomobject]@{layer=$r.layer;reference=$r.reference;deltaQ=$r.gpuQ-$r.cpuQ;deltaBytes=$r.delta;loss=$q.loss}
}
foreach($g in ($samples|Group-Object layer,reference)){
    $loss=$g.Group|Measure-Object loss -Average -Maximum
    [pscustomobject]@{
        layer=$g.Group[0].layer
        reference=$g.Group[0].reference
        frames=$g.Count
        meanDeltaQ=($g.Group|Measure-Object deltaQ -Average).Average
        deltaBytes=($g.Group|Measure-Object deltaBytes -Sum).Sum
        meanLoss=$loss.Average
        worstLoss=$loss.Maximum
        lostAtLeastOne=@($g.Group|Where-Object loss -ge 1).Count
    }
}
