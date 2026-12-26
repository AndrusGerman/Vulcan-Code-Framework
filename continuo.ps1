param(
    [Parameter(Mandatory)][string]$Entrada,
    [Parameter(Mandatory)][string]$Salida,
    [int]$Inicio=0,
    [int]$Segundos=60,
    [int]$Cuota=16,
    [int]$Hilos=8
)
$ErrorActionPreference='Stop'
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path -LiteralPath $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
if($Segundos -lt 1 -or $Cuota -lt 0){throw 'Duracion o cuota no valida'}
$json=[IO.Path]::ChangeExtension($Salida,'.json')
if((Test-Path -LiteralPath $Salida) -or (Test-Path -LiteralPath $json)){throw 'Elige un destino nuevo'}
& $exe $Entrada $Salida --modo comparar --inicio $Inicio --segundos $Segundos --hilos $Hilos --qp 30 --sin-perfil --continuo $Cuota --repetir 1
if($LASTEXITCODE){throw "Error del conversor $LASTEXITCODE"}
$r=Get-Content -LiteralPath $json -Raw|ConvertFrom-Json
$a,$b=$r.runs
if(!$r.identical -or $a.sha256 -ne $b.sha256 -or $a.frames -ne $b.frames -or
   $b.overlap.sao_yield -ne $b.overlap.sao_resume -or !$b.continuous.dispatch_total){
    throw 'Diferencia en el flujo o trabajo incompleto'
}
[pscustomobject]@{
    Frames=$a.frames;SIMD_s=$a.wall_ms/1000;Continuo_s=$b.wall_ms/1000
    Speedup=$a.wall_ms/$b.wall_ms;Dispatch=$b.continuous.dispatch_total
    FrameBatches=$b.continuous.frame_dispatch;TZHelp=$b.continuous.tz_help
    DMVRHelp=$b.continuous.dmvr_help;SHA256=$a.sha256
}
