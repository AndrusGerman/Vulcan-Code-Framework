#requires -Version 7.0
$ErrorActionPreference="Stop"
Push-Location $PSScriptRoot
try {
$vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64'
$env:VSLANG='1033'
cmake -G Ninja -S . -B build -DCMAKE_BUILD_TYPE=Release
if($LASTEXITCODE){throw 'CMake'}
cmake --build build --clean-first -j 12
if($LASTEXITCODE){throw 'Build'}
ctest --test-dir build --output-on-failure
if($LASTEXITCODE){throw 'Tests'}
} finally { Pop-Location }

