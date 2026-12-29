#requires -Version 7.0
# Run in a fresh pwsh process with a CPU Vulkan ICD. The test build also
# refuses non-CPU devices in the Search constructor.
param([Parameter(Mandatory)][string]$Driver,
      [Parameter(Mandatory)][string]$Source,
      [Parameter(Mandatory)][string]$OutputDir,
      [ValidateRange(0,8)][int]$FusedBatch=0,
      [switch]$Compact,
      [switch]$Stage,
      [switch]$StreamBands,
      [string]$Build="$PSScriptRoot/../build")
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
$transfer=if($StreamBands){2}else{[int][bool]$Stage}
if($StreamBands -and !$FusedBatch){throw 'Streamed CDEF requires a fused batch'}
if($Compact -and !$FusedBatch){throw 'Compact CDEF requires a fused batch'}
$driverFile=(Resolve-Path -LiteralPath $Driver).Path
$src=(Resolve-Path -LiteralPath $Source).Path
$dir=(New-Item -ItemType Directory -Path $OutputDir).FullName
$bin=(Resolve-Path -LiteralPath "$Build/sw-av2").Path
if(!(Test-Path -LiteralPath "$bin/vkcf.dll")){throw 'Build av2_sw_runtime first'}
foreach($name in 'vkcf.exe','vkcf-ffmpeg.exe','vkcf-av2-frames.dll'){
    Copy-Item -LiteralPath "$PSScriptRoot/../bin/$name" -Destination $bin -Force
}
$keys='VK_DRIVER_FILES','VK_ICD_FILENAMES','VK_INSTANCE_LAYERS','VK_LAYER_ENABLES','VK_LAYER_VALIDATE_SYNC','VK_LAYER_SYNCVAL_FULL_VALIDATION','VKCF_AV2_CDEF_ROWS','VKCF_AV2_CDEF_FUSED','VKCF_AV2_CDEF_STAGE','VKCF_AV2_CDEF_COMPACT','VK_LOADER_DEBUG'
$prior=@{}
foreach($key in $keys){$prior[$key]=[Environment]::GetEnvironmentVariable($key)}
try{
    $env:VK_DRIVER_FILES=$env:VK_ICD_FILENAMES=$driverFile
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
    $env:VK_LAYER_ENABLES=$null
    $env:VK_LAYER_VALIDATE_SYNC='1'
    $env:VK_LAYER_SYNCVAL_FULL_VALIDATION='1'
    $env:VK_LOADER_DEBUG='layer'
    $env:VKCF_AV2_CDEF_ROWS='6'
    $env:VKCF_AV2_CDEF_COMPACT=[int][bool]$Compact
    $env:VKCF_AV2_CDEF_STAGE=$transfer
    $env:VKCF_AV2_CDEF_FUSED="$FusedBatch"
    foreach($mode in 'cpu','auditar-yuv','cdef-yuv'){
        $prefix="$dir/$mode"
        & "$bin/vkcf.exe" --codec av2 $src "$prefix.ivf" --segundos 0 --modo $mode --lp 3 --preset 5 --crf 132 --perfil --av2-frames *> "$prefix.log"
        if($LASTEXITCODE -or (Select-String -LiteralPath "$prefix.log" -Pattern 'VUID|SYNC-HAZARD|Validation Error')){
            Get-Content -LiteralPath "$prefix.log" -Tail 12
            throw "CDEF encode or validation failed in $mode"
        }
        $hash=(Get-FileHash -LiteralPath "$prefix.ivf").Hash
        $p=Get-Content -LiteralPath "$prefix.json" -Raw|ConvertFrom-Json
        if($p.mismatches -or $p.failures){throw "Unexpected failure in $mode"}
        if($mode -eq 'cpu'){$control=$hash;continue}
        if($hash -ne $control){throw "CDEF changed the bitstream in $mode"}
        Assert-Av2CdefBatch $p $FusedBatch $transfer ([int][bool]$Compact)
        $m=$p.cdef_gpu
        $audit=$mode -eq 'auditar-yuv'
        if(!(Select-String -LiteralPath "$prefix.log" -Pattern 'Inserted device layer "VK_LAYER_KHRONOS_validation"') -or
           $m.audit -ne $audit -or !$m.used -or !$m.luma_scores -or !$m.chroma_scores -or
           $m.errors -or $m.chroma_errors -or $m.luma_errors -or $m.incomplete_rows -or
           $m.band_rows -ne 6 -or $m.phase -ne 'complete' -or !$m.copies -or
           $m.copies -ne $m.compute.calls -or !$m.copied_bytes -or
           ($audit -and $p.audited -ne $m.used+$m.luma_scores+$m.chroma_scores)){
            throw "Incomplete CDEF coverage in $mode"
        }
        [pscustomobject]@{mode=$mode;sha256=$hash;directions=$m.used;luma=$m.luma_scores;chroma=$m.chroma_scores
            bands=$m.bands;dispatches=$m.dispatches;audited=$p.audited;copies=$m.copies;submits=$m.submits;bytes=$m.copied_bytes}
    }
}finally{
    foreach($key in $keys){[Environment]::SetEnvironmentVariable($key,$prior[$key])}
}
