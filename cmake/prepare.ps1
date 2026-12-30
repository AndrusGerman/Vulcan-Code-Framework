#requires -Version 7.0
param([Parameter(Mandatory)][string]$Generated)
$ErrorActionPreference="Stop"
$root=Split-Path -Parent $PSScriptRoot
$tar=Join-Path $root 'third_party/vvenc/vvenc.tar'
if((Get-FileHash -LiteralPath $tar).Hash -ne '8700533BE23C373F55FA72BE0267D72F920CE22FECBBA18E9394A2E2A44C4B26'){throw 'VVenC archive mismatch'}
New-Item -ItemType Directory -Force -Path $Generated | Out-Null
Push-Location $Generated
try {
Copy-Item "$root/compute/filters/cov17.hpp","$root/shaders/*","$root/codecs/vvc/patches/*" -Destination $Generated -Force
if(!(Test-Path src)){New-Item -ItemType Directory src | Out-Null}
tar -xf $tar -C src
if($LASTEXITCODE){throw 'tar'}
glslc --target-env=vulkan1.1 -O -mfmt=c blocks.comp -o blocks.inc
if($LASTEXITCODE){throw 'GLSL blocks'}
glslc --target-env=vulkan1.1 -O -mfmt=c search.comp -o search.inc
if($LASTEXITCODE){throw 'GLSL search'}
glslc --target-env=vulkan1.1 -O -mfmt=c av2_field.comp -o av2_field.inc
if($LASTEXITCODE){throw 'GLSL AV2 field'}
glslc --target-env=vulkan1.1 -O -mfmt=c -DVKCF_CHROMA=1 av2_cdef_luma.comp -o av2_cdef_uv.inc
if($LASTEXITCODE){throw 'GLSL AV2 CDEF UV'}
glslc --target-env=vulkan1.1 -O -mfmt=c av2_cdef_luma.comp -o av2_cdef_luma.inc
if($LASTEXITCODE){throw 'GLSL AV2 CDEF luma'}
glslc --target-env=vulkan1.1 -O -mfmt=c av2_lr.comp -o av2_lr.inc
if($LASTEXITCODE){throw 'GLSL AV2 LR probe'}
glslc --target-env=vulkan1.1 -O -mfmt=c av2_tpl.comp -o av2_tpl.inc
if($LASTEXITCODE){throw 'GLSL AV2 TPL'}
glslc --target-env=vulkan1.1 -O -mfmt=c -DVKCF_TPL_FINAL=1 av2_tpl.comp -o av2_tpl_final.inc
if($LASTEXITCODE){throw 'GLSL AV2 TPL prediction'}
glslc --target-env=vulkan1.1 -O -mfmt=c av2_tpl32.comp -o av2_tpl32.inc
if($LASTEXITCODE){throw 'GLSL AV2 TPL 32x32'}
glslc --target-env=vulkan1.1 -O -mfmt=c av2_tip.comp -o av2_tip.inc
if($LASTEXITCODE){throw 'GLSL AV2 TIP'}
glslc --target-env=vulkan1.1 -O -mfmt=c av2_tip_pack.comp -o av2_tip_pack.inc
if($LASTEXITCODE){throw 'GLSL AV2 TIP reduction'}
glslc --target-env=vulkan1.1 -O -mfmt=c av2_tip8.comp -o av2_tip8.inc
if($LASTEXITCODE){throw 'GLSL AV2 TIP8'}
glslc --target-env=vulkan1.1 -O -mfmt=c av2_refinemv.comp -o av2_refinemv.inc
if($LASTEXITCODE){throw 'GLSL AV2 refineMV'}
glslc --target-env=vulkan1.1 -O -mfmt=c av2_joint.comp -o av2_joint.inc
if($LASTEXITCODE){throw 'GLSL AV2 joint strengths'}
glslc --target-env=vulkan1.1 -O -mfmt=c av2_screen.comp -o av2_screen.inc
if($LASTEXITCODE){throw 'GLSL AV2 screen'}
glslc --target-env=vulkan1.1 -O -mfmt=c av2_half.comp -o av2_half.inc
if($LASTEXITCODE){throw 'GLSL AV2 half-pel'}
glslc --target-env=vulkan1.1 -O -mfmt=c av2_center.comp -o av2_center.inc
if($LASTEXITCODE){throw 'GLSL AV2 center'}
glslc --target-env=vulkan1.1 -O -mfmt=c av2_cdef_fused.comp -o av2_cdef_fused.inc
if($LASTEXITCODE){throw 'GLSL AV2 CDEF fused'}
glslc --target-env=vulkan1.1 -O -mfmt=c av2_cdef.comp -o av2_cdef.inc
if($LASTEXITCODE){throw 'GLSL AV2 CDEF'}
glslc --target-env=vulkan1.1 -O -mfmt=c -DVKCF_GDF_APPLY=1 av2_gdf.comp -o av2_gdf_apply.inc
if($LASTEXITCODE){throw 'GLSL AV2 GDF apply'}
glslc --target-env=vulkan1.1 -O -mfmt=c av2_gdf.comp -o av2_gdf.inc
if($LASTEXITCODE){throw 'GLSL AV2 GDF'}
glslc --target-env=vulkan1.1 -O -mfmt=c av2_temporal.comp -o av2_temporal.inc
if($LASTEXITCODE){throw 'GLSL AV2 temporal'}
glslc --target-env=vulkan1.1 -O -mfmt=c av2_dip.comp -o av2_dip.inc
if($LASTEXITCODE){throw 'GLSL AV2 DIP'}
glslc --target-env=vulkan1.1 -O -mfmt=c av2_open_me.comp -o av2_open_me.inc
if($LASTEXITCODE){throw 'GLSL AV2 open loop'}
glslc --target-env=vulkan1.1 -O -mfmt=c unpack.comp -o unpack.inc
if($LASTEXITCODE){throw 'GLSL unpack'}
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

# Preserve upstream standalone flags (in particular MSVC /GL) in this directory.
# Build just the patched library. The framework owns applications and tests.
$cm=Get-Content src/CMakeLists.txt -Raw
$cm=$cm.Substring(0,$cm.IndexOf('add_subdirectory( "source/App/vvencapp" )'))
$cm=$cm.Replace('${CMAKE_SOURCE_DIR}/cmake/modules','${CMAKE_CURRENT_SOURCE_DIR}/cmake/modules').Replace('if( NOT CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR )','if(FALSE)')
Set-Content src/CMakeLists.txt -Value $cm -Encoding utf8NoBOM
} finally { Pop-Location }
