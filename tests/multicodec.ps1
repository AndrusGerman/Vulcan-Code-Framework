#requires -Version 7.0
param([Parameter(Mandatory)][string]$Directorio,[string]$Avmdec)
$ErrorActionPreference='Stop'
$bin=if(Test-Path "$PSScriptRoot/vkcf.exe"){$PSScriptRoot}else{Join-Path $PSScriptRoot '../bin'}
$probe=if(Test-Path "$bin/ffprobe.exe"){"$bin/ffprobe.exe"}else{"$PSScriptRoot/../ffmpeg/bin/ffprobe.exe"}
$ff="$bin/vkcf-ffmpeg.exe"
$sourceFF=Join-Path (Split-Path $probe) "ffmpeg.exe"
if($Avmdec){$Avmdec=(Resolve-Path -LiteralPath $Avmdec).Path}
$dest=(New-Item -ItemType Directory -Path $Directorio).FullName
Push-Location -LiteralPath $dest
try{
    foreach($test in 'blocks_test','core_test','session_test','interop_test','cache_test'){
        & "$bin/$test.exe"
        if($LASTEXITCODE){throw $test}
    }
    $enc=& $ff -hide_banner -encoders
    if($LASTEXITCODE -or !($enc -match 'libvkcf_vvc') -or !($enc -match 'libsvtav2')){throw 'FFmpeg'}
    & $sourceFF -v error -f lavfi -i 'testsrc2=size=256x144:rate=24:duration=1' -pix_fmt yuv420p10le -f yuv4mpegpipe -strict -1 pattern.y4m
    if($LASTEXITCODE){throw 'Y4M'}
    foreach($mode in 0,1){
        & $ff -v error -i pattern.y4m -c:v libvkcf_vvc -vkcf_gpu $mode -vkcf_qp 30 "vvc-$mode.mkv"
        if($LASTEXITCODE){throw "VVC $mode"}
        $n=& $probe -v error -count_frames -select_streams v:0 -show_entries stream=nb_read_frames -of csv=p=0 "vvc-$mode.mkv"
        if($LASTEXITCODE -or $n -ne 24){throw 'VVC frames'}
    }
    & $ff -v error -i pattern.y4m -c:v libsvtav2 -crf 100 -preset 5 -svtav2-params lp=2 av2.ivf
    if($LASTEXITCODE){throw 'SVT-AV2'}
    & "$bin/vkcf.exe" --codec av2 pattern.y4m 'vídeo av2.ivf' --crf 100 --lp 2 --segundos 1
    if($LASTEXITCODE){throw 'AV2 CLI'}
    $cpu=(Get-FileHash 'vídeo av2.ivf').Hash
    foreach($mode in 'auditar','vulkan','auto'){
        & "$bin/vkcf.exe" --codec av2 pattern.y4m "$mode.ivf" --crf 100 --lp 2 --segundos 1 --modo $mode --perfil
        if($LASTEXITCODE -or (Get-FileHash "$mode.ivf").Hash -ne $cpu){throw "AV2 $mode bitstream"}
        $report=Get-Content "$mode.json" -Raw|ConvertFrom-Json
        if($report.mismatches -ne 0 -or $report.failures -ne 0){throw "HME $mode"}
        if($mode -eq 'auditar' -and (!$report.audited -or $report.audited -ne $report.eligible)){throw 'No GPU audit'}
        if($mode -eq 'vulkan' -and (!$report.gpu_consumed -or $report.gpu_consumed -ne $report.eligible)){throw 'No GPU results'}
    }
    $ui=Start-Process -FilePath "$bin/VKCF-Studio.exe" -WindowStyle Hidden -Wait -PassThru -ArgumentList "--smoke-av2 `"$dest/pattern.y4m`" `"$dest/studio.ivf`""
    if($ui.ExitCode -or !(Test-Path studio.json)){throw 'Studio AV2'}
    $uiReport=Get-Content studio.json -Raw|ConvertFrom-Json
    if(!$uiReport.gpu_consumed -or $uiReport.failures){throw 'Studio AV2 HME'}
    foreach($name in 'av2.ivf','vídeo av2.ivf','vulkan.ivf','studio.ivf'){
        $head=Get-Content -LiteralPath $name -AsByteStream -TotalCount 32
        if([Text.Encoding]::ASCII.GetString($head,0,4) -ne 'DKIF' -or
            [Text.Encoding]::ASCII.GetString($head,8,4) -ne 'AV02' -or (Get-Item -LiteralPath $name).Length -le 44){throw 'IVF'}
        if($Avmdec){
            $log=& $Avmdec --summary --noblit $name 2>&1
            if($LASTEXITCODE -or "$log" -notmatch '24 showed frames'){throw "AV2 decode $log"}
        }
    }
    $before=(Get-FileHash av2.ivf).Hash
    & "$bin/vkcf.exe" --codec av2 pattern.y4m av2.ivf --segundos 1 *> refusal.log
    if(!$LASTEXITCODE -or (Get-FileHash av2.ivf).Hash -ne $before){throw 'Overwrite guard'}
    "OK: Vulkan, libvkcf_vvc x2, libsvtav2, AV2 bitstreams, IVF. AVM decode = $([bool]$Avmdec)"
}finally{Pop-Location}
