param(
 [Parameter(Mandatory)][string]$Entrada,
 [Parameter(Mandatory)][string]$Directorio,
 [int]$Inicio=0,[int]$Segundos=60,[int]$Hilos=8,[switch]$Auditar
)
$ErrorActionPreference='Stop'
if($Inicio -lt 0 -or $Segundos -lt 1 -or $Hilos -lt 1){throw 'Duracion o hilos incorrectos'}
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path -LiteralPath $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
$source=(Resolve-Path -LiteralPath $Entrada).Path
$dest=(New-Item -ItemType Directory -Path $Directorio).FullName
function Invoke-RegionalPass([string]$Name){
    & $exe $source "$dest/$Name.mkv" --modo cpu --regional-cpu --inicio $Inicio --segundos $Segundos --hilos $Hilos --qp 30 --sin-perfil *> "$dest/$Name.log"
    if($LASTEXITCODE){throw "Control $Name"}
}
$names=@('gpuA','gpuB')
if($Auditar){$names+='audit'}
$jobs=foreach($name in $names){
    [ordered]@{entrada=$source;salida="$name.mkv";inicio=$Inicio;segundos=$Segundos;hilos=$Hilos;qp=30;auditar=($name -eq 'audit')}
}
$jobs|ConvertTo-Json|Set-Content "$dest/jobs.json" -Encoding utf8
Invoke-RegionalPass 'cpuA'
& $exe --cola15 "$dest/jobs.json" *> "$dest/jobs.log"
if($LASTEXITCODE){throw "Error en $dest/jobs.log"}
Invoke-RegionalPass 'cpuB'
$hash=$null
$rows=foreach($name in (@('cpuA')+$names+@('cpuB'))){
    $r=Get-Content "$dest/$name.json" -Raw|ConvertFrom-Json
    $v=$r.runs[-1]
    if(!$hash){$hash=$v.sha256}
    if(!$hash -or $v.sha256 -ne $hash -or !$r.identical){throw "Hash $name"}
    $s=$v.sync15
    $a=$v.autonomous
    $m=$v.multi
    if($name -in $names){
        if(!$s.shared_device -or $s.suspended -ne $s.resumed -or $m.errors -or $v.tz_gpu.errors -or
          $s.copies+$a.tz_batches+$a.copy_batches+$m.submissions -ne $v.gpu.batches){throw "Sincronizacion $name"}
        if($name -eq 'gpuB' -and !$s.warm){throw 'Sin reutilizacion'}
        if(!$m.used){Write-Warning "Sin predicciones a tiempo en $name"}
        if($name -eq 'audit' -and (!$a.tz_checked -or $a.tz_candidates -ne $a.tz_checked -or !$m.checked)){throw 'Auditoria'}
    }
    [pscustomobject]@{Test=$name;Ms=$v.wall_ms;FPS=$v.fps;Init=$v.gpu.init_ms;Warm=$s.warm;Queues=$s.queues;TZ=$a.tz_grids;MultiCTU=$v.tz_gpu.multi_ctu_batches;Filters=$s.filters;BlockedMs=$s.blocked_ms;Hash=$v.sha256}
}
$rows|Export-Csv "$dest/resultados.csv" -NoTypeInformation
$rows
