#requires -Version 7.0
[CmdletBinding()]
param(
 [Parameter(Mandatory)][string]$Entrada,
 [Parameter(Mandatory)][string]$Directorio,
 [ValidateRange(0,9999999)][int]$Inicio=0,
 [ValidateRange(1,86400)][int]$Segundos=60,
 [ValidateRange(1,5)][int]$Rondas=1,
 [ValidateRange(2,64)][int]$Hilos=8,
 [ValidateRange(0,63)][int]$QP=30,
 [switch]$RD25,[switch]$Auditar,[switch]$Calidad,[switch]$Control24
)
$ErrorActionPreference='Stop'
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path -LiteralPath $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
$src=(Resolve-Path -LiteralPath $Entrada).Path
$ff=Join-Path $PSScriptRoot 'ffmpeg.exe'
if(!(Test-Path -LiteralPath $ff)){$ff=Join-Path $PSScriptRoot 'ffmpeg/bin/ffmpeg.exe'}
if($Calidad){. "$PSScriptRoot/medir-calidad.ps1"}
$dir=(New-Item -ItemType Directory -Path $Directorio).FullName
$common=@('--inicio',$Inicio,'--segundos',$Segundos,'--hilos',$Hilos,'--qp',$QP,'--preset','faster','--flujo','--sin-perfil')
$profiles=@('CPU','MCTF25')
if($Control24){$profiles+='MCTF24'}
if($RD25){$profiles+=@('RD22','RD25')}
$rows=@()
Push-Location -LiteralPath $dir
try{
    for($i=1;$i -le $Rondas;$i++){
        if($i -gt 1){[array]::Reverse($profiles)}
        $round=$profiles
        if($Auditar -and $i -eq $Rondas){$round+='Auditar25'}
        foreach($name in $round){
            $id="$name-$i"
            $flags=if($name -eq 'CPU'){@('--modo','cpu')}else{@('--modo','vulkan',"--$($name.ToLowerInvariant())")}
            if($name -eq 'RD22'){$flags+=@('--nivel17',2,'--lotes173',1024,'--dmvr',2048)}
            & $exe $src "$dir/$id.mkv" @common @flags *> "$id.log"
            if($LASTEXITCODE){throw "Error en $id. Revisa $dir/$id.log"}
            $report=Get-Content -LiteralPath "$id.json" -Raw|ConvertFrom-Json
            if($report.fallback25){throw "Conversión recuperada por CPU en $id. Se excluye de la comparación."}
            $v=$report.runs[-1];$m=$v.mctf23;$a=$v.overlap24;$q=$v.async25
            if($name -match '25$|24$'){
                if(!$m.refs -or !$a -or $a.prefetched -ne ($a.consumed+$a.discarded)){throw "MCTF incompleto en $id"}
                if($name -match '25$' -and (!$q -or $q.peak -gt 3 -or $q.vector_bytes -ne 12*$m.blocks)){throw "Cola o bytes no válidos en $id"}
            }
            if($name -eq 'Auditar25' -and (!$m.audit -or !$m.pixels -or $m.mv_diff -or $m.metric_diff -or $m.max_diff)){throw 'Auditoría fallida o sin mezcla'}
            if($name -like 'RD*' -and (!$v.rd19.submissions -or $v.rd19.errors)){throw "RD incompleto en $id"}
            $rows+=[pscustomobject]@{
                motor=$name;ronda=$i;version=$report.version;ancho=$v.width;inicio=$Inicio;cuadros=$v.frames
                total_ms=$v.wall_ms;fps=$v.fps;fps_sin_inicio=$v.steady_fps;bytes=$v.video_bytes;sha256=$v.sha256
                espera_ms=$m.wait_ms;envios=$m.submits;reinicios=$v.rd22.restarts25;aislado=$v.rd22.isolated25;pico=$q.peak;despachos=$m.dispatches;refs=$m.refs
                anticipadas=$a.prefetched;usadas=$a.consumed;listas=$a.ready;descartadas=$a.discarded
                diagonales_omitidas=$q.diagonals_saved;vectores_bytes_ahorrados=$q.vector_bytes_saved
                vmaf=$null;psnr=$null;ssim=$null
            }
            $rows | Export-Csv -LiteralPath pasadas.csv -Encoding utf8
        }
    }
    if(@($rows.cuadros|Sort-Object -Unique).Count -ne 1){throw 'Duraciones diferentes'}
    foreach($g in $rows|Group-Object {if($_.motor -like 'RD*'){'RD'}else{'SIMD'}}){
        if(@($g.Group.sha256|Sort-Object -Unique).Count -ne 1){throw "Diferencias en $($g.Name), revisa pasadas.csv"}
        if($Calidad){
            $r=$g.Group[0]
            $model=if($r.ancho -ge 3840){'vmaf_4k_v0.6.1'}else{'vmaf_v0.6.1'}
            $metrics=Get-QualityMetrics $g.Name "$($r.motor)-$($r.ronda).mkv" $r.cuadros $model
            foreach($row in $g.Group){$row.vmaf=$metrics.VMAF;$row.psnr=$metrics.PSNR;$row.ssim=$metrics.SSIM}
        }
    }
    $rows | Export-Csv -LiteralPath pasadas.csv -Encoding utf8
    $rows|Select-Object motor,ronda,fps,bytes,espera_ms,pico,usadas,listas,vmaf
}finally{Pop-Location}
