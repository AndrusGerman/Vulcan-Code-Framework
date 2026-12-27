#requires -Version 7.0
param([Parameter(Mandatory)][string]$Directorio)
$ErrorActionPreference='Stop'
$bin=Join-Path $PSScriptRoot '../bin'
if(Test-Path "$PSScriptRoot/vkcf.exe"){$bin=$PSScriptRoot}
$ff=if(Test-Path "$bin/ffmpeg.exe"){$bin}else{Join-Path $PSScriptRoot '../ffmpeg/bin'}
$dir=(New-Item -ItemType Directory -Path $Directorio).FullName
Push-Location -LiteralPath $dir
try {
    & "$bin/vkcf.exe" --codec invalid no.mkv blocked.mkv *> unsupported.log
    if($LASTEXITCODE -ne 4 -or (Test-Path blocked.*)){throw 'Codec'}
    & "$ff/ffmpeg.exe" -v error -f lavfi -i 'testsrc2=size=528x304:rate=24:duration=4' -pix_fmt yuv420p10le -c:v ffv1 patron.mkv
    if($LASTEXITCODE){throw 'FFmpeg'}
    & "$bin/abi_test.exe" patron.mkv *> abi.log
    if($LASTEXITCODE){throw "C ABI $LASTEXITCODE"}
    & "$bin/vkcf.exe" --codec vvc patron.mkv "prueba ñ.mkv" --modo vulkan --rd30 --hilos 8 --qp 30 --flujo --sin-perfil --preset faster *> cli.log
    if($LASTEXITCODE){throw 'CLI'}
    $p=Start-Process -FilePath "$bin/VKCF-Studio.exe" -WindowStyle Hidden -Wait -PassThru -ArgumentList "--smoke-rd30 `"$dir/patron.mkv`" `"$dir/studio.mkv`""
    if($p.ExitCode){throw "Studio $($p.ExitCode)"}
    $hashes=foreach($id in 'cpu','gpu1','gpu2','prueba ñ','studio'){
        $r=Get-Content -LiteralPath "$id.json" -Raw|ConvertFrom-Json
        $v=$r.runs[-1]
        $codec=& "$ff/ffprobe.exe" -v error -select_streams v:0 -show_entries stream=codec_name -of csv=p=0 "$id.mkv"
        if($LASTEXITCODE -or $codec -ne 'vvc' -or $r.codec -ne 'vvc' -or $v.frames -ne 96 -or !$v.sha256 -or $r.fallback25){throw "Salida $id"}
        if($id -ne 'cpu' -and ($r.backend -ne 'RD30' -or $v.rd28.devices -ne 1 -or $v.rd28.errors -or $v.rd30.errors)){throw "GPU $id"}
        if($id -in 'gpu1','gpu2','prueba ñ'){$v.sha256}
    }
    if(@($hashes|Sort-Object -Unique).Count -ne 1){throw 'C ABI / CLI'}
    Write-Output 'OK: codec, FFmpeg, C ABI (CPU, GPU x2), CLI, Studio, ffprobe'
} finally {Pop-Location}
