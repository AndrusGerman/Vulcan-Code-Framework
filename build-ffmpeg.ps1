#requires -Version 7.0
param([string]$NasmDir,[string]$MakeDir,[string]$GitUsr="C:\Program Files\Git\usr\bin")
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
if(!(Test-Path "$root/bin/vkcf.lib")){throw 'Build VKCF first'}
if(!(Test-Path "$GitUsr/bash.exe")){throw 'Git for Windows with Bash is required'}
$ErrorActionPreference='Stop';
$vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64'
$env:VSLANG='1033'


$env:PATH="$MakeDir;$NasmDir;$GitUsr;$env:PATH"
$env:MSYS2_ARG_CONV_EXCL=''
Get-Command nasm.exe,make.exe,cl.exe -ErrorAction Stop|Out-Null
$stage=Join-Path $root 'build/companion'
if(Test-Path $stage){throw 'Use a fresh build/companion directory'}
New-Item -ItemType Directory -Path $stage|Out-Null
$AV2=(New-Item -ItemType Directory -Path "$stage/av2").FullName
$archive=Join-Path $root 'third_party/av2/svt-av2-0.1.tar.gz'
if((Get-FileHash $archive).Hash -ne '25C8C06A76336FAC3D8A00E8C122F3C88704FC8B337A7F75EA3D2742F3081C62'){throw 'SVT-AV2 archive mismatch'}
& "$env:SystemRoot/System32/tar.exe" -xf $archive -C $AV2
if($LASTEXITCODE){throw 'SVT-AV2 extract'}
$archive=Join-Path $root 'third_party/ffmpeg/ffmpeg-9.0.tar.xz'
if((Get-FileHash $archive).Hash -ne '7F607A00DD0D28A729D5A4811205812EEF01CF6EF6155025FEBB6F36A9062D52'){throw 'FFmpeg archive mismatch'}
& "$env:SystemRoot/System32/tar.exe" -xf $archive -C $stage
if($LASTEXITCODE){throw 'FFmpeg extract'}
& "$root/codecs/av2/patch.ps1" -AV2 $AV2
cmake -G Ninja -S $AV2 -B "$stage/svt-build" -DBUILD_SHARED_LIBS=OFF -DBUILD_APPS=ON -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release
if($LASTEXITCODE){throw 'SVT-AV2 configure'}
cmake --build "$stage/svt-build" --target svtav2 -j 10
if($LASTEXITCODE -or !(Test-Path "$AV2/Bin/Release/svtav2.lib")){throw 'SVT-AV2 build'}
Push-Location "$stage/ffmpeg-9.0"
try{
    & "$root/integrations/ffmpeg/patch.ps1" -AV2 $AV2
    & "$root/codecs/av2/patch.ps1" -FFmpeg
    Copy-Item -LiteralPath "$root/integrations/ffmpeg/libvkcf_vvc.c" -Destination libavcodec/libvkcf_vvc.c
    & "$GitUsr/bash.exe" --noprofile --norc ../../../integrations/ffmpeg/build.sh
    if($LASTEXITCODE){throw 'FFmpeg build'}
    & "$root/integrations/ffmpeg/build-frames.ps1" -FFmpegDir $PWD.Path
    Copy-Item ./ffmpeg.exe "$root/bin/vkcf-ffmpeg.exe" -Force
    $codecs=& "$root/bin/vkcf-ffmpeg.exe" -hide_banner -encoders
    if($LASTEXITCODE -or !($codecs -match 'libvkcf_vvc') -or !($codecs -match 'libsvtav2')){throw 'Missing encoders'}
}finally{Pop-Location}
