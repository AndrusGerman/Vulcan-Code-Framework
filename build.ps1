$ErrorActionPreference="Stop"
Push-Location $PSScriptRoot
try {
if(!(Test-Path src)){New-Item -ItemType Directory src | Out-Null}
tar -xf vvenc.tar -C src
if($LASTEXITCODE){throw 'tar'}
glslc --target-env=vulkan1.1 -O -DBW -mfmt=c field.comp -o field_bw.inc
if($LASTEXITCODE){throw 'GLSL field BW'}
foreach($stage in 'MIP','SEARCH','FRACTION','WAVE','METRIC','BLEND'){
    glslc --target-env=vulkan1.1 -O "-D$stage" -mfmt=c mctf23.comp -o "mctf23_$stage.inc"
    if($LASTEXITCODE){throw "GLSL MCTF $stage"}
}
glslc -O -DRD22 -DRD27 -DTREE -DPACK25 -mfmt=c recon21.comp -o tree29.inc
if($LASTEXITCODE){throw 'tree29'}
glslc -O -DRD22 -DRD27 -mfmt=c recon21.comp -o winner27.inc
if($LASTEXITCODE){throw 'winner27'}
glslc -O -DRD22 -DRD27 -DTREE -mfmt=c recon21.comp -o tree27.inc
if($LASTEXITCODE){throw 'tree27'}
glslc -O -DRD22 -mfmt=c recon21.comp -o winner22.inc
if($LASTEXITCODE){throw 'winner22'}
glslc -O -DRD22 -DTREE -mfmt=c recon21.comp -o tree22.inc
if($LASTEXITCODE){throw 'tree22'}
glslc -O -DRD22 -DPACK25 -mfmt=c recon21.comp -o winner25.inc
if($LASTEXITCODE){throw 'winner25'}
glslc -O -DRD22 -DTREE -DPACK25 -mfmt=c recon21.comp -o tree25.inc
if($LASTEXITCODE){throw 'tree25'}
glslc -O -mfmt=c residual22.comp -o residual22.inc
if($LASTEXITCODE){throw 'residual22'}
glslc -O -DTREE -mfmt=c recon21.comp -o tree21.inc
if($LASTEXITCODE){throw 'GLSL tree21'}
glslc -O -mfmt=c recon21.comp -o recon21.inc
if($LASTEXITCODE){throw 'GLSL recon21'}
glslc -O -mfmt=c recon20.comp -o recon20.inc
if($LASTEXITCODE){throw 'GLSL RD20'}
glslc -O -mfmt=c recon19.comp -o recon19.inc
if($LASTEXITCODE){throw 'GLSL RD19'}
glslc -O -DRD18 -mfmt=c multi.comp -o multi18.inc
if($LASTEXITCODE){throw 'GLSL RD18'}
glslc -O -DRD18 -DRD26 -mfmt=c multi.comp -o multi26.inc
if($LASTEXITCODE){throw 'GLSL RD26'}
glslc -O -mfmt=c multi.comp -o multi.inc
if($LASTEXITCODE){throw 'GLSL multi'}
glslc -O -mfmt=c resident.comp -o resident.inc
if($LASTEXITCODE){throw 'GLSL resident'}
glslc -O -mfmt=c bounds.comp -o bounds.inc
if($LASTEXITCODE){throw 'GLSL bounds'}
glslc -O -mfmt=c field.comp -o field.inc
if($LASTEXITCODE){throw 'GLSL field'}
glslc -O -mfmt=c motion.comp -o motion.inc
if($LASTEXITCODE){throw 'GLSL'}
glslc -O -DNARROW -mfmt=c lattice.comp -o lattice16.inc
if($LASTEXITCODE){throw 'GLSL lattice16'}
glslc -O -mfmt=c lattice.comp -o lattice.inc
if($LASTEXITCODE){throw 'GLSL lattice'}
glslc -O -mfmt=c filters.comp -o filters.inc
if($LASTEXITCODE){throw 'GLSL filters'}
glslc --target-env=vulkan1.1 -O -mfmt=c wave.comp -o wave.inc
if($LASTEXITCODE){throw 'GLSL subgroup'}
glslc -O -mfmt=c tz.comp -o tz.inc
if($LASTEXITCODE){throw 'GLSL TZ'}
$cpp='src/source/Lib/CommonLib/MCTF.cpp'
$code=Get-Content $cpp -Raw
$point=$code.IndexOf('void MotionSearch::motionEstimationLumaJobs(')
if($point -lt 0){throw 'VVenC revision mismatch'}
$point=$code.IndexOf('  if( m_threadPool )',$point)
$code=$code.Insert($point,(Get-Content hook.inc -Raw)+"`n")
Set-Content $cpp -Value ('#include "gpu.hpp"'+"`n"+$code) -Encoding utf8NoBOM
. ./instrument.ps1
. ./candidates.ps1
. ./raster.ps1
. ./filters.ps1
. ./overlap.ps1
. ./coop.ps1
. ./pool16.ps1
. ./hot171.ps1
. ./subpel172.ps1
. ./lotes173.ps1
. ./rd18.ps1
. ./recon19.ps1
. ./recon21.ps1
. ./recon22.ps1
. ./mctf23.ps1
. ./overlap24.ps1
. ./rd26.ps1
. ./rd27.ps1
. ./rd30.ps1
Add-Content src/CMakeLists.txt -Value @'
find_package(Vulkan REQUIRED)
target_include_directories(vvenc PRIVATE "${CMAKE_SOURCE_DIR}/..")
target_link_libraries(vvenc PRIVATE Vulkan::Vulkan)
target_compile_features(vvenc PRIVATE cxx_std_17)
include("${CMAKE_SOURCE_DIR}/../native.cmake")
'@
$vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64'
$env:VSLANG='1033'
cmake -G Ninja -S src -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF
if($LASTEXITCODE){throw 'CMake'}
# Rebuild every translation unit. Localized MSVC include diagnostics can leave
# Ninja's dependency graph incomplete when shared profiler structures change.
cmake --build build --clean-first --target vulkanvvc vulkanvvc_studio -j 12
if($LASTEXITCODE){throw 'Build'}
} finally {
    Pop-Location
}

