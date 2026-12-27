param([Parameter(Mandatory)][string[]]$Video,[Parameter(Mandatory)][string]$Destino,[ValidateRange(1,64)][int]$Hilos=8)
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
. "$PSScriptRoot/medir-calidad.ps1"
$ff=Join-Path $PSScriptRoot 'ffmpeg.exe'
if(!(Test-Path $ff)){$ff=Join-Path $PSScriptRoot 'ffmpeg/bin/ffmpeg.exe'}
$paths=@(foreach($file in $Video){(Resolve-Path -LiteralPath $file).Path})
$dir=(Resolve-Path -LiteralPath $Destino).Path
Push-Location -LiteralPath $dir
try{
    $rows=Get-Content pasadas.json -Raw|ConvertFrom-Json
    $cache=@{}
    foreach($r in $rows){
        $id=$r.Id
        if($id -notmatch '^clip(\d+)-pass[0-3]$'){throw 'Identificador no valido'}
        $src=$paths[[int]$Matches[1]]
        if([IO.Path]::GetFileName($src) -ne $r.Video){throw "Orden de entradas incorrecto en $id"}
        $Inicio=$r.Inicio
        $run=(Get-Content "$id.json" -Raw|ConvertFrom-Json).runs[0]
        $model=if($run.width -gt 1920){'vmaf_4k_v0.6.1'}else{'vmaf_v0.6.1'}
        $key="$src|$Inicio|$($r.SHA256)"
        if(!$cache.ContainsKey($key)){
            Write-Host "$id $model"
            $cache[$key]=Get-QualityMetrics $id "$dir/$id.mkv" $r.Frames $model
        }
        $r|Add-Member -NotePropertyMembers @{Modelo=$model;VMAF=$cache[$key].VMAF;PSNR=$cache[$key].PSNR;SSIM=$cache[$key].SSIM}
    }
    $rows|ConvertTo-Json -Depth 4|Set-Content escenas523.json -Encoding UTF8
    $json=($rows|ConvertTo-Json -Depth 4 -Compress).Replace('<','\u003c')
    (Get-Content "$PSScriptRoot/escenas.html" -Raw -Encoding UTF8).Replace('__ROWS__',$json)|Set-Content escenas523.html -Encoding UTF8
    $rows|Export-Csv escenas523.csv -NoTypeInformation -Encoding UTF8
}finally{Pop-Location}
