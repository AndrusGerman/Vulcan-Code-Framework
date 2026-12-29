#requires -Version 7.0
# Compare private commitment on the same SVT pool configuration. Callers
# supply file stems from the same input, preset, LP and CRF.
param([Parameter(Mandatory)][string]$Heap,[Parameter(Mandatory)][string]$Mapped)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/av2-review.ps1"
$a=Get-Content -LiteralPath "$Heap.json" -Raw|ConvertFrom-Json
$b=Get-Content -LiteralPath "$Mapped.json" -Raw|ConvertFrom-Json
Assert-Av2Storage $a 0
Assert-Av2Storage $b 1
foreach($p in $a,$b){
    if($p.failures -or $p.mismatches -or !$p.host_timing.child_peak_commit -or !$p.pools.ready.commit -or
       $p.pools.recon.failed){throw 'Invalid SVT measurement'}
}
if($a.mode -ne $b.mode -or $a.pools.policy -ne $b.pools.policy -or
    [int]$a.host_timing.requested_mini_gop -ne [int]$b.host_timing.requested_mini_gop){
    throw 'Changed profile or picture structure'
}
foreach($k in 'inputs','parents','analysis','motion','workers','encdec','children','ready','references'){
    if(!$a.pools.$k.count -or $a.pools.$k.count -ne $b.pools.$k.count){throw "Different pool size for $k"}
}
$hash=(Get-FileHash -LiteralPath "$Heap.ivf").Hash
if((Get-Item -LiteralPath "$Heap.ivf").Length -le 44 -or (Get-FileHash -LiteralPath "$Mapped.ivf").Hash -ne $hash){
    throw 'Storage changed the bitstream'
}
if($a.host_timing.child_peak_commit -le $b.host_timing.child_peak_commit -or
    $a.pools.ready.commit -le $b.pools.ready.commit){throw 'No private commit saving'}
[pscustomobject]@{
    mode=$a.mode; workers=$b.pools.workers.count; pictures=$b.pools.children.count
    heapPeakMiB=$a.host_timing.child_peak_commit/1MB; mappedPeakMiB=$b.host_timing.child_peak_commit/1MB
    mappedPeakWorkingSetMiB=$b.storage.peak_working_set/1MB
    startupSavedMiB=($a.pools.ready.commit-$b.pools.ready.commit)/1MB
    mappedCapacityMiB=$b.storage.reserved/1MB; arrays=$b.storage.allocations; sha256=$hash
}
