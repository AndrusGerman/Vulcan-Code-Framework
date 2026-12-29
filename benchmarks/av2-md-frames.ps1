#requires -Version 7.0
param([Parameter(Mandatory)][string]$Profile,[int]$Frames=0)
$ErrorActionPreference='Stop'
$a=(Get-Content -LiteralPath $Profile -Raw|ConvertFrom-Json).activity
$m=$a.md_frames
$b=$a.areas.mode_decision
if(!$m -or !$b -or $a.dropped -ne 0 -or $m.invalid -ne 0 -or $m.frames -le 0 -or
   ($Frames -and $m.frames -ne $Frames) -or $m.frames -ne @($m.pictures).Count -or
   $m.peak_frames -lt 1 -or $m.peak_frames -gt $m.frames){throw 'Incomplete MD timeline'}
foreach($row in @($b,$m)){
    $fields=if($row -eq $b){'count','peak','worker_ms','wall_ms','alone_ms'}else{'frames','peak_frames','multi_ms','multi_alone_ms'}
    foreach($field in $fields){
        $n=$row.$field
        if(($n -isnot [long] -and $n -isnot [int] -and $n -isnot [double]) -or
            ![double]::IsFinite($n) -or $n -lt 0 -or
            ($field -notlike '*_ms' -and [Math]::Floor($n) -ne $n)){throw "Invalid summary $field"}
    }
}
if($m.multi_alone_ms -gt $m.multi_ms -or ($m.multi_ms -gt 0 -and $m.peak_frames -lt 2) -or
   $m.peak_frames -gt $b.peak -or $b.alone_ms -gt $b.wall_ms){throw 'Invalid frame overlap'}
function Measure-Total($rows,$field){
    [double](($rows|Measure-Object -Property $field -Sum).Sum)
}
function Assert-Match($left,$right,$label){
    if([Math]::Abs([double]$left-[double]$right) -gt 0.001){throw "MD totals differ for $label"}
}
$ids=@{}
foreach($pic in $m.pictures){
    foreach($field in 'poc','layer','tasks','peak_workers','worker_ms','wall_ms','unique_ms','alone_ms','alone_without_fence_ms'){
        $n=$pic.$field
        if(($n -isnot [long] -and $n -isnot [int] -and $n -isnot [double]) -or
            ![double]::IsFinite($n) -or $n -lt 0){throw "Invalid $field"}
        if($field -notlike '*_ms' -and [Math]::Floor($n) -ne $n){throw "Fractional $field"}
    }
    if($ids.ContainsKey($pic.poc) -or $pic.layer -gt 8 -or $pic.tasks -lt 1 -or
       $pic.peak_workers -gt $pic.tasks -or $pic.peak_workers -gt $b.peak -or
       $pic.alone_without_fence_ms -gt $pic.alone_ms -or $pic.alone_ms -gt $pic.unique_ms -or
       $pic.unique_ms -gt $pic.wall_ms -or $pic.wall_ms -gt $pic.worker_ms -or
       $pic.worker_ms -gt $pic.peak_workers*$pic.wall_ms+0.001){throw 'Inconsistent picture'}
    $ids[$pic.poc]=$true
}
Assert-Match (Measure-Total $m.pictures 'tasks') $b.count 'tasks'
Assert-Match (Measure-Total $m.pictures 'worker_ms') $b.worker_ms 'work'
Assert-Match ((Measure-Total $m.pictures 'unique_ms')+$m.multi_ms) $b.wall_ms 'wall'
Assert-Match ((Measure-Total $m.pictures 'alone_ms')+$m.multi_alone_ms) $b.alone_ms 'alone'
$layers=foreach($group in $m.pictures|Group-Object layer|Sort-Object Name){
    $r=$group.Group
    [pscustomobject]@{
        layer=if($group.Name -eq '8'){'intra'}else{$group.Name}
        frames=$r.Count
        workerMs=[Math]::Round((Measure-Total $r 'worker_ms'),2)
        uniqueMs=[Math]::Round((Measure-Total $r 'unique_ms'),2)
        aloneMs=[Math]::Round((Measure-Total $r 'alone_ms'),2)
        aloneWithoutFenceMs=[Math]::Round((Measure-Total $r 'alone_without_fence_ms'),2)
    }
}
[pscustomobject]@{frames=$m.frames;peakFrames=$m.peak_frames;multiMs=$m.multi_ms
    multiAloneMs=$m.multi_alone_ms;layers=@($layers)
    longest=@($m.pictures|Sort-Object alone_without_fence_ms -Descending|Select-Object -First 5)}
