# PowerShell 7. Compare the previous Lotes profile with parallel RD screening.
param(
    [Parameter(Mandatory)][string]$Entrada,
    [Parameter(Mandatory)][string]$Directorio,
    [string]$Anterior,
    [ValidateRange(0,2147483647)][int]$Inicio=0,
    [ValidateRange(1,86400)][int]$Segundos=5,
    [ValidateRange(2,64)][int]$Hilos=8,
    [ValidateSet(2,3)][int]$Nivel=2,
    [ValidateRange(0,63)][int]$QP=30,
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
$control=if($Anterior){(Resolve-Path -LiteralPath $Anterior).Path}else{$exe}
$folder=(New-Item -ItemType Directory -Path $Directorio).FullName
$batch=if($Nivel -eq 3){2048}else{1024}
$common=@('--modo','vulkan','--nivel17',"$Nivel",'--qp',"$QP",'--inicio',"$Inicio",'--segundos',"$Segundos",'--hilos',"$Hilos",'--sin-perfil','--lotes173',"$batch",'--dmvr','2048')
$cases=@('lotes','rd18')
if($Auditar){$cases+='auditar18'}
$results=@{}
Push-Location $folder
try{
    foreach($id in $cases){
        $bin=if($id -eq 'lotes'){$control}else{$exe}
        $profile=if($id -eq 'lotes'){'--balance17'}else{"--$id"}
        & $bin $src "$folder/$id.mkv" $profile @common *> "$id.log"
        if($LASTEXITCODE){throw "Error en $id. Consulta $folder/$id.log"}
        $v=(Get-Content -LiteralPath "$id.json" -Raw|ConvertFrom-Json).runs[-1]
        if(!$v.frames -or !$v.sha256 -or $v.multi.errors -or $v.multi.dropped -or $v.pool16.parked -ne $v.pool16.continued -or $v.stripes.errors){throw "Resultado incompleto en $id"}
        $results[$id]=$v
        if($v.frames -ne $results.lotes.frames){throw 'Distinta cantidad de fotogramas'}
        if($id -ne 'lotes'){
            $r=$v.rd18
            if(!$r.blocks -or $r.options -ne 4*$r.blocks -or $r.zero+$r.dct2+$r.dst7+$r.dct8 -ne $r.blocks -or $r.errors){throw 'Fallo en los candidatos RD'}
            if($id -eq 'auditar18' -and ($r.checked -ne $r.options -or $v.sha256 -ne $results.rd18.sha256)){throw 'La auditoría difiere de la conversión'}
        }
    }
    if($FFmpegCPU){
        $count=[int]$results.rd18.frames
        $decoder=if($results.rd18.decoder -eq 'libdav1d'){@('-c:v','libdav1d')}else{@()}
        & $ff -hide_banner -nostdin -loglevel verbose -nostats -progress cpu.progress -benchmark -ss $Inicio -threads 6 @decoder -i $src -map 0:v:0 -an -sn -dn -frames:v $count -fps_mode passthrough -pix_fmt yuv420p10le -c:v libvvenc -preset faster -threads:v $Hilos -qp $QP -period 5 -g 120 -vvenc-params "IntraPeriod=120:FramesToBeEncoded=$count" -f vvc -n cpu.vvc *> cpu.log
        if($LASTEXITCODE){throw "Error de FFmpeg con libvvenc. Consulta $folder/cpu.log"}
        $log=Get-Content cpu.log -Raw
        $progress=Get-Content cpu.progress -Raw
        if($progress -notmatch "(?m)^frame=\s*$count\s*$" -or $progress -notmatch 'progress=end' -or
           $progress -match '(dup|drop)_frames=[1-9]' -or $log -notmatch "Intra period .+\s120\b" -or
           $log -notmatch "Threads\s+:\s+$Hilos\b"){throw 'Parámetros o fotogramas de FFmpeg distintos del control'}
        if($log -notmatch 'bench:.+rtime=([0-9.]+)s'){throw 'FFmpeg no comunicó el tiempo de proceso'}
        $ms=1000*[double]$Matches[1]
        $results.cpu=[pscustomobject]@{width=$results.rd18.width;frames=$count;wall_ms=$ms;
            video_bytes=(Get-Item cpu.vvc).Length;sha256=(Get-FileHash cpu.vvc).Hash.ToLowerInvariant()}
        $cases+='cpu'
    }
    $rows=foreach($id in $cases){
        $v=$results[$id];$r=$v.rd18
        $q=$null
        if($Calidad -and $id -ne 'auditar18'){
            $model=if($v.width -ge 3840){'vmaf_4k_v0.6.1'}else{'vmaf_v0.6.1'}
            $video=if($id -eq 'cpu'){"$folder/cpu.vvc"}else{"$folder/$id.mkv"}
            $q=Get-QualityMetrics $id $video $v.frames $model
            $q|ConvertTo-Json|Set-Content "$id-quality.json"
        }
        [pscustomobject]@{perfil=$id;fotogramas=$v.frames;fps_sin_inicio=$v.steady_fps;fps_total=1000*$v.frames/$v.wall_ms;total_ms=$v.wall_ms;inicio_ms=$v.setup_ms;
            opciones=$r.options;verificadas=$r.checked;cambios=$r.changed;lecturas=$r.hint_reads;vram=$r.scores_device_local;
            preparadas=$r.tu_prepared;reutilizadas=$r.tu_reused;bytes=$v.video_bytes;vmaf=$q.VMAF;psnr=$q.PSNR;ssim=$q.SSIM;sha256=$v.sha256}
    }
    $rows|Export-Csv -LiteralPath "$folder/comparativa18.csv"
    $rows
}finally{Pop-Location}
