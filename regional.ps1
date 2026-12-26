param(
 [Parameter(Mandatory)][string]$Entrada,
 [Parameter(Mandatory)][string]$Directorio,
 [int]$Inicio=0,[int]$Segundos=60,[int]$Hilos=8,
 [int]$Rondas=1
)
$ErrorActionPreference='Stop'
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path -LiteralPath $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
if($Segundos -lt 1 -or $Rondas -lt 1){throw 'Duracion o rondas incorrectas'}
New-Item -ItemType Directory -Force -Path $Directorio|Out-Null
$hash=$null
foreach($test in 'par','control'){
 $base=Join-Path $Directorio $test
 foreach($ext in '.json','.mkv','.log','.csv','.html'){
    if(Test-Path -LiteralPath ($base+$ext)){throw 'Usa un destino nuevo'}
 }
 $argsMode=if($test -eq 'par'){@('--modo','comparar','--regional')}else{@('--modo','cpu','--regional-cpu')}
 & $exe $Entrada "$base.mkv" @argsMode --inicio $Inicio --segundos $Segundos --hilos $Hilos --qp 30 --sin-perfil --repetir $Rondas *> "$base.log"
 if($LASTEXITCODE){Get-Content "$base.log" -Tail 8;throw "Error en $test"}
 $r=Get-Content "$base.json" -Raw|ConvertFrom-Json
 if($test -eq 'par' -and !$r.identical){throw 'Comparacion incorrecta'}
 foreach($v in $r.runs){
    if(!$v.sha256 -or ($hash -and $hash -ne $v.sha256) -or $v.regional.errors){throw "Paridad incorrecta en $test"}
    $hash=$v.sha256
    $mode=if($test -eq 'control'){'Control'}elseif($v.regional.device){'Regional'}else{'SIMD'}
    [pscustomobject]@{Motor=$mode;Frames=$v.frames;Segundos=$v.wall_ms/1000;Envios=$v.gpu.batches;Predicciones=$v.regional.hits;Hash=$hash}
 }
}
