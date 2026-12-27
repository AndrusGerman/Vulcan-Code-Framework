param(
 [Parameter(Mandatory)][string[]]$Video,
 [Parameter(Mandatory)][int[]]$Inicio,
 [Parameter(Mandatory)][string]$Destino,
 [ValidateRange(1,120)][int]$Segundos=3,
 [ValidateRange(1,64)][int]$Hilos=8,
 [switch]$SinEnergia
)
$ErrorActionPreference='Stop'
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
if($Inicio.Count -ne $Video.Count){throw 'Indica un inicio por cada entrada'}
if(Test-Path -LiteralPath $Destino){throw 'Elige una carpeta nueva'}
$dir=(New-Item -ItemType Directory -Path $Destino).FullName
$rows=@()
foreach($i in 0..($Video.Count-1)){
    $src=(Resolve-Path -LiteralPath $Video[$i]).Path
    $start=$Inicio[$i]
    $hash=''
    for($j=0;$j -lt 4;$j++){
        $gpu=$j -eq 1 -or $j -eq 2
        $flags=if($gpu){'--modo','vulkan','--escenas'}else{'--modo','cpu','--raster-simd'}
        if(!$SinEnergia){$flags+='--energia'}
        $id="clip$i-pass$j"
        $out=Join-Path $dir "$id.mkv"
        Write-Host "$id $flags"
        & $exe $src $out --inicio $start --segundos $Segundos --qp 30 --hilos $Hilos --flujo --sin-perfil @flags
        if($LASTEXITCODE){throw "Fallo $id"}
        $run=(Get-Content -LiteralPath (Join-Path $dir "$id.json") -Raw|ConvertFrom-Json).runs[0]
        if(!$j){$hash=$run.sha256;$frames=$run.frames;$decoder=$run.decoder}
        if($run.frames -ne $frames -or $run.decoder -ne $decoder -or !$run.raster_simd -or !$run.pipeline -or (!$gpu -and $run.sha256 -ne $hash)){throw "Control incompatible $id"}
        if($gpu -and (!$run.field.turbo -or !$run.gpu.batches)){throw "No se activo Escenas en $id"}
        $rows+=[pscustomobject]@{
            Id=$id;Video=[IO.Path]::GetFileName($src);Inicio=$start;Motor=if($gpu){'Escenas'}else{'SIMD'}
            Frames=$frames;Segundos=$run.wall_ms/1000;FPS=$run.fps;Bytes=$run.video_bytes
            Cobertura_s=$run.energy.gpu_sampled_s;CPU_s=$run.energy.cpu_seconds;GPU_W=if($run.energy.samples){$run.energy.gpu_watts}
            GPU_J=if($run.energy.samples -and $run.energy.gpu_sampled_s -ge $run.wall_ms*0.00099){$run.energy.gpu_joules};Cambios=$run.energy.changes
            Fusion=$run.field.rd_reused;Hojas=$run.field.leaves;Ejes=$run.field.directional
            Mapas=$run.field.maps;Politicas=$run.field.scenes -join '/';SHA256=$run.sha256
        }
        $rows|Export-Csv -NoTypeInformation -Encoding utf8 (Join-Path $dir 'pasadas.csv')
    }
}
$rows|ConvertTo-Json -Depth 4|Set-Content -Encoding UTF8 (Join-Path $dir 'pasadas.json')
