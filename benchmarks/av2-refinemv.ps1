#requires -Version 7.0
# Check one 10-bit AV2 stream against a shadow run and a control video.
param([Parameter(Mandatory)][string]$Baseline,
      [Parameter(Mandatory)][string]$Audit,
      [Parameter(Mandatory)][string]$Active,
      [switch]$Tip8)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/av2-review.ps1"
$baseHash=(Get-FileHash -LiteralPath $Baseline).Hash
$base=Get-Content -Raw -LiteralPath ([IO.Path]::ChangeExtension($Baseline,'json'))|ConvertFrom-Json
if($Tip8){Assert-Av2Tip8 $base 0}else{Assert-Av2Rmv $base 0}
$profiles=foreach($file in $Audit,$Active){
    if((Get-FileHash -LiteralPath $file).Hash -ne $baseHash){throw 'Different AV2 stream'}
    $p=Get-Content -Raw -LiteralPath ([IO.Path]::ChangeExtension($file,'json'))|ConvertFrom-Json
    if($base.mismatches -or $base.failures -or $p.mismatches -or $p.failures -or
       $p.mode -ne $base.mode -or $p.cdef_gpu.band_rows -ne $base.cdef_gpu.band_rows -or
       $p.tip_moments.frames -ne $base.tip_moments.frames -or $p.cdef_gpu.submits -ne $base.cdef_gpu.submits){
        throw 'Inconsistent AV2 configuration'
    }
    $p
}
if($Tip8){
    Assert-Av2Tip8 $profiles[0] 2
    Assert-Av2Tip8 $profiles[1] 1
    $r=$profiles[1].tip8_gpu
    foreach($field in 'frames','tiles','queries','edges','changed','eligible','early','moving','fractional'){
        if($profiles[0].tip8_gpu.$field -ne $r.$field){throw "Changed projection coverage in $field"}
    }
    [byte[]]$head=Get-Content -LiteralPath $Baseline -AsByteStream -TotalCount 16
    $nx=[BitConverter]::ToUInt16($head,12)/8
    $ny=[BitConverter]::ToUInt16($head,14)/8
    if([Text.Encoding]::ASCII.GetString($head,8,4) -ne 'AV02' -or $nx%1 -or $ny%1 -or
       $r.tiles -ne $nx*$ny*$r.frames){throw 'Invalid TIP8 grid'}
    return [pscustomobject]@{
        sha256=$baseHash;framesWithMaps=$r.frames;cells=$r.tiles
        queried=$r.queries;matched=$r.eligible;fractional=$r.fractional;moving=$r.moving
        avoidedSearches=$r.avoided;avoidedCandidateSads=24*($r.avoided-$r.early)
        coveragePercent=100*$r.eligible/$r.queries
        baselineTipMs=$base.queue_timing.tip.gpu_ms;activeTipMs=$profiles[1].queue_timing.tip.gpu_ms
        baselineRowsMs=$base.tip_rows.time.ms;activeRowsMs=$profiles[1].tip_rows.time.ms
    }
}
$mode=[int]$profiles[1].refinemv_gpu.mode
if($mode -notin 1,3){throw 'Expected an active refinement mode'}
Assert-Av2Rmv $profiles[0] ($mode+1)
Assert-Av2Rmv $profiles[1] $mode
$r=$profiles[1].refinemv_gpu
foreach($field in 'frames','tiles','queries','aligned','pairs','matches','reversed','early_tiles','probes','centres','forced'){
    if($profiles[0].refinemv_gpu.$field -ne $r.$field){throw "Changed refinement coverage in $field"}
}
[byte[]]$head=Get-Content -LiteralPath $Baseline -AsByteStream -TotalCount 16
if([Text.Encoding]::ASCII.GetString($head,8,4) -ne 'AV02'){throw 'Expected AV02 in IVF'}
$nx=[BitConverter]::ToUInt16($head,12)/16
$ny=[BitConverter]::ToUInt16($head,14)/16
if($nx%1 -or $ny%1 -or $r.tiles -ne ($nx-2)*($ny-2)*$r.frames){throw 'Refinement grid mismatch'}
[pscustomobject]@{
    sha256=$baseHash;framesWithMaps=$r.frames;cells=$r.tiles
    queried=$r.queries;matched=$r.matches;reversed=$r.reversed
    avoidedSearches=$r.avoided;avoidedCandidateSads=24*$r.avoided
    producedCandidateSads=24*($r.tiles-[long]$r.early_tiles)
    coveragePercent=if($r.queries){100*$r.matches/$r.queries}
    centralProbes=[long]$r.probes;centralExits=[long]$r.centres;windowsAvoided=[long]$r.windows_avoided
    centreCoveragePercent=if($r.probes){100*$r.centres/$r.probes}
    candidateSadsSkippedOnGpu=24*[long]$r.early_tiles
    baselineTipMs=$base.queue_timing.tip.gpu_ms;activeTipMs=$profiles[1].queue_timing.tip.gpu_ms
}
