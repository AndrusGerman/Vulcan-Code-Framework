param(
    [Parameter(Mandatory)][string]$Entrada,
    [Parameter(Mandatory)][string]$Directorio,
    [int]$Inicio=0,[int]$Segundos=60,[int]$Hilos=8,
    [ValidateSet('pool16','intensivo16','rapido16','sprint16')][string]$Motor='pool16',
    [int]$Rondas=2,[switch]$Auditar,[switch]$Calidad
)
$ErrorActionPreference='Stop'
if($Segundos -lt 1 -or $Inicio -lt 0 -or $Rondas -lt 1 -or $Hilos -lt 1){throw 'Parámetros de prueba incorrectos'}
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path -LiteralPath $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
$source=(Resolve-Path -LiteralPath $Entrada).Path
if($Calidad){
    $ff=Join-Path $PSScriptRoot 'ffmpeg.exe'
    if(!(Test-Path -LiteralPath $ff)){$ff=Join-Path $PSScriptRoot 'ffmpeg/bin/ffmpeg.exe'}
    if(!(Test-Path -LiteralPath $ff)){throw 'Falta FFmpeg para calcular VMAF'}
    . (Join-Path $PSScriptRoot 'medir-calidad.ps1')
    $src=$source
}
$dest=(New-Item -ItemType Directory -Path $Directorio).FullName
function Invoke-PoolPass([string]$Variant,[int]$Round,[int]$Seconds){
    $name="$Variant-$Round"
    $flags=switch($Variant){
        'cpu' {@('--modo','cpu','--regional-cpu')}
        'auditoria' {@('--modo','comparar','--verificar-pool16')}
        default {@('--modo','vulkan',"--$Variant")}
    }
    & $exe $source "$dest/$name.mkv" @flags --inicio $Inicio --segundos $Seconds --hilos $Hilos --qp 30 --sin-perfil *> "$dest/$name.log"
    if($LASTEXITCODE){throw "Error en $dest/$name.log"}
    $r=Get-Content "$dest/$name.json" -Raw|ConvertFrom-Json
    $v=$r.runs[-1]
    $p=$v.pool16
    if(!$v.frames -or !$v.sha256){throw "Resultado incompleto en $name"}
    if($Variant -ne 'cpu'){
        if(!$v.sync15.shared_device -or !$p.contexts -or $p.parked -ne $p.continued -or
           $p.migrated -gt $p.continued -or $v.multi.errors -or $v.tz_gpu.errors -or
           $v.sync15.copies+$v.multi.submissions+$v.autonomous.tz_batches+$v.autonomous.copy_batches -ne $v.gpu.batches){
           throw "Sincronización incorrecta en $name"
        }
        if($Variant -eq 'auditoria' -and (!$r.identical -or !$v.autonomous.tz_checked -or
           $v.autonomous.tz_checked -ne $v.autonomous.tz_candidates -or !$p.continued)){throw "Auditoría en $name"}
        if($Variant -in 'rapido16','sprint16' -and !($p.shortcuts+$p.merge+$p.splits)){throw 'Sin decisiones rápidas'}
    }
    [pscustomobject]@{
        Ronda=$Round;Motor=$Variant;Frames=$v.frames;Ms=$v.wall_ms;FPS=$v.fps;Bytes=$v.video_bytes
        TrabajosPico=$p.max_groups;BloquesPico=$p.peak_map_blocks;CTUPico=$p.peak_pending
        Reanudadas=$p.continued;Migradas=$p.migrated;SAD=$p.reused;TZ=$v.autonomous.tz_grids
        Mapas=$v.multi.submissions;Atajos=$p.shortcuts;Merge=$p.merge;Splits=$p.splits;Hash=$v.sha256
    }
}
$rows=@()
if($Auditar){$rows+=Invoke-PoolPass 'auditoria' 0 ([Math]::Min(2,$Segundos))}
$hash=$null
for($ronda=1;$ronda -le $Rondas;$ronda++){
    $orden=if($ronda%2){@('cpu',$Motor)}else{@($Motor,'cpu')}
    foreach($m in $orden){
        $v=Invoke-PoolPass $m $ronda $Segundos
        if(!$hash){$hash=$v.Hash;$frames=$v.Frames}
        if($v.Frames -ne $frames -or ($m -notin 'rapido16','sprint16' -and $v.Hash -ne $hash)){throw "Diferencia en $m $ronda"}
        $rows+=$v
        $rows|Export-Csv "$dest/resultados.csv"
    }
}
$cpu=($rows|Where-Object Motor -eq cpu|Measure-Object Ms -Sum).Sum
$gpu=($rows|Where-Object Motor -eq $Motor|Measure-Object Ms -Sum).Sum
if($Calidad){
    # Run quality evaluation after the last timed pass.
    Push-Location $dest
    try{
        $quality=foreach($m in 'cpu',$Motor){
            $json=Get-Content "$m-1.json" -Raw|ConvertFrom-Json
            $video=$json.runs[-1]
            $count=[Math]::Min(192,[int]$video.frames)
            $model=if($video.width -ge 3840){'vmaf_4k_v0.6.1'}else{'vmaf_v0.6.1'}
            $q=Get-QualityMetrics "calidad-$m" "$m-1.mkv" $count $model
            [pscustomobject]@{Motor=$m;Muestra=$count;Modelo=$model;VMAF=$q.VMAF;SSIM=$q.SSIM;PSNR=$q.PSNR}
        }
        $quality|Export-Csv calidad.csv
        $quality|Format-Table
    }finally{Pop-Location}
}
$rows|Format-Table Motor,Ronda,Frames,Ms,FPS,Bytes,TZ,Migradas
"Variación de FPS {0:N2} %. Coincidencia exigida con CPU regional = {1}" -f (100*($cpu/$gpu-1)),($Motor -notin 'rapido16','sprint16')
