#requires -Version 7.0
# Compare actual work after a policy has changed the partition tree.
# Profiles require VKCF_AV2_DETAIL=1. Each directory contains clip.mkv.
param([Parameter(Mandatory)][string]$Baseline,
      [Parameter(Mandatory)][string[]]$Candidates,
      [switch]$Final,
      [switch]$WarpCache,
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
    $cache=if($WarpCache){[int]$p.stop_gpu.cache_override}else{-1}
    Assert-Av2Stop $p $policy $cache
    $seed=[int]$p.seed_gpu.mode
    Assert-Av2Seed $p $seed
    $audit=($policy -gt 0 -and $policy%2 -eq 0) -or ($seed -in 2,4,6)
    $finalMode=[int]$p.final_gpu.mode
    Assert-Av2Final $p $finalMode
    if($Final){
        if($policy -ne 9 -or $p.key_angle_gpu.mode -ne 3 -or $seed){throw 'Finalist comparison requires key3 and stop9'}
        $audit=$finalMode -in 2,4,6,8
    }elseif($finalMode){throw 'Use -Final with a stop9 control'}
    if($WarpCache){
        if($Final -or $seed -or !$p.warp_motion -or $policy -notin 9,11,13 -or $p.key_angle_gpu.mode -ne 3 -or
           (!$control -and $cache) -or ($control -and (!$cache -or $control.stopMode -ne $policy))){
            throw 'Use the same stop policy with cache disabled first'
        }
        $audit=$true
    }
    $hash=(Get-FileHash -LiteralPath $path).Hash
    $fast=$p.shortlist.pd1.inter_picture.psobject.Properties.Value
    $rd=$p.decisions.pd1.inter_picture.psobject.Properties.Value
    $complex=$p.single_motion.pd1.inter_picture.warped_or_other
    $entry=[ordered]@{video=$path;bytes=(Get-Item -LiteralPath $path).Length;stopMode=$policy;seedMode=$seed
        pd0=[long]$p.pd0.calls;replaced=[long]$p.field.pd0_replaced
        tested=Get-WorkCount $fast tested
        pixels=Get-WorkCount $fast pixels
        warped=Get-WorkCount @($complex) tested
        warpedPixels=Get-WorkCount @($complex) pixels
        warpedRejected=Get-WorkCount @($complex) pruned
        blocks=Get-WorkCount $rd blocks
        finalists=Get-WorkCount $rd finalists}
    if($entry.warpedRejected -gt $entry.warped -or $entry.warped -gt $entry.tested -or
       $entry.warpedPixels -gt $entry.pixels){throw 'Invalid motion counts'}
    if($p.warp_motion -or $policy -ge 11){
        $families=$p.warp_motion.pd1.inter_picture
        $stats=[ordered]@{}
        foreach($key in 'stack','stack_mvd','causal','delta','extend','other'){
            $part=$families.$key
            if(!$part -or $part.pruned -gt $part.tested){throw "Invalid warp family $key"}
            foreach($field in 'prediction_ms','distortion_ms','decision_ms','pruned_ms'){
                $val=$part.$field
                if($val -isnot [ValueType] -or $val -is [bool] -or ![double]::IsFinite($val) -or $val -lt 0){
                    throw "Invalid warp family time $key/$field"
                }
            }
            $stats[$key]=$part
        }
        foreach($field in 'tested','pixels','pruned'){
            if((Get-WorkCount $stats.Values $field) -ne (Get-WorkCount @($complex) $field)){
                throw "Incomplete warp counts $field"
            }
        }
        $entry.warpFamilies=$stats
    }
    if($policy -ge 5){
        $entry.excluded=Get-WorkCount $p.stop_gpu.classes excluded
        if($audit -and !$Final -and !$WarpCache){
            $entry.missed=Get-WorkCount $p.stop_gpu.classes missed
            $entry.rejected=Get-WorkCount $p.stop_gpu.classes rejected
            $entry.excludedWorkerMs=($p.stop_gpu.classes|Measure-Object excluded_worker_ms -Sum).Sum
        }
    }
    if($Final){
        $entry.finalMode=$finalMode
        if($finalMode){
            $layers=$p.final_gpu.layers
            $entry.eligible=Get-WorkCount $layers eligible
            $entry.votes=Get-WorkCount $layers votes
            if($finalMode -gt 4){
                $entry.nodePixels=Get-WorkCount $layers node_pixels
            }else{
                $entry.removed=Get-WorkCount $layers removed
                if($entry.eligible -gt $entry.blocks){throw 'Too many block decisions'}
            }
            if($audit){
                $entry.changed=Get-WorkCount $layers changed
                $entry.workerMs=($layers|Measure-Object worker_ms -Sum).Sum
            }
        }elseif($control){throw 'Missing final policy on candidate'}
    }
    if($WarpCache){
        $entry.cache=$cache
        $entry.reuse=$p.stop_gpu.reuse
        $entry.extra=$p.stop_gpu.extra
        if($control){
            if($entry.excluded -ne $control.excluded){throw 'Changed pruning'}
            foreach($name in $stats.Keys){
                foreach($k in 'tested','pruned','pixels'){
                    if($stats[$name].$k -ne $control.warpFamilies[$name].$k){throw "Warp cache changed $name/$k"}
                }
            }
        }
    }
    if(!$control){
        if($finalMode -or (!$Final -and !$WarpCache -and ($policy -or $seed))){throw 'Select a baseline with the tested policy disabled'}
        $control=$entry
        $reference=$hash
    }
    if($audit -and $reference -ne $hash){throw 'Audit changed the bitstream'}
    if($entry.pd0+$entry.replaced -ne $control.pd0+$control.replaced){throw 'Different PD0 coverage'}
    foreach($k in 'tested','pixels','warped','warpedPixels','warpedRejected','blocks','finalists','bytes','pd0','replaced'){
        $entry["delta_$k"]=$entry[$k]-$control[$k]
        if($audit -and $entry["delta_$k"]){throw "Audit changed $k"}
    }
    [pscustomobject]$entry
}
