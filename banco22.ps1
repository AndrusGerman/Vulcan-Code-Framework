# PowerShell 7. Compare inter RD paths with the same preset, QP and thread count.
param(
  [Parameter(Mandatory)][string]$Entrada,
  [Parameter(Mandatory)][string]$Directorio,
  [ValidateRange(0,2147483647)][int]$Inicio=0,
  [ValidateRange(1,86400)][int]$Segundos=5,
  [ValidateRange(2,64)][int]$Hilos=8,
  [ValidateSet(2,3)][int]$Nivel=2,
  [ValidateRange(0,63)][int]$QP=30,
  [ValidateRange(1,3)][int]$Fuerza=2,
  [switch]$Fijo,
  [switch]$Comparar19,
  [switch]$FFmpegCPU,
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
$cases=[ordered]@{rd18=@('--rd18')}
if($Comparar19){$cases.rd19=@('--rd19')}
$cases.rd21=@('--rd21','--fuerza20',"$Fuerza")
if($Fijo){$cases.rd21+='--fijo20'}
$cases.rd22=@('--rd22','--fuerza20',"$Fuerza")
if($Fijo){$cases.rd22+='--fijo20'}
if($Auditar){$cases.auditar=$cases.rd22+'--auditar22'}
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
        if($id -eq 'rd19'){
            if($v.sha256 -ne $runs.rd18.sha256){throw 'RD19 no equivale a RD18'}
            continue
        }
        if($id -eq 'rd21'){continue}
        $m=$v.rd20
        if(!$v.rd22 -or !$v.rd21 -or !$m -or ($m.bank_mask -band 3) -ne 3){throw 'Banco de memoria RD22 inactivo'}
        if(!$r.submissions){Write-Warning 'No hubo referencias completas elegibles para el mapa completo.'}
        # Each parent contributes one two-word tree record. Each winner has
        # three words. The residual shader returns SSE and packed 16-bit pixels.
        $z=$v.rd22
        $expected=[int64]12*$z.winners+[int64]8*$v.rd21.trees+[int64]12*$z.gpu_tu+[int64]2*$z.gpu_pixels
        if($r.download -ne $expected -or $z.gpu_tu -gt $r.submissions -or $z.materialized -gt $z.deferred -or
           $z.reference_hits -gt 2*$r.submissions -or $z.overlap_maps -gt $r.submissions){throw "Contabilidad incorrecta en $id"}
        if($id -eq 'auditar'){
            if($r.checked -ne (3*$r.matches+$r.reuse) -or $m.checked -ne (228*$r.submissions)){throw 'Auditoría incompleta'}
            if($v.rd21.checked_trees -ne 3*$r.submissions -or $v.rd21.checked -ne $v.rd21.replayed){throw 'Faltan comprobaciones de árboles o de reutilización'}
            if($v.rd22.checked_winners -ne 12*$r.submissions -or $v.rd22.verified_pixels -ne $v.rd22.gpu_pixels){throw 'Auditoría de ganadores o reconstrucción incompleta'}
            if($v.sha256 -ne $runs.rd22.sha256){throw 'La auditoría cambió el flujo de vídeo'}
        }
    }
    if($FFmpegCPU){
        $count=[int]$runs.rd22.frames
        $decoder=if($runs.rd22.decoder -eq 'libdav1d'){@('-c:v','libdav1d')}else{@()}
        & $ff -hide_banner -nostdin -loglevel verbose -nostats -progress cpu.progress -benchmark -ss $Inicio -threads 6 @decoder -i $src -map 0:v:0 -an -sn -dn -frames:v $count -fps_mode passthrough -pix_fmt yuv420p10le -c:v libvvenc -preset faster -threads:v $Hilos -qp $QP -period 5 -g 120 -vvenc-params "IntraPeriod=120:FramesToBeEncoded=$count" -f vvc -n cpu.vvc *> cpu.log
        if($LASTEXITCODE){throw "Error de FFmpeg con libvvenc. Consulta $folder/cpu.log"}
        $log=Get-Content cpu.log -Raw
        $progress=Get-Content cpu.progress -Raw
        if($progress -notmatch "(?m)^frame=\s*$count\s*$" -or $progress -notmatch 'progress=end' -or
           $progress -match '(dup|drop)_frames=[1-9]' -or $log -notmatch "Intra period .+\s120\b" -or
           $log -notmatch "Threads\s+:\s+$Hilos\b"){throw 'Parámetros o fotogramas de FFmpeg distintos del control'}
        if($log -notmatch 'bench:.+rtime=([0-9.]+)s'){throw 'FFmpeg no comunicó el tiempo de proceso'}
        $ms=1000*[double]$Matches[1]
        $runs.cpu=[pscustomobject]@{width=$runs.rd22.width;frames=$count;wall_ms=$ms;
            video_bytes=(Get-Item cpu.vvc).Length;sha256=(Get-FileHash cpu.vvc).Hash.ToLowerInvariant()}
        $cases.cpu=@()
    }
    $rows=foreach($id in $cases.Keys){
        $v=$runs[$id];$r=$v.rd19;$m=$v.rd20;$q=$null
        if($Calidad -and $id -notlike 'auditar*'){
            $model=if($v.width -ge 3840){'vmaf_4k_v0.6.1'}else{'vmaf_v0.6.1'}
            $file=if($id -eq 'cpu'){"$folder/cpu.vvc"}else{"$folder/$id.mkv"}
            $q=Get-QualityMetrics $id $file $v.frames $model
            $q|ConvertTo-Json|Set-Content "$id-quality.json"
        }
        [pscustomobject]@{perfil=$id;fotogramas=$v.frames;fps_total=1000*$v.frames/$v.wall_ms;fps_sin_inicio=$v.steady_fps;
            total_ms=$v.wall_ms;fraccionarios=$m.fractional_used;directos=$m.fast_matches;verificados20=$m.checked;
            cuartos=$v.rd21.quarter;arboles=$v.rd21.trees;repetidos=$v.rd21.replayed;repetidos_gpu=$v.rd21.replayed_gpu;repetidos_fraccionarios=$v.rd21.replayed_fractional;
            verificados21=$v.rd21.checked;arboles_verificados=$v.rd21.checked_trees;restaurados=$v.rd21.restored;particiones_protegidas=$v.rd21.protected;
            referencias_reutilizadas=$v.rd22.reference_hits;ganadores=$v.rd22.winners;verificados22=$v.rd22.checked_winners;
            identidad=$v.rd22.identity;identidad_verificada=$v.rd22.identity_checked;mapas_solapados=$v.rd22.overlap_maps;
            tu_gpu=$v.rd22.gpu_tu;pixeles_gpu=$v.rd22.gpu_pixels;pixeles_verificados=$v.rd22.verified_pixels;residuo_ms=$v.rd22.residual_ms;
            vram=$m.resident;banco=$m.bank_mask;hojas=$m.leaves;protegidos=$m.veto;descartados=$m.skipped;envios=$r.submissions;teselas=$r.tiles;aciertos=$r.matches;rechazos=$r.rejected;tardios=$r.late;
            reutilizados=$r.reuse;omitidos=$r.fast;verificados=$r.checked;errores=$r.errors;esperas=$r.waits;
            subida=$r.upload;descarga=$r.download;ahorro=$r.saved;bytes=$v.video_bytes;vmaf=$q.VMAF;psnr=$q.PSNR;ssim=$q.SSIM;sha256=$v.sha256}
    }
    if($FFmpegCPU){
        $baseline=$rows|Where-Object perfil -eq 'cpu'
        foreach($item in $rows){
            $speed=$item.fps_total/$baseline.fps_total-1
            $size=$item.bytes/$baseline.bytes-1
            $loss=$null;$pass=$null
            if($Calidad -and $item.perfil -notin 'auditar','cpu'){
                $loss=$baseline.vmaf-$item.vmaf
                $pass=$speed -gt 0.30 -and [math]::Abs($size) -le 0.05 -and $loss -lt 1
            }
            $item|Add-Member -NotePropertyMembers @{delta_fps_pct=100*$speed;delta_bytes_pct=100*$size;perdida_vmaf=$loss;cumple=$pass}
        }
    }
    $rows|Export-Csv -LiteralPath "$folder/comparativa22.csv"
    $rows
}finally{Pop-Location}
