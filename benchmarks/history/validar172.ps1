# PowerShell 7. Verify the encoder bitstream and every eligible Vulkan path.
param(
  [Parameter(Mandatory)][string]$Entrada,
  [Parameter(Mandatory)][string]$Directorio,
  [ValidateRange(0,2147483647)][int]$Inicio=0,
  [ValidateRange(1,600)][int]$Segundos=3,
  [ValidateRange(1,3)][int]$Nivel=2,
  [ValidateRange(1,64)][int]$Hilos=8,
  [ValidateRange(1,1000000)][int]$Cuota=1024,
  [ValidateRange(0,63)][int]$QP=30
)
$ErrorActionPreference='Stop'
$src=(Resolve-Path -LiteralPath $Entrada).Path
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
$folder=(New-Item -ItemType Directory -Path $Directorio).FullName
$common=@('--modo','vulkan','--nivel17',"$Nivel",'--qp',"$QP",'--inicio',"$Inicio",'--segundos',"$Segundos",'--hilos',"$Hilos",'--sin-perfil')
$gpu=@('--subpel',"$Cuota",'--dmvr',"$Cuota",'--tr8',"$Cuota",'--tr16',"$Cuota",'--tr32',"$Cuota")
$reference=$null
$rows=foreach($id in 'balance','ampliado','auditoria'){
  $options=@('--balance17')
  if($id -eq 'ampliado'){$options+=$gpu}
  if($id -eq 'auditoria'){$options=@('--auditar17')+$gpu}
  & $exe $src "$folder/$id.mkv" @options @common *> "$folder/$id.log"
  if($LASTEXITCODE){throw "Error en $id. Consulta $folder/$id.log"}
  $v=(Get-Content -LiteralPath "$folder/$id.json" -Raw|ConvertFrom-Json).runs[-1]
  if(!$v.subpel172 -or !$v.frames -or !$v.sha256 -or $v.multi.errors -or $v.multi.dropped -or $v.pool16.parked -ne $v.pool16.continued){throw "Resultado incorrecto en $id"}
  if(!$reference){$reference=$v}
  if($v.sha256 -ne $reference.sha256 -or $v.frames -ne $reference.frames -or $v.video_bytes -ne $reference.video_bytes){throw "Flujo distinto en $id"}
  foreach($k in 'dmvr','subpel','transform8','transform16','transform32'){
    $m=$v.filters.$k
    if(!$m){Write-Warning "Sin bloques compatibles con $k en $id";continue}
    if($m.errors -or !$m.values -or ($id -eq 'auditoria' -and $m.values -ne $m.checked)){throw "Validación fallida en $id para $k"}
    [pscustomobject]@{modo=$id;filtro=$k;trabajos=$m.jobs;envios=$m.batches;valores=$m.values;verificados=$m.checked;errores=$m.errors;fps_sin_inicio=$v.steady_fps;sha256=$v.sha256}
  }
}
if(!$rows){throw 'Sin actividad Vulkan'}
$rows | Export-Csv -LiteralPath "$folder/validacion.csv"
$rows
