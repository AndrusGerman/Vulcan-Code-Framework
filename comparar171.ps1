# Compare two local Balance builds with the same input and fixed QP.
param(
    [Parameter(Mandatory)][string]$Anterior,
    [Parameter(Mandatory)][string]$Entrada,
    [Parameter(Mandatory)][string]$Directorio,
    [ValidateRange(0,2147483647)][int]$Inicio=0,
    [ValidateRange(1,86400)][int]$Segundos=60,
    [ValidateRange(1,3)][int]$Nivel=2,
    [ValidateRange(1,64)][int]$Hilos=8,
    [ValidateRange(1,20)][int]$Rondas=2,
    [switch]$Perfilar
)
$ErrorActionPreference='Stop'
$current=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path $current)){$current=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
$bin=@{antes=(Resolve-Path -LiteralPath $Anterior).Path;ahora=(Resolve-Path $current).Path}
$src=(Resolve-Path -LiteralPath $Entrada).Path
$dst=(New-Item -ItemType Directory -Path $Directorio).FullName
$rows=@()
$events=@()
$reference=$null
$flags=@('--modo','vulkan','--balance17','--nivel17',"$Nivel",'--qp','30','--hilos',"$Hilos",'--inicio',"$Inicio",'--segundos',"$Segundos")
$passes=$Rondas
if($Perfilar){$passes++}
for($i=1;$i -le $passes;$i++){
    $profile=$i -gt $Rondas
    $order=if($i%2){'antes','ahora'}else{'ahora','antes'}
    foreach($key in $order){
        $exe=$bin[$key]
        $name=if($profile){"perfil-$key"}else{"$i-$key"}
        $options=$flags
        if(!$profile){$options+='--sin-perfil'}
        & $exe $src "$dst/$name.mkv" @options *> "$dst/$name.log"
        if($LASTEXITCODE){throw "Error en $dst/$name.log"}
        $record=Get-Content "$dst/$name.json" -Raw|ConvertFrom-Json
        $v=$record.runs[-1]
        if(!$v.sha256 -or !$v.frames -or $v.multi.dropped -or $v.multi.errors -or $v.tz_gpu.errors -or
           $v.pool16.parked -ne $v.pool16.continued -or $v.balance17.level -ne $Nivel){throw "Conversión incompleta en $name"}
        if(!$reference){$reference=$v}
        if($v.decoder -ne $reference.decoder -or $v.sha256 -ne $reference.sha256 -or
           $v.frames -ne $reference.frames){throw "Flujo o decodificador diferente en $name"}
        if($profile){
            $events+=Import-Csv "$dst/$name.csv"|ForEach-Object {
                [pscustomobject]@{Ruta=$key;Etapa=$_.stage;Llamadas=$_.calls;MsHilo=$_.thread_ms;Porcentaje=$_.percent}
            }
            $events|Export-Csv "$dst/etapas.csv"
            continue
        }
        $ms=$v.wall_ms-$v.setup_ms
        $bytes=if($null -ne $v.balance17.map_read_bytes){$v.balance17.map_read_bytes}else{8*$v.multi.grids}
        $rows+=[pscustomobject]@{
            Ronda=$i;Ruta=$key;Version=$record.version;Fotogramas=$v.frames;FPS=$v.fps;InicioMs=$v.setup_ms
            SinInicioMs=$ms;SinInicioFPS=1000*$v.frames/$ms;ShaderMs=$v.gpu.shader_ms;BytesMapas=$bytes
            DirectosDMVR=$v.balance17.dmvr_direct_pixels;Promedios=$v.balance17.average_pixels;SHA256=$v.sha256
        }
        $rows|Export-Csv "$dst/tiempos.csv"
    }
}
$before=($rows|Where-Object Ruta -eq antes|Measure-Object SinInicioMs -Sum).Sum
$after=($rows|Where-Object Ruta -eq ahora|Measure-Object SinInicioMs -Sum).Sum
$rows
Write-Host ('Cambio de FPS sin inicio {0:N2} %. SHA-256 de vídeo idéntico en todas las pasadas.' -f (100*($before/$after-1)))
