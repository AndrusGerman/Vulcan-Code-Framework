#requires -Version 7.0
# Compare reports for identical input, mode, LP and CRF; pass file stems.
param([Parameter(Mandatory)][string]$Native,[Parameter(Mandatory)][string]$Compact,[switch]$TwoPictures)
$ErrorActionPreference='Stop'
$a=Get-Content -LiteralPath "$Native.json" -Raw|ConvertFrom-Json
$b=Get-Content -LiteralPath "$Compact.json" -Raw|ConvertFrom-Json
foreach($p in $a,$b){
    if($p.failures -or $p.mismatches -or !$p.pools.ready.commit -or !$p.host_timing.child_peak_commit){
        throw 'Incomplete encoder profile'
    }
}
$n=[int]$b.pools.removed.count
if($a.mode -ne $b.mode -or $a.pools.removed.count -ne 0 -or $n -le 0){throw 'Expected native and compact runs of the same mode'}
if($TwoPictures){
    if($b.pools.policy -ne 3 -or $a.pools.children.count -ne 4 -or $a.pools.encdec.count -ne 4 -or
       $b.pools.children.count -ne 2 -or $b.pools.encdec.count -ne 2){
        throw 'Expected four-picture native and two-picture diagnostic policies'
    }
}else{
    foreach($k in 'workers','children','encdec','ready'){
        if(!$a.pools.$k.count -or $a.pools.$k.count -ne $b.pools.$k.count){throw "Changed concurrency in $k"}
    }
}
foreach($k in 'inputs','motion','parents','analysis'){
    if($a.pools.$k.count - $b.pools.$k.count -ne $n -or $b.pools.$k.count -le 0){throw "Unexpected pool size in $k"}
}
if($b.pools.policy -in 2,3){
    $r=$b.pools.recon
    if($r.failed -or !$r.allocated -or $r.deferred -ne $b.pools.references.count -or
       $r.allocated -gt $r.deferred -or !$r.reused){throw 'Deferred references were not exercised'}
}
$video=(Get-FileHash -LiteralPath "$Native.ivf").Hash
if((Get-Item -LiteralPath "$Native.ivf").Length -le 44 -or $video -ne (Get-FileHash -LiteralPath "$Compact.ivf").Hash){
    throw 'Pool policy changed encoded bytes'
}
[pscustomobject]@{
    twoPictureDiagnostic=[bool]$TwoPictures
    removed=$n;workers=$b.pools.workers.count;video=$video
    peakNativeMiB=$a.host_timing.child_peak_commit/1MB
    peakCompactMiB=$b.host_timing.child_peak_commit/1MB
    initSavedMiB=($a.pools.ready.commit-$b.pools.ready.commit)/1MB
    peakSavedMiB=($a.host_timing.child_peak_commit-$b.host_timing.child_peak_commit)/1MB
}
