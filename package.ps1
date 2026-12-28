#requires -Version 7.0
param([Parameter(Mandatory)][string]$Destination)
$ErrorActionPreference='Stop'
$dest=(New-Item -ItemType Directory -Path $Destination).FullName
$pkg=(New-Item -ItemType Directory -Path "$dest/VKCF-2.0.0-preview").FullName
Push-Location $PSScriptRoot
try{
    Copy-Item -Path bin/vkcf.exe,bin/vkcf.dll,bin/vkcf.lib,bin/VKCF-Studio.exe,bin/abi_test.exe,bin/blocks_test.exe,bin/cache_test.exe,bin/core_test.exe,bin/interop_test.exe,bin/session_test.exe,bin/vkcf-ffmpeg.exe -Destination $pkg
    Copy-Item -Path ffmpeg/bin/*.dll,ffmpeg/bin/ffmpeg.exe,ffmpeg/bin/ffprobe.exe -Destination $pkg
    Copy-Item -LiteralPath ffmpeg/LICENSE.txt -Destination "$pkg/LICENSE-FFmpeg.txt"
    Copy-Item -Path third_party/vvenc/LICENSE-VVenC.txt,README.md,restore.ps1,tests/smoke.ps1,tests/diagnostico30.ps1,tests/multicodec.ps1,benchmarks/*.ps1 -Destination $pkg
    Copy-Item -LiteralPath third_party/av2/LICENSE.md -Destination "$pkg/LICENSE-SVT-AV2.md"
    Copy-Item -LiteralPath third_party/av2/PATENTS -Destination "$pkg/PATENTS-SVT-AV2.txt"
    Copy-Item -LiteralPath third_party/ffmpeg/COPYING.LGPLv2.1 -Destination "$pkg/LICENSE-FFmpeg-9.txt"
    Copy-Item -Path include,examples -Destination $pkg -Recurse
    foreach($file in 'cmake/VKCFConfig.cmake','integrations/ffmpeg/README.md','codecs/av2/README.md','docs/arquitectura.md','docs/v1.1.md','docs/v2.md'){
        New-Item -ItemType Directory -Force -Path (Split-Path "$pkg/$file")|Out-Null
        Copy-Item -LiteralPath $file -Destination "$pkg/$file"
    }
    Get-ChildItem -LiteralPath $pkg -Recurse -File | Sort-Object FullName | ForEach-Object {
        '{0}  {1}' -f (Get-FileHash -LiteralPath $_.FullName).Hash,$_.FullName.Substring($pkg.Length+1)
    } | Set-Content -Encoding ascii "$dest/SHA256SUMS.txt"
    Move-Item -LiteralPath "$dest/SHA256SUMS.txt" -Destination "$pkg/SHA256SUMS.txt"
    $zip="$pkg.zip"
    tar.exe -a -c -f $zip -C $dest (Split-Path -Leaf $pkg)
    if($LASTEXITCODE){throw 'ZIP'}
    Get-FileHash -LiteralPath $zip
} finally {Pop-Location}
