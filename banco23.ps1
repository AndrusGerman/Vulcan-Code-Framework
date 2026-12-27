#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Entrada,
    [Parameter(Mandatory)][string]$Directorio,
    [ValidateRange(0,2147483647)][int]$Inicio=0,
    [ValidateRange(1,86400)][int]$Segundos=6,
    [ValidateRange(1,5)][int]$Rondas=2,
    [ValidateRange(1,64)][int]$Hilos=8,
    [ValidateRange(0,63)][int]$QP=30,
    [ValidateSet('faster','fast','medium','slow')][string]$Preset='faster',
    [switch]$Auditar
)
$ErrorActionPreference='Stop'
$cli=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path -LiteralPath $cli)){$cli=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
$inputPath=(Resolve-Path -LiteralPath $Entrada).Path
$dir=(New-Item -ItemType Directory -Path $Directorio).FullName
$flags=@('--inicio',$Inicio,'--segundos',$Segundos,'--qp',$QP,'--preset',$Preset,'--hilos',$Hilos,'--sin-perfil')
function Invoke-MctfCheck([string]$Name,[string[]]$Options){
    & $cli $inputPath "$dir/$Name.mkv" @flags @Options *> "$dir/$Name.log"
    if($LASTEXITCODE){throw "Falló la conversión. Revisa $dir/$Name.log y el informe JSON si existe."}
    Get-Content -LiteralPath "$dir/$Name.json" -Raw | ConvertFrom-Json
}
$r=Invoke-MctfCheck 'comparacion' @('--modo','comparar','--mctf23','--repetir',$Rondas)
if(!$r.identical -or $r.runs.Count -ne 2*$Rondas){throw 'Flujos distintos o faltan pasadas'}
$gpu=@($r.runs|Where-Object variant -eq Vulkan)
if(!$gpu[0].mctf23.filtered){throw 'La escena no activó el filtro bilateral. Elige un tramo con movimiento natural.'}
$cpuMs=$r.comparison[0].median_ms
$gpuMs=$r.comparison[1].median_ms
$rows=foreach($run in $r.runs){
    $m=$run.mctf23
    [pscustomobject]@{
        motor=$run.variant;ronda=$run.round;fotogramas=$run.frames;fps=$run.fps;fps_sin_inicio=$run.steady_fps
        total_ms=$run.wall_ms;inicio_ms=$run.setup_ms;bytes=$run.video_bytes;sha256=$run.sha256
        filtrados=$m.filtered;referencias=$m.refs;bloques=$m.blocks;subidas=$m.uploads;reutilizaciones=$m.hits
        envios=$m.submits;despachos=$m.dispatches;espera_ms=$m.wait_ms;pirámide_ms=$m.pyramid_gpu_ms
        entera_ms=$m.integer_gpu_ms;fraccionaria_ms=$m.fractional_gpu_ms;vecinos_ms=$m.neighbors_gpu_ms
        métricas_ms=$m.metrics_gpu_ms;filtro_ms=$m.blend_gpu_ms
    }
}
$rows|Export-Csv -LiteralPath "$dir/pasadas.csv" -NoTypeInformation -Encoding utf8
if($Auditar){
    $a=(Invoke-MctfCheck 'auditoria' @('--modo','vulkan','--auditar23')).runs[-1]
    $m=$a.mctf23
    if(!$m.audit -or !$m.pixels -or $m.mv_diff -or $m.metric_diff -or $m.max_diff -or $a.sha256 -ne $gpu[0].sha256){
        throw 'No pasó la auditoría de vectores, métricas, muestras o flujo. Revisa auditoria.json'
    }
}
[pscustomobject]@{
    CPU_FPS=[Math]::Round(1000*$gpu[0].frames/$cpuMs,3)
    Vulkan_FPS=[Math]::Round(1000*$gpu[0].frames/$gpuMs,3)
    cambio_pct=[Math]::Round(100*($cpuMs/$gpuMs-1),2)
    mismos_bytes=$r.identical;auditoria=[bool]$Auditar;filtrados=$gpu[0].mctf23.filtered
    informe="$dir/pasadas.csv"
}
