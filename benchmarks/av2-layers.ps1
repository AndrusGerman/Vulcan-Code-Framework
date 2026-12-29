#requires -Version 7.0
# Compare RC byte counts before AV2 temporal unit assembly. Container framing,
# temporal delimiters and show-existing data can make IVF file sizes differ.
param([Parameter(Mandatory)][string]$Cpu,
      [Parameter(Mandatory)][string]$Gpu,
      [switch]$Pictures)
$ErrorActionPreference='Stop'
function Read-RateProfile([string]$path,[bool]$expectGpu){
    $p=Get-Content -LiteralPath $path -Raw|ConvertFrom-Json
    $trace=$p.rate_trace
    if(!$trace.count -or $trace.invalid -or $p.failures -or $p.mismatches -or
       [bool]$p.gpu -ne $expectGpu -or $trace.count -ne $p.stages.packetization.calls){
        throw "Missing or invalid rate trace $path"
    }
    $count=0
    $seen=@{}
    foreach($l in $trace.layers){
        if($l.layer -notin (0..7) -or $seen.ContainsKey($l.layer) -or !$l.count -or
           $l.references -gt $l.count -or $l.reference_bytes -gt $l.bytes -or $l.tip -gt $l.count){
            throw "Invalid layer in $path"
        }
        $count+=$l.count
        $seen[$l.layer]=$true
        if(!$trace.truncated){
            $list=@($trace.pictures|Where-Object layer -eq $l.layer)
            $refs=@($list|Where-Object reference)
            if($list.Count -ne $l.count -or ($list|Measure-Object bytes -Sum).Sum -ne $l.bytes -or
               ($list|Measure-Object qindex -Sum).Sum -ne $l.qsum -or $refs.Count -ne $l.references -or
               [long]($refs|Measure-Object bytes -Sum).Sum -ne $l.reference_bytes -or
               @($list|Where-Object tip).Count -ne $l.tip){throw "Layer total mismatch in $path"}
        }
    }
    if($count -ne $trace.count -or $trace.pictures.Count -ne [Math]::Min(4096L,[long]$count) -or
       $trace.truncated -ne ($count -gt 4096)){throw "Picture total mismatch in $path"}
    return $trace
}
$c=Read-RateProfile $Cpu $false
$g=Read-RateProfile $Gpu $true
if($c.count -ne $g.count -or $c.layers.Count -ne $g.layers.Count){throw 'Different picture/layer counts'}
if(!$c.truncated){
    $a=@($c.pictures|Sort-Object poc)
    $b=@($g.pictures|Sort-Object poc)
    for($i=0;$i -lt $a.Count;$i++){
        $x=$a[$i];$y=$b[$i]
        if(($i -and $a[$i-1].poc -eq $x.poc) -or $x.poc -ne $y.poc -or $x.layer -ne $y.layer -or
           $x.reference -ne $y.reference -or $x.shown -ne $y.shown -or $x.type -ne $y.type){
            throw "Incompatible picture structures at index $i"
        }
    }
}
if($Pictures){
    if($c.truncated){throw 'Full picture comparison is limited to 4096 coded pictures'}
    for($i=0;$i -lt $a.Count;$i++){
        $x=$a[$i];$y=$b[$i]
        [pscustomobject]@{poc=$x.poc;layer=$x.layer;reference=$x.reference;shown=$x.shown;
            cpuBytes=$x.bytes;gpuBytes=$y.bytes;delta=$y.bytes-$x.bytes;cpuQ=$x.qindex;gpuQ=$y.qindex;
            cpuTip=$x.tip;gpuTip=$y.tip}
    }
    return
}
foreach($x in $c.layers){
    $y=$g.layers|Where-Object layer -eq $x.layer
    if(!$y -or $x.count -ne $y.count -or $x.references -ne $y.references){throw 'Incompatible temporal layers'}
    [pscustomobject]@{layer=$x.layer;count=$x.count;refs=$x.references;cpuBytes=$x.bytes;
        gpuBytes=$y.bytes;delta=$y.bytes-$x.bytes;refDelta=$y.reference_bytes-$x.reference_bytes;
        cpuQ=$x.qsum/$x.count;gpuQ=$y.qsum/$x.count;cpuTip=$x.tip;gpuTip=$y.tip;
        picturePairsChecked=!$c.truncated}
}
