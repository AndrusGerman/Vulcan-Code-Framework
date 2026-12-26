param(
    [Parameter(Mandatory)][string[]]$Video,
    [Parameter(Mandatory)][int[]]$Desde,
    [Parameter(Mandatory)][string]$Destino,
    [ValidateRange(1,120)][int]$Segundos=60,
    [ValidateRange(1,64)][int]$Hilos=8,
    [ValidateRange(0,100)][double]$Limite=0.5,
    [ValidateRange(0,100)][double]$LimiteVentana=1.5,
    [switch]$Plan7,
    [switch]$SoloMedir
)
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
. "$PSScriptRoot/medir-calidad.ps1"
. "$PSScriptRoot/control-calidad.ps1"
$ff=Join-Path $PSScriptRoot 'ffmpeg.exe'
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path $ff)){$ff=Join-Path $PSScriptRoot 'ffmpeg/bin/ffmpeg.exe'}
if(!(Test-Path $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
if($Video.Count -ne $Desde.Count){throw 'Indica un inicio por archivo'}
$route=if($Plan7){'Plan7'}else{'Escenas'}
$option=if($Plan7){'--plan7'}else{'--escenas'}
$paths=@(foreach($v in $Video){(Resolve-Path -LiteralPath $v).Path})
if(!$SoloMedir){
    if(Test-Path -LiteralPath $Destino){throw 'Elige un destino nuevo'}
    New-Item -ItemType Directory -Path $Destino|Out-Null
}
$dir=(Resolve-Path -LiteralPath $Destino).Path
Push-Location -LiteralPath $dir
try{
    if(!$SoloMedir){
        foreach($i in 0..($paths.Count-1)){
            # Alternate the order between sources.
            foreach($j in @(($i%2),(1-($i%2)))){
                $flags=if($j){'--modo','vulkan',$option}else{'--modo','cpu','--raster-simd'}
                & $exe $paths[$i] "clip$i-pass$j.mkv" --inicio $Desde[$i] --segundos $Segundos --qp 30 --hilos $Hilos --flujo --sin-perfil --energia @flags
                if($LASTEXITCODE){throw "Error de conversion en $i/$j"}
            }
        }
    }
    $rows=@()
    foreach($i in 0..($paths.Count-1)){
        $src=$paths[$i];$Inicio=$Desde[$i]
        $pair=@()
        foreach($j in 0,1){
            $id="clip$i-pass$j"
            $report=Get-Content "$id.json" -Raw|ConvertFrom-Json
            $run=$report.runs[0]
            if($report.start_seconds -ne $Inicio -or $report.rate -ne 'QP 30' -or $report.preset -ne 'faster' -or
               $report.profile -or $run.threads -ne $Hilos -or !$run.raster_simd -or !$run.pipeline -or
               ($j -and ($report.backend -ne $route -or !$run.field.preplanned -or !$run.field.rd_candidates)) -or
               (!$j -and $run.mode -ne 'cpu')){throw "Ajustes incompatibles en $id"}
            if(!$j){$frames=$run.frames;$decoder=$run.decoder;$width=$run.width;$height=$run.height}
            if($frames -ne $run.frames -or $decoder -ne $run.decoder -or $width -ne $run.width -or $height -ne $run.height){throw 'Fuentes incompatibles'}
            $model=if($width -gt 1920){'vmaf_4k_v0.6.1'}else{'vmaf_v0.6.1'}
            Write-Host "Calidad $id ($frames)"
            $quality=Get-QualityMetrics $id "$dir/$id.mkv" $frames $model
            $pair+=[pscustomobject]@{
                Plan=$run.plan7;Version=$report.version;Motor=$run.mode;Tiempo=$run.wall_ms/1000;FPS=$run.fps;Bytes=$run.video_bytes
                VMAF=$quality.VMAF;PSNR=$quality.PSNR;SSIM=$quality.SSIM;CPU_s=$run.energy.cpu_seconds
                SHA256=$run.sha256;Mapas=$run.field.maps;Anticipadas=$run.field.preplanned;Adelanto=$run.field.max_lead
                Nodos=$run.field.tree_nodes;Costes=$run.field.rd_candidates;Protegidas=$run.field.guarded
                RTX50=$run.field.rtx50_subgroups;Shader_ms=$run.gpu.shader_ms
            }
        }
        $gate=Select-QualityRoute "clip$i-pass0" "clip$i-pass1" $Limite $LimiteVentana
        $a=$pair[0];$b=$pair[1]
        $rows+=[pscustomobject]@{
            Fuente=[IO.Path]::GetFileName($src);Inicio=$Inicio;Frames=$frames;Modelo=$model;SIMD=$a;Vulkan=$b
            Ahorro=100*(1-$b.Tiempo/$a.Tiempo);CambioBytes=100*($b.Bytes/$a.Bytes-1);Calidad=$gate
        }
        $rows|ForEach-Object {
            [pscustomobject]@{Fuente=$_.Fuente;Inicio=$_.Inicio;Frames=$_.Frames;SIMD_s=$_.SIMD.Tiempo;Vulkan_s=$_.Vulkan.Tiempo;Ahorro_pct=$_.Ahorro;Bytes_pct=$_.CambioBytes;PerdidaVMAF=$_.Calidad.PerdidaMedia;Peor24=$_.Calidad.PeorVentana;Elegido=$_.Calidad.Elegido}
        }|Export-Csv sostenido.csv -NoTypeInformation -Encoding UTF8
        $json=ConvertTo-Json -InputObject $rows -Depth 6 -Compress
        $json|Set-Content sostenido.json -Encoding UTF8
        (Get-Content "$PSScriptRoot/sostenido.html" -Raw -Encoding UTF8).Replace('Escenas',$route).Replace('__ROWS__',$json.Replace('<','\u003c'))|Set-Content sostenido.html -Encoding UTF8
    }
}finally{Pop-Location}
