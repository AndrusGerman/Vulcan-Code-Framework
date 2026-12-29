#requires -Version 7.0
# Inspect local quality regressions even when average VMAF meets the target.
param([Parameter(Mandatory)][string]$Directory,
      [Parameter(Mandatory)][ValidatePattern('^[a-z0-9-]+$')][string]$Mode,
      [ValidateRange(0,1000)][int]$Round=0,
      [switch]$Frames)
$ErrorActionPreference='Stop'
$dir=(Resolve-Path -LiteralPath $Directory).Path
$rows=Import-Csv -LiteralPath "$dir/times.csv"
function Read-FrameMetrics([string]$label){
    $r=@($rows|Where-Object {$_.mode -eq $label -and [int]$_.round -eq $Round})
    if($r.Count -ne 1){throw "Missing or ambiguous run $label"}
    $row=$r[0]
    if((Get-FileHash -LiteralPath "$dir/$Round-$label.ivf").Hash -ne $row.sha256){throw "Changed output $label"}
    # Identical streams use the first quality result in av2-loop.
    $first=$rows|Where-Object sha256 -eq $row.sha256|Select-Object -First 1
    $quality=Get-Content -LiteralPath "$dir/$($first.round)-$($first.mode).quality.json" -Raw|ConvertFrom-Json
    if($quality.frames -ne [int]$row.frames -or $quality.bytes -ne [long]$row.bytes){throw "Invalid quality $label"}
    if($quality.detail){
        if($quality.detail -notmatch '^[a-f0-9]{32}$'){throw "Invalid detail path $label"}
        $files=@(Get-Item -LiteralPath "$dir/$($quality.detail)/vmaf.json")
        if((Get-FileHash -LiteralPath $files[0].FullName).Hash -ne $quality.detailHash){throw "Changed VMAF log $label"}
    }else{
        # Older measurements stored logs under an unnamed GUID. Require a
        # unique match of both the frame count and the full pooled mean.
        $files=@(Get-ChildItem -LiteralPath $dir -Directory|Where-Object Name -match '^[a-f0-9]{32}$'|
            ForEach-Object {if(Test-Path "$($_.FullName)/vmaf.json"){Get-Item "$($_.FullName)/vmaf.json"}})
    }
    $found=$null
    foreach($file in $files){
        $log=Get-Content -LiteralPath $file.FullName -Raw|ConvertFrom-Json
        if($log.frames.Count -ne $quality.frames -or $log.pooled_metrics.vmaf.mean -ne $quality.vmaf){continue}
        if($found){throw "Ambiguous VMAF log $label"}
        $found=$log
    }
    if(!$found){throw "Missing VMAF log $label"}
    $values=[double[]]::new($quality.frames)
    for($i=0;$i -lt $quality.frames;$i++){
        $f=$found.frames[$i]
        if($f.frameNum -ne $i -or $null -eq $f.metrics.vmaf -or ![double]::IsFinite($f.metrics.vmaf)){
            throw "Invalid frame $i in $label"
        }
        $values[$i]=$f.metrics.vmaf
    }
    if([math]::Abs(($values|Measure-Object -Average).Average-$quality.vmaf) -gt 0.000002){throw "Inconsistent scores $label"}
    [pscustomobject]@{scores=$values;source=$quality.source;pq=$quality.tonemapped1080p;crf=$row.crf}
}
$a=Read-FrameMetrics 'cpu'
$b=Read-FrameMetrics $Mode
if($a.scores.Count -ne $b.scores.Count -or $a.source -ne $b.source -or $a.pq -ne $b.pq -or $a.crf -ne $b.crf){
    throw 'Incompatible frame metrics'
}
$run=0;$longest=0
$samples=@(for($i=0;$i -lt $a.scores.Count;$i++){
    $loss=$a.scores[$i]-$b.scores[$i]
    if($loss -ge 1){$run++;$longest=[math]::Max($longest,$run)}else{$run=0}
    [pscustomobject]@{frame=$i;cpu=$a.scores[$i];gpu=$b.scores[$i];loss=$loss}
})
if($Frames){$samples;return}
$sorted=$samples|Sort-Object loss -Descending
[pscustomobject]@{
    mode=$Mode;frames=$samples.Count;meanLoss=($samples.loss|Measure-Object -Average).Average
    p95Loss=$sorted[[int][math]::Floor(0.05*$samples.Count)].loss
    maxLoss=$sorted[0].loss;worstFrame=$sorted[0].frame
    lostAtLeastOne=@($samples|Where-Object loss -ge 1).Count;longestRun=$longest
}
