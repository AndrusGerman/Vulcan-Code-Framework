param([Parameter(Mandatory)][string]$Video,[int]$Inicio=0)
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$ff=Join-Path $PSScriptRoot 'ffmpeg/bin/ffmpeg.exe'
function Measure-VideoRoute([string]$Route,[string]$Chain,[bool]$Native){
    $device=if($Native){'vulkan=vk:NVIDIA'}else{'vulkan=vk:NVIDIA,disable_multiplane=1'}
    $hw=if($Native){'vulkan','-hwaccel_device','vk','-hwaccel_output_format','vulkan'}else{'cuda','-hwaccel_output_format','cuda'}
    $lines=& $ff -nostdin -hide_banner -loglevel error -init_hw_device $device -filter_hw_device vk -hwaccel @hw -ss $Inicio -i $Video -map 0:v:0 -an -sn -frames:v 4 -vf $Chain -f hash -hash sha256 - 2>&1
    $ok=$LASTEXITCODE -eq 0
    [pscustomobject]@{route=$Route;ok=$ok;result=($lines|Select-Object -First 1).ToString()}
}
$results=@(
    Measure-VideoRoute 'NVDEC' 'hwdownload,format=p010le' $false
    Measure-VideoRoute 'CUDA-Vulkan-direct' 'hwmap=derive_device=vulkan:mode=read+direct,hflip_vulkan,hflip_vulkan,hwdownload,format=p010le' $false
    Measure-VideoRoute 'CUDA-Vulkan' 'hwupload,hflip_vulkan,hflip_vulkan,hwdownload,format=p010le' $false
    Measure-VideoRoute 'CUDA-RAM-Vulkan' 'hwdownload,format=p010le,hwupload,hflip_vulkan,hflip_vulkan,hwdownload,format=p010le' $false
    Measure-VideoRoute 'Vulkan Video' 'hwdownload,format=p010le' $true
)
foreach($r in $results){
    $r|Add-Member -NotePropertyName matchesNVDEC -NotePropertyValue ($r.ok -and $r.result -eq $results[0].result)
}
$results|ConvertTo-Json
if(!$results[0].ok -or ($results|Where-Object {$_.ok -and $_.result -ne $results[0].result})){throw 'Referencia ausente o muestras distintas'}
