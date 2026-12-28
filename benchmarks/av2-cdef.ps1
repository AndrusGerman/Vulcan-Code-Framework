#requires -Version 7.0
# Run in an x64 Visual Studio developer shell after configuring the project.
param(
    [string]$BuildDirectory="$PSScriptRoot/../build",
    [string]$Baseline='2eebd52',
    [string]$Candidate="$PSScriptRoot/../shaders/av2_cdef_luma.comp"
)
$ErrorActionPreference='Stop'
$dir=(Resolve-Path -LiteralPath $BuildDirectory).Path
if(!(Test-Path -LiteralPath "$dir/generated/search.inc")){throw 'Configure VKCF first'}
if(!$env:VULKAN_SDK){throw 'Vulkan SDK required'}
if($Baseline -notmatch '^[0-9a-fA-F]{7,40}$'){throw 'Baseline must be a local commit hash'}
$ref=git -C "$PSScriptRoot/.." show "${Baseline}:shaders/av2_cdef_luma.comp"
if($LASTEXITCODE){throw 'Missing reference shader'}
$ref|Set-Content -LiteralPath "$dir/cdef_reference.comp" -Encoding utf8NoBOM
function Build-CdefShader([string]$file,[string]$out){
    & glslc.exe --target-env=vulkan1.1 -O $file -o $out
    if($LASTEXITCODE){throw "Shader build failed ($file)"}
    & spirv-val.exe --target-env vulkan1.1 $out
    if($LASTEXITCODE){throw "Invalid SPIR-V ($out)"}
}
Build-CdefShader "$dir/cdef_reference.comp" "$dir/cdef_reference.spv"
Build-CdefShader $Candidate "$dir/cdef_candidate.spv"
& cl.exe /nologo /std:c++20 /EHsc /O2 /DNOMINMAX "/I$dir/generated" "/I$env:VULKAN_SDK/Include" `
    "$PSScriptRoot/cdef_bench.cpp" "/Fo$dir/cdef_bench.obj" "/Fe$dir/cdef_bench.exe" `
    /link "/LIBPATH:$env:VULKAN_SDK/Lib" vulkan-1.lib *> "$dir/cdef_build.log"
if($LASTEXITCODE){Get-Content "$dir/cdef_build.log" -Tail 12;throw 'Benchmark build failed'}
Push-Location $dir
try{
    $rows=& ./cdef_bench.exe cdef_reference.spv cdef_candidate.spv
    if($LASTEXITCODE){throw 'CDEF mismatch or runtime failure'}
    $rows|ConvertFrom-Csv
}finally{Pop-Location}
