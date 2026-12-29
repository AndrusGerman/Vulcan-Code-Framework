#requires -Version 7.0
# Run from a VS x64 development shell, after building the static companion.
param([Parameter(Mandatory)][string]$FFmpegDir)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../..").Path
Push-Location -LiteralPath $FFmpegDir
try{
    $out="$root/bin/vkcf-av2-frames.dll"
    cl.exe /nologo /std:c17 /MD /O2 /utf-8 /LD /I. "$PSScriptRoot/av2-frames.c" /link "/OUT:$out" /IMPLIB:vkcf-av2-frames.lib /INCREMENTAL:NO libavformat/avformat.lib libavcodec/avcodec.lib libavutil/avutil.lib ../av2/Bin/Release/svtav2.lib "$root/bin/vkcf.lib" ole32.lib user32.lib bcrypt.lib
    if($LASTEXITCODE){throw 'AV2 frame library build failed'}
}finally{Pop-Location}
