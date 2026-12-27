param(
 [Parameter(Mandatory)][string]$Entrada,
 [Parameter(Mandatory)][string]$Directorio,
 [int]$Inicio=0,[int]$Segundos=4,[int]$Hilos=8,[int]$Rondas=3,
 [switch]$Auditar,[switch]$IncluirV11
)
$ErrorActionPreference='Stop'
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path -LiteralPath $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
if($Segundos -lt 1 -or $Hilos -lt 1 -or $Inicio -lt 0 -or $Rondas -lt 1){throw 'Parametros incorrectos'}
New-Item -ItemType Directory -Path $Directorio|Out-Null
$tests=@('regional','par','control')
if($Auditar){$tests+='audit'}
if($IncluirV11){$tests+='v11'}
$hash=$null
foreach($id in $tests){
    $flags=switch($id){
        'par'{'--modo','comparar','--persistente','--repetir',"$Rondas"}
        'audit'{'--modo','comparar','--verificar-persistente'}
        'v11'{'--modo','vulkan','--cotas'}
        default{'--modo','cpu','--regional-cpu'}
    }
    & $exe $Entrada "$Directorio/$id.mkv" @flags --segundos $Segundos --inicio $Inicio --qp 30 --hilos $Hilos --sin-perfil
    if($LASTEXITCODE){throw "Error $id"}
    $r=Get-Content "$Directorio/$id.json" -Raw|ConvertFrom-Json
    $used=0
    foreach($v in $r.runs){
        if(!$hash){$hash=$v.sha256}
        if(!$hash -or $v.sha256 -ne $hash){throw "Hash $id"}
        $p=$v.persistent
        if($v.mode -ne 'cpu' -and $id -ne 'v11'){
            $used+=$p.used
            if(!$p.used){Write-Warning "Ronda $($v.round) sin predicciones a tiempo. Se conserva como referencia de arranque."}
            if($p.errors -or !$p.grids -or $p.submissions -ne $v.gpu.batches -or
               $p.built+$p.reused -ne $p.submissions -or $p.used+$p.late+$p.different -ne $p.queries -$p.dropped){
                throw "Resultados insuficientes en $id. Revisa la duracion y los contadores."
            }
            if($id -eq 'audit' -and (!$p.checked -or $v.regional.errors -or $p.used -ne $v.regional.samples)){throw 'Auditoria'}
        }
        if($id -eq 'v11' -and (!$v.bounds.gpu_grids -or $v.bounds.failed)){throw 'Control v11'}
        [pscustomobject]@{Test=$id;Mode=$v.mode;Ms=$v.wall_ms;Batches=$p.submissions;Used=$p.used;V11=$v.bounds.gpu_grids}
    }
    if($id -in 'par','audit' -and !$used){throw "Ninguna prediccion a tiempo en $id. Prueba un tramo mas largo."}
}
