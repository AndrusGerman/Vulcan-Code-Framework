#requires -Version 7.0
[CmdletBinding()]
param(
 [Parameter(Mandatory)][string]$Entrada,
 [Parameter(Mandatory)][string]$Directorio,
 [ValidateRange(0,9999999)][int]$Inicio=0,
 [ValidateRange(1,86400)][int]$Segundos=4,
 [ValidateRange(1,5)][int]$Rondas=2,
 [ValidateRange(1,64)][int]$Hilos=8,
 [ValidateRange(0,63)][int]$QP=30,
 [ValidateSet(2,3)][int]$Nivel=2,
 [string]$Control23,
 [switch]$RD22,
 [switch]$Auditar
)
$ErrorActionPreference='Stop'
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path -LiteralPath $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
if(!$Control23){$Control23=$exe}
$inputPath=(Resolve-Path -LiteralPath $Entrada).Path
$dir=(New-Item -ItemType Directory -Path $Directorio).FullName
$common=@('--inicio',$Inicio,'--segundos',$Segundos,'--hilos',$Hilos,'--qp',$QP,'--preset','faster','--flujo','--sin-perfil')
$rd=@('--rd22','--nivel17',$Nivel,'--lotes173',1024,'--dmvr',2048)
if($Nivel -eq 2){$rd+=@('--fuerza20',3)}else{$rd[4]=2048}
function Invoke-Scene24([string]$Name,[int]$Round){
    $id="$Name-$Round"
    $cmd=if($Name -in 'MCTF23','Combo23'){$Control23}else{$exe}
    $opts=if($Name -eq 'CPU'){@('--modo','cpu')}else{@('--modo','vulkan')}
    if($Name -in 'RD22','Combo23','Combo24'){$opts+=$rd}
    if($Name -in 'Combo23','MCTF23'){$opts+='--mctf23'}
    if($Name -in 'Combo24','MCTF24'){$opts+='--mctf24'}
    if($Name -eq 'Auditoria'){$opts+='--auditar24'}
    & $cmd $inputPath "$dir/$id.mkv" @common @opts *> "$dir/$id.log"
    if($LASTEXITCODE){throw "Error en $id. Revisa $dir/$id.log"}
    $report=Get-Content -LiteralPath "$dir/$id.json" -Raw|ConvertFrom-Json
    $v=$report.runs[-1]; $m=$v.mctf23; $a=$v.overlap24
    if($Name -in 'MCTF23','MCTF24','Combo23','Combo24','Auditoria' -and !$m.refs){throw "Sin búsquedas MCTF en $id"}
    if($Name -in 'MCTF24','Combo24','Auditoria' -and (!$a -or $a.prefetched -ne ($a.consumed+$a.discarded))){throw "Contadores de anticipación de $id"}
    if($Name -eq 'Auditoria' -and (!$m.audit -or !$m.pixels -or $m.mv_diff -or $m.metric_diff -or $m.max_diff)){throw 'Auditoría fallida o sin mezcla'}
    [pscustomobject]@{
        motor=$Name;ronda=$Round;version=$report.version;ancho=$v.width;inicio=$Inicio;cuadros=$v.frames
        total_ms=$v.wall_ms;fps=$v.fps;fps_sin_inicio=$v.steady_fps;bytes=$v.video_bytes;sha256=$v.sha256
        espera_ms=$m.wait_ms;envios=$m.submits;despachos=$m.dispatches;refs=$m.refs;filtrados=$m.filtered
        candidatas=$a.prefetched;usadas=$a.consumed;listas=$a.ready;descartadas=$a.discarded
        mezclas_anticipadas=$a.planned_blends;mezclas_usadas=$a.reused_blends
        espera_busqueda_ms=$a.search_wait_ms;espera_mezcla_ms=$a.blend_wait_ms
        bloques=$m.blocks;muestras=$m.pixels;vecinos_gpu_ms=$m.neighbors_gpu_ms
    }
}
$rows=@()
$order=@('CPU','MCTF23','MCTF24')
if($RD22){$order+=@('RD22','Combo23','Combo24')}
for($r=1;$r -le $Rondas;$r++){
    if($r -gt 1){[array]::Reverse($order)}
    foreach($name in $order){
        $rows+=Invoke-Scene24 $name $r
        $rows | Export-Csv -LiteralPath "$dir/pasadas.csv" -Encoding utf8
    }
}
if($Auditar){$rows+=Invoke-Scene24 'Auditoria' 1}
$rows | Export-Csv -LiteralPath "$dir/pasadas.csv" -Encoding utf8
foreach($group in $rows|Group-Object {if($_.motor -in 'Combo23','Combo24','RD22'){'RD22'}else{'SIMD'}}){
    if(@($group.Group.sha256|Sort-Object -Unique).Count -ne 1){throw "Diferencias en $($group.Name), revisa pasadas.csv"}
}
$rows|Select-Object motor,ronda,fps,espera_ms,envios,usadas,listas,mezclas_usadas
