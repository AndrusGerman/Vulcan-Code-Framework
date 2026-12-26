param(
    [Parameter(Mandatory)][string]$Video,
    [Parameter(Mandatory)][string]$Destino,
    [ValidateRange(0,1000000)][int]$Inicio=0,
    [ValidateRange(1,120)][int]$Segundos=15,
    [ValidateRange(1,64)][int]$Hilos=8,
    [ValidateRange(0,63)][int]$QP=30,
    [ValidateRange(1,5)][int]$Rondas=2,
    [string]$TurboExistente,
    [string]$ExactoExistente
)
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
$ff=Join-Path $PSScriptRoot 'ffmpeg.exe'
if(!(Test-Path $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
if(!(Test-Path $ff)){$ff=Join-Path $PSScriptRoot 'ffmpeg/bin/ffmpeg.exe'}
$src=(Resolve-Path -LiteralPath $Video).Path
if(Test-Path -LiteralPath $Destino){throw 'El destino debe ser una carpeta nueva'}
if($TurboExistente){$TurboExistente=(Resolve-Path -LiteralPath $TurboExistente).Path}
if($ExactoExistente){$ExactoExistente=(Resolve-Path -LiteralPath $ExactoExistente).Path}
$dir=(New-Item -ItemType Directory -Path $Destino).FullName
$baseArgs=@('--inicio',$Inicio,'--segundos',$Segundos,'--qp',$QP,'--hilos',$Hilos,'--flujo','--sin-perfil')
function Get-QualityMetrics([string]$Name,[string]$File,[int]$Count){
    # Relative statistics files avoid drive letter escaping in filter graphs.
    $align="trim=end_frame=$Count,settb=1/24,setpts=N,format=yuv420p10le,split=3"
    $graph="[0:v:0]${align}[a][b][c];[1:v:0]${align}[x][y][z];[x][a]psnr=shortest=1:stats_file=$Name.psnr[p];[y][b]ssim=shortest=1:stats_file=$Name.ssim[s];[z][c]libvmaf=shortest=1:n_threads=${Hilos}:model=version=vmaf_4k_v0.6.1:log_fmt=json:log_path=$Name.vmaf.json[v]"
    $ErrorActionPreference='Continue'
    $log=& $ff -hide_banner -nostdin -nostats -ss $Inicio -i $src -i $File -filter_complex $graph -map '[p]' -map '[s]' -map '[v]' -an -f null NUL 2>&1
    $rc=$LASTEXITCODE
    $ErrorActionPreference='Stop'
    $log|ForEach-Object {$_.ToString()}|Set-Content "$Name.ffmpeg.log" -Encoding UTF8
    if($rc){throw "FFmpeg fallo en $Name. Ver $Name.ffmpeg.log"}
    $stats=Get-Content "$Name.vmaf.json" -Raw|ConvertFrom-Json
    if($stats.frames.Count -ne $Count -or (Get-Content "$Name.psnr").Count -ne $Count -or (Get-Content "$Name.ssim").Count -ne $Count){throw "Cuenta distinta en $Name"}
    $text=Get-Content "$Name.ffmpeg.log" -Raw
    if($text -notmatch 'SSIM [^\r\n]*All:([\d.]+)'){throw 'Falta SSIM'}
    $ssim=[double]$Matches[1]
    if($text -notmatch 'PSNR [^\r\n]*average:([\d.]+|inf)'){throw 'Falta PSNR'}
    $psnr=if($Matches[1] -eq 'inf'){'inf'}else{[double]$Matches[1]}
    [pscustomobject]@{VMAF=$stats.pooled_metrics.vmaf.mean;PSNR=$psnr;SSIM=$ssim}
}
Push-Location -LiteralPath $dir
try {
    if(!$ExactoExistente){
        $ExactoExistente=Join-Path $dir 'exacto.mkv'
        & $exe $src $ExactoExistente @baseArgs --modo comparar --campo --repetir $Rondas
        if($LASTEXITCODE){throw 'Comparacion exacta fallida'}
    }
    $exact=Get-Content -LiteralPath ([IO.Path]::ChangeExtension($ExactoExistente,'json')) -Raw|ConvertFrom-Json
    $ref=$exact.runs[0]
    if(!$exact.identical -or $exact.start_seconds -ne $Inicio -or $exact.profile -or $exact.threads -ne $Hilos -or $exact.rate -ne "QP $QP" -or $exact.runs.Count -ne 2*$Rondas -or $exact.runs[1].field.turbo -or !$exact.runs[1].field.enabled){throw 'Control exacto incompatible'}
    $files=@{exacto=$ExactoExistente}
    $runs=@($exact.runs)
    for($i=1;$i -le $Rondas;$i++){
        $out=Join-Path $dir "turbo$i.mkv"
        if($TurboExistente){
            $out=Join-Path $TurboExistente "turbo$i.mkv"
        }else{
            & $exe $src $out @baseArgs --modo vulkan --campo-turbo
            if($LASTEXITCODE){throw "Fallo Turbo $i"}
        }
        $logRun=Get-Content -LiteralPath ([IO.Path]::ChangeExtension($out,'json')) -Raw|ConvertFrom-Json
        if($logRun.start_seconds -ne $Inicio -or $logRun.profile -or $logRun.rate -ne $exact.rate -or $logRun.threads -ne $Hilos -or $logRun.preset -ne $exact.preset){throw 'Parametros de Turbo diferentes'}
        $r=$logRun.runs[0]
        if(!$r.field.turbo -or !$r.gpu.batches -or $r.frames -ne $ref.frames -or $r.decoder -ne $ref.decoder -or $r.width -ne $ref.width -or $r.height -ne $ref.height){throw 'Control Turbo incompatible'}
        $r.round=$i
        $runs+=$r
        $files["turbo$i"]=$out
    }
    $quality=@{}
    foreach($k in ($files.Keys|Sort-Object)){$quality[$k]=Get-QualityMetrics $k $files[$k] $ref.frames}
    $summary=foreach($r in $runs){
        $name=if($r.field.turbo){'Turbo'}elseif($r.field.enabled){'Exacto'}else{'SIMD'}
        if($name -eq 'Exacto' -and (!$r.gpu.batches -or $r.sha256 -ne $ref.sha256)){throw 'Sin paridad exacta o sin GPU'}
        $key=if($r.field.turbo){"turbo$($r.round)"}else{'exacto'}
        $q=$quality[$key]
        [pscustomobject]@{Motor=$name;Ronda=$r.round;Frames=$r.frames;Segundos=$r.wall_ms/1000;FPS=$r.fps;Bytes=$r.video_bytes;VMAF=$q.VMAF;PSNR=$q.PSNR;SSIM=$q.SSIM;SHA256=$r.sha256;Directas=$r.field.direct;Subidas=$r.field.uploads;Temporales=$r.field.temporal;Clases=$r.field.classes -join '/';Recortes=$r.field.short_scans;Particiones=$r.field.split_skips}
    }
    $summary|Export-Csv -NoTypeInformation -Encoding UTF8 'calidad.csv'
    $summary|ConvertTo-Json -Depth 5|Set-Content 'calidad.json' -Encoding UTF8
    $curves=@{}
    foreach($k in $files.Keys){
        $curves[$k]=@{
            VMAF=@((Get-Content "$k.vmaf.json" -Raw|ConvertFrom-Json).frames|ForEach-Object {$_.metrics.vmaf})
            PSNR=@(Get-Content "$k.psnr"|ForEach-Object {if($_ -match 'psnr_avg:([\d.]+)'){[double]$Matches[1]}else{$null}})
            SSIM=@(Get-Content "$k.ssim"|ForEach-Object {if($_ -match 'All:([\d.]+)'){[double]$Matches[1]}else{$null}})
        }
    }
    $payload=@{runs=@($summary);curves=$curves;start=$Inicio;qp=$QP;threads=$Hilos}|ConvertTo-Json -Depth 9 -Compress
    $html=[IO.File]::ReadAllText((Join-Path $PSScriptRoot 'calidad.html')).Replace('__BENCH__',$payload)
    [IO.File]::WriteAllText((Join-Path $dir 'informe.html'),$html)
    $summary|Format-Table Motor,Ronda,Frames,Segundos,Bytes,VMAF,PSNR,SSIM
}finally{Pop-Location}
