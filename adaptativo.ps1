param(
 [Parameter(Mandatory)][string]$Entrada,
 [Parameter(Mandatory)][string]$Directorio,
 [int]$Inicio=0,[int]$Segundos=60,[int]$Hilos=8,
 [int]$Cuota=8,[int[]]$Etapas=@(15)
)
$ErrorActionPreference='Stop'
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path -LiteralPath $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
if($Segundos -lt 1 -or $Cuota -lt 0){throw 'Duracion o cuota incorrecta'}
New-Item -ItemType Directory -Force -Path $Directorio|Out-Null
$hash=$null
foreach($m in $Etapas){
 $base=Join-Path $Directorio "m$m"
 foreach($ext in '.json','.mkv','.log','.csv','.html'){
    if(Test-Path -LiteralPath ($base+$ext)){throw 'Usa un destino nuevo'}
 }
 & $exe $Entrada "$base.mkv" --modo comparar --inicio $Inicio --segundos $Segundos --hilos $Hilos --qp 30 --sin-perfil --adaptativo $Cuota --etapas $m --repetir 1 *> "$base.log"
 if($LASTEXITCODE){Get-Content "$base.log" -Tail 8;throw "Error en etapa $m"}
 $r=Get-Content "$base.json" -Raw|ConvertFrom-Json
 $a,$b=$r.runs
 if(!$r.identical -or $a.sha256 -ne $b.sha256 -or ($hash -and $hash -ne $a.sha256) -or
    $a.frames -ne $b.frames -or $b.overlap.sao_yield -ne $b.overlap.sao_resume -or
    $b.adaptive.mask -ne $m -or $b.adaptive.complete_grids -ne $b.tz_gpu.grids){
    throw "Paridad o contadores incorrectos en etapa $m"
 }
 $hash=$a.sha256
 [pscustomobject]@{Mask=$m;Frames=$a.frames;CPU=$a.wall_ms/1000;GPU=$b.wall_ms/1000
   TZ=$b.gpu.batches;DMVR=$b.filters.dmvr.batches;SAO=$b.filters.sao_all.batches
   Field=$b.continuous.frame_dispatch;Shared=$b.adaptive.shared_grids;Hash=$hash}
}
