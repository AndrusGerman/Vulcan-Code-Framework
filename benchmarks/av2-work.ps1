#requires -Version 7.0
# Compare actual work after a policy has changed the partition tree.
# Profiles require VKCF_AV2_DETAIL=1. Each directory contains clip.mkv.
param([Parameter(Mandatory)][string]$Baseline,
      [Parameter(Mandatory)][string[]]$Candidates,
      [string]$FFmpeg="$PSScriptRoot/../ffmpeg/bin/ffmpeg.exe")
$ErrorActionPreference='Stop'
. "$PSScriptRoot/av2-review.ps1"
function Get-WorkCount($values,[string]$key){
    $sum=0L
    if(!$values){throw "Missing detailed profile for $key"}
    foreach($item in $values){
        if(($item.$key -isnot [long] -and $item.$key -isnot [int]) -or $item.$key -lt 0){
            throw "Missing or invalid $key"
        }
        $sum+=$item.$key
    }
    $sum
}
$identity=$null
$control=$null
foreach($file in @($Baseline)+$Candidates){
    $path=(Resolve-Path -LiteralPath $file).Path
    $base=[IO.Path]::ChangeExtension($path,'json')
    $clip=Join-Path (Split-Path -Parent $path) 'clip.mkv'
    $p=Get-Content -LiteralPath $base -Raw|ConvertFrom-Json
    $stream=& $FFmpeg -nostdin -v error -i $clip -map 0:v:0 -c:v copy -f hash -hash SHA256 -
    if($LASTEXITCODE -or $stream -notmatch '^SHA256=[0-9a-f]{64}$'){throw "Source video unavailable for $path"}
    $settings=@($stream,$p.mode,$p.gpu,$p.open_me.frames,$p.pd1.calls,$p.tpl_gpu.mode,
                 [int]$p.cdef_isolation.mode,[int]$p.cdef_gpu.streamed,[int]$p.cdef_gpu.fused_batch) -join '/'
    if($p.failures -or $p.mismatches -or !$p.open_me.frames -or $p.open_me.pending -or
       $p.device_trace.device_lost -or !$p.pd1.calls -or ($identity -and $settings -ne $identity)){
        throw "Inconsistent profile $base"
    }
    $identity=$settings
    $policy=[int]$p.stop_gpu.mode
    Assert-Av2Stop $p $policy
    $hash=(Get-FileHash -LiteralPath $path).Hash
    $fast=$p.shortlist.pd1.inter_picture.psobject.Properties.Value
    $rd=$p.decisions.pd1.inter_picture.psobject.Properties.Value
    $entry=[ordered]@{video=$path;bytes=(Get-Item -LiteralPath $path).Length;stopMode=$policy
        tested=Get-WorkCount $fast tested
        pixels=Get-WorkCount $fast pixels
        blocks=Get-WorkCount $rd blocks
        finalists=Get-WorkCount $rd finalists}
    if(!$control){
        if($policy){throw 'Select a baseline with stop disabled'}
        $control=$entry
        $reference=$hash
    }
    if($policy -in 2,4 -and $reference -ne $hash){throw 'Audit changed the bitstream'}
    foreach($k in 'tested','pixels','blocks','finalists','bytes'){
        $entry["delta_$k"]=$entry[$k]-$control[$k]
        if($policy -in 2,4 -and $entry["delta_$k"]){throw "Audit changed $k"}
    }
    [pscustomobject]$entry
}
