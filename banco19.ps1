# PowerShell 7. Compare inter RD paths with the same preset, QP and thread count.
param(
  [Parameter(Mandatory)][string]$Entrada,
  [Parameter(Mandatory)][string]$Directorio,
  [ValidateRange(0,2147483647)][int]$Inicio=0,
  [ValidateRange(1,86400)][int]$Segundos=5,
  [ValidateRange(2,64)][int]$Hilos=8,
  [ValidateSet(2,3)][int]$Nivel=2,
  [ValidateRange(0,63)][int]$QP=30,
  [switch]$Rapido,
  [switch]$Auditar,
  [switch]$Calidad
)
$ErrorActionPreference='Stop'
$src=(Resolve-Path -LiteralPath $Entrada).Path
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
$ff=Join-Path $PSScriptRoot 'ffmpeg.exe'
if(!(Test-Path $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
if(!(Test-Path $ff)){$ff=Join-Path $PSScriptRoot 'ffmpeg/bin/ffmpeg.exe'}
if($Calidad){. (Join-Path $PSScriptRoot 'medir-calidad.ps1')}
$folder=(New-Item -ItemType Directory -Path $Directorio).FullName
$batch=if($Nivel -eq 3){2048}else{1024}
$common=@('--modo','vulkan','--nivel17',"$Nivel",'--qp',"$QP",'--inicio',"$Inicio",'--segundos',"$Segundos",'--hilos',"$Hilos",'--sin-perfil','--lotes173',"$batch",'--dmvr','2048')
$cases=[ordered]@{rd18=@('--rd18');rd19=@('--rd19')}
if($Rapido){$cases.rapido=@('--rd19-rapido')}
if($Auditar){
    $cases.auditar=@('--auditar19')
    if($Rapido){$cases.auditarRapido=@('--auditar19','--rd19-rapido')}
}
$runs=@{}
Push-Location $folder
try{
    foreach($id in $cases.Keys){
        $flags=$cases[$id]
        & $exe $src "$folder/$id.mkv" @flags @common *> "$id.log"
        if($LASTEXITCODE){throw "Error en $id. Consulta $folder/$id.log"}
        $v=(Get-Content -LiteralPath "$id.json" -Raw|ConvertFrom-Json).runs[-1]
        $runs[$id]=$v
        if(!$v.frames -or !$v.sha256 -or $v.multi.errors -or $v.multi.dropped -or $v.pool16.parked -ne $v.pool16.continued -or $v.stripes.errors -or $v.rd18.errors){throw "Resultado incompleto en $id"}
        if($v.frames -ne $runs.rd18.frames){throw "Faltan fotogramas en $id"}
        if($id -eq 'rd18'){continue}
        $r=$v.rd19
        if(!$r -or $r.errors){throw "Error en RD 19 en $id"}
        if(!$r.matches){Write-Warning "Sin coincidencias de GPU en $id. Prueba un corte con movimiento bajo y bloques inter."}
        if($id -like 'auditar*' -and $r.checked -ne (3*$r.matches+$r.reuse)){throw "Auditoría incompleta en $id"}
        $ref=if($id -like '*rapido'){'rapido'}else{'rd18'}
        if($v.sha256 -ne $runs[$ref].sha256){throw "Vídeo distinto entre $id y $ref"}
    }
    $rows=foreach($id in $cases.Keys){
        $v=$runs[$id];$r=$v.rd19;$q=$null
        if($Calidad -and $id -notlike 'auditar*'){
            $model=if($v.width -ge 3840){'vmaf_4k_v0.6.1'}else{'vmaf_v0.6.1'}
            $q=Get-QualityMetrics $id "$folder/$id.mkv" $v.frames $model
            $q|ConvertTo-Json|Set-Content "$id-quality.json"
        }
        [pscustomobject]@{perfil=$id;fotogramas=$v.frames;fps_total=1000*$v.frames/$v.wall_ms;fps_sin_inicio=$v.steady_fps;
            total_ms=$v.wall_ms;envios=$r.submissions;teselas=$r.tiles;aciertos=$r.matches;rechazos=$r.rejected;tardios=$r.late;
            reutilizados=$r.reuse;omitidos=$r.fast;verificados=$r.checked;errores=$r.errors;esperas=$r.waits;
            subida=$r.upload;descarga=$r.download;ahorro=$r.saved;bytes=$v.video_bytes;vmaf=$q.VMAF;psnr=$q.PSNR;ssim=$q.SSIM;sha256=$v.sha256}
    }
    $rows|Export-Csv -LiteralPath "$folder/comparativa19.csv"
    $rows
}finally{Pop-Location}
