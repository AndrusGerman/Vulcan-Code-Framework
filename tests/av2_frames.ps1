#requires -Version 7.0
# Compare the raw-video pipe to the in-process companion over complete clips.
param([Parameter(Mandatory)][string]$Source,
      [Parameter(Mandatory)][string]$OutputDir,
      [string]$Encoder="$PSScriptRoot/../bin/vkcf.exe",
      [string[]]$Modes=@('cpu','dual-flujo'),
      [ValidateRange(0,6)][int]$Lp=3)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-clock.ps1"
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
$dir=(New-Item -ItemType Directory -Path $OutputDir).FullName
$src=(Resolve-Path -LiteralPath $Source).Path
foreach($mode in $Modes){
    if($mode -notin 'cpu','dual-flujo','dual','vulkan'){throw 'Unsupported test mode'}
    $control=$null
    foreach($api in 0,1){
        $prefix="$dir/$mode-$api"
        $flags=@(if($api){'--av2-frames'})
        $since=Get-Date
        try{
            & $Encoder --codec av2 $src "$prefix.ivf" --segundos 0 --modo $mode --lp $Lp --preset 5 --crf 132 --perfil @flags *> "$prefix.log"
            if($LASTEXITCODE){Get-Content -LiteralPath "$prefix.log" -Tail 8;throw "Encoding failed in $prefix"}
        }finally{Assert-Av2Driver $since $dir "$mode-$api"}
        $p=Get-Content "$prefix.json" -Raw|ConvertFrom-Json
        $line=Select-String -LiteralPath "$prefix.log" -Pattern 'SVT-AV2 \| (\d+) frames'
        if(!$line){throw "Frame count missing in $prefix"}
        Assert-Av2Frames $p ([bool]$api) $line.Matches[0].Groups[1].Value
        if($p.mismatches -or $p.failures -or $p.storage.outstanding -or $p.storage.failures -or
           [int]$p.host_timing.frame_api -ne $api -or $p.open_me.pending -or
           ($mode -eq 'dual-flujo' -and !$p.open_me.frames) -or
           ($mode -eq 'cpu' -and $p.open_me.frames) -or
           ($api -and (!$p.host_timing.process_peak_commit -or $p.host_timing.child_peak_commit)) -or
           (!$api -and (!$p.host_timing.child_peak_commit -or $p.host_timing.process_peak_commit))){
            throw "Invalid frame report $prefix"
        }
        $hash=(Get-FileHash -LiteralPath "$prefix.ivf").Hash
        if($control -and $hash -ne $control){throw "Changed IVF bytes for $mode"}
        $control=$hash
        [pscustomobject]@{mode=$mode;frameApi=$api;hash=$hash;bytes=(Get-Item "$prefix.ivf").Length
            spanMs=$p.host_timing.span_ms;feedMs=$p.host_timing.feed_ms;peakMiB=$p.storage.peak_working_set/1MB}
    }
}
