param(
    [Parameter(Mandatory)][string]$Entrada,
    [Parameter(Mandatory)][string]$Directorio,
    [ValidateRange(0,2147483647)][int]$Inicio=0,
    [ValidateRange(1,86400)][int]$Segundos=60,
    [ValidateRange(1,64)][int]$Hilos=8,
    [ValidateRange(1,3)][int]$Nivel=2,
    [ValidateRange(1,20)][int]$Rondas=2,
    [switch]$Auditar,[switch]$Cola
)
$ErrorActionPreference='Stop'
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
$ff=Join-Path $PSScriptRoot 'ffmpeg.exe'
if(!(Test-Path $ff)){$ff=Join-Path $PSScriptRoot 'ffmpeg/bin/ffmpeg.exe'}
. (Join-Path $PSScriptRoot 'medir-calidad.ps1')
$src=(Resolve-Path -LiteralPath $Entrada).Path
if(!(Test-Path -LiteralPath $ff)){throw 'FFmpeg no disponible'}
if($Cola -and $Nivel -ne 2){throw 'La cola de Studio usa el nivel 2'}
$dest=(New-Item -ItemType Directory -Path $Directorio).FullName
function Invoke-BalancePass([string]$name,[int]$seconds,[string[]]$flags){
    & $exe $src "$dest/$name.mkv" @flags --inicio $Inicio --segundos $seconds --hilos $Hilos --qp 30 --sin-perfil *> "$dest/$name.log"
    if($LASTEXITCODE){throw "Error en $dest/$name.log"}
    Read-BalanceResult $name
}
function Read-BalanceResult([string]$name){
    $v=(Get-Content "$dest/$name.json" -Raw|ConvertFrom-Json).runs[-1]
    if(!$v.frames -or !$v.video_bytes -or !$v.fps){throw "Medición incompleta en $name"}
    if($name -notlike 'cpu*'){
        if(!$v.balance17.satd_trials -or $v.multi.errors -or $v.tz_gpu.errors -or
           $v.pool16.parked -ne $v.pool16.continued){throw "Error de GPU en $name"}
        if($name -eq 'audit' -and !$v.balance17.checked){throw 'Sin verificación SAD/SATD/RD'}
    }
    return $v
}
Push-Location $dest
try{
    if($Auditar){$null=Invoke-BalancePass audit ([Math]::Min(2,$Segundos)) @('--modo','vulkan','--auditar17','--nivel17',"$Nivel")}
    $data=@{}
    for($r=1;$r -le $Rondas;$r++){
        $order=if($r%2){'cpu','balance'}else{'balance','cpu'}
        if($Cola){$order=@('cpu')}
        foreach($m in $order){
            $args17=if($m -eq 'cpu'){'--modo','cpu','--regional-cpu'}else{'--modo','vulkan','--balance17','--nivel17',"$Nivel"}
            $data["$m-$r"]=Invoke-BalancePass "$m-$r" $Segundos $args17
        }
    }
    if($Cola){
        $jobs=foreach($r in 1..$Rondas){
            [ordered]@{entrada=$src;salida="balance-$r.mkv";inicio=$Inicio;segundos=$Segundos;motor='balance17';hilos=$Hilos;qp=30}
        }
        ConvertTo-Json -InputObject @($jobs) | Set-Content cola.json -Encoding utf8
        & $exe --cola15 "$dest/cola.json" *> "$dest/cola.log"
        if($LASTEXITCODE){throw "Error en $dest/cola.log"}
        foreach($r in 1..$Rondas){
            $data["balance-$r"]=Read-BalanceResult "balance-$r"
            if($r -gt 1 -and !$data["balance-$r"].sync15.warm){throw 'Dispositivo sin reutilizar'}
        }
    }
    $rows=@()
    for($r=1;$r -le $Rondas;$r++){
        $c=$data["cpu-$r"]
        $v=$data["balance-$r"]
        if($v.frames -ne $c.frames -or $v.width -ne $c.width -or $v.height -ne $c.height -or $v.decoder -ne $c.decoder){throw 'Diferencia de formato o duración'}
        $model=if($v.width -ge 3840){'vmaf_4k_v0.6.1'}else{'vmaf_v0.6.1'}
        $a=Get-QualityMetrics "cpu-$r" "cpu-$r.mkv" $c.frames $model
        $b=Get-QualityMetrics "balance-$r" "balance-$r.mkv" $v.frames $model
        foreach($tag in "cpu-$r","balance-$r"){
            if(Select-String -Path "$tag.ffmpeg.log" -Pattern 'failed with|Error submitting packet|Error while decoding|corrupt decoded frame' -Quiet){throw "Decodificación fallida en $tag"}
        }
        $gain=100*($v.fps/$c.fps-1)
        $steady=100*($v.steady_fps/$c.steady_fps-1)
        $size=100*($v.video_bytes/$c.video_bytes-1)
        $loss=$a.VMAF-$b.VMAF
        $rows+=[pscustomobject]@{
            Ronda=$r;Cola=[bool]$Cola;Reuso=$v.sync15.warm;Nivel=$Nivel;Frames=$v.frames;Modelo=$model
            CpuFPS=$c.fps;BalanceFPS=$v.fps;MejoraPct=$gain
            CpuSinInicioFPS=$c.steady_fps;BalanceSinInicioFPS=$v.steady_fps;MejoraSinInicioPct=$steady
            DirectosDMVR=$v.balance17.dmvr_direct_pixels;Promedios=$v.balance17.average_pixels;BytesMapa=$v.balance17.map_read_bytes
            CumpleSinInicio=($steady -ge 30 -and $loss -lt 1 -and [Math]::Abs($size) -le 5)
            CpuHash=$c.sha256;BalanceHash=$v.sha256;Decoder=$v.decoder
            InicializacionMs=$v.setup_ms;SATD=$v.balance17.satd_trials;RD=$v.balance17.rd_options
            Mapas=$v.multi.submissions;Descartados=$v.multi.dropped;Recargas=$v.multi.reloads
            VRAM=$v.multi.occupied;Reusadas=$v.multi.reused;ALF=$v.filters.cov17.values;SAO=$v.filters.sao.values
            CpuBytes=$c.video_bytes;BalanceBytes=$v.video_bytes;TamanoPct=$size
            CpuVMAF=$a.VMAF;BalanceVMAF=$b.VMAF;Perdida=$loss
            CpuPSNR=$a.PSNR;BalancePSNR=$b.PSNR;CpuSSIM=$a.SSIM;BalanceSSIM=$b.SSIM
            Cumple=($gain -ge 30 -and $loss -lt 1 -and [Math]::Abs($size) -le 5)
        }
        $rows|Export-Csv resultados.csv
    }
    $rows
    $cpuMs=($data.Keys|Where-Object {$_ -like 'cpu-*'}|ForEach-Object {$data[$_].wall_ms}|Measure-Object -Sum).Sum
    $gpuMs=($data.Keys|Where-Object {$_ -like 'balance-*'}|ForEach-Object {$data[$_].wall_ms}|Measure-Object -Sum).Sum
    Write-Host ('Ganancia conjunta {0:N2} %' -f (100*($cpuMs/$gpuMs-1)))
    $ok=@($rows|Where-Object { !$_.Cumple }).Count -eq 0
    if($ok -and $Rondas -ge 2 -and $Segundos -ge 60){
        Write-Host 'Los tres umbrales se cumplen en todas las rondas de esta escena.'
    }else{
        Write-Host 'Ventaja sostenida sin demostrar. Consulta resultados.csv.'
    }
}finally{Pop-Location}
