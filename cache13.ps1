param(
 [Parameter(Mandatory)][string]$Entrada,
 [Parameter(Mandatory)][string]$Directorio,
 [int]$Inicio=0,[int]$Segundos=4,[int]$Hilos=8,
 [int]$Rondas=1,[switch]$Auditar,[switch]$SoloAuto
)
$ErrorActionPreference='Stop'
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path -LiteralPath $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
if($Segundos -lt 1 -or $Hilos -lt 1 -or $Inicio -lt 0 -or $Rondas -lt 1){throw 'Parametros incorrectos'}
New-Item -ItemType Directory -Path $Directorio|Out-Null
$hash=$null
$rows=foreach($round in 1..$Rondas){
    $tests=if($SoloAuto){'regional','auto'}else{'regional','4','6','8','auto'}
    if($round%2 -eq 0){[array]::Reverse($tests)}
    if($Auditar -and $round -eq 1){$tests+='audit'}
    foreach($id in $tests){
        $flags=switch($id){
            'audit'{'--modo','comparar','--verificar-multi'}
            'regional'{'--modo','cpu','--regional-cpu'}
            default{'--modo','vulkan','--multi','--cache-vram',$id}
        }
        $base="$Directorio/$round-$id"
        & $exe $Entrada "$base.mkv" @flags --segundos $Segundos --inicio $Inicio --qp 30 --hilos $Hilos --sin-perfil *> "$base.log"
        if($LASTEXITCODE){throw "Error $id. Consulta $base.log"}
        $v=(Get-Content "$base.json" -Raw|ConvertFrom-Json).runs[-1]
        if(!$hash){$hash=$v.sha256}
        if(!$hash -or $v.sha256 -ne $hash){throw "Hash $id"}
        $p=$v.multi
        if($id -ne 'regional'){
            if(!$p.used -or $p.errors -or $p.submissions -ne $v.gpu.batches -or $p.built+$p.reused -ne $p.references -or
                $p.used+$p.late+$p.missing -ne $p.queries -or $p.peak_slots -gt $p.slots -or $p.occupied -gt $p.buffer){
                throw "Resultados insuficientes en $id. Revisa la duracion y los contadores."
            }
            if($id -eq 'audit' -and (!$p.checked -or $v.regional.errors -or $p.used -ne $v.regional.samples)){throw 'Auditoria'}
        }
        [pscustomobject]@{Round=$round;Test=$id;Ms=$v.wall_ms;Slots=$p.slots;Allocated=$p.buffer;Used=$p.occupied;Uploads=$p.built;Reused=$p.reused;Reloaded=$p.reloads;Hints=$p.used;Hash=$hash}
    }
}
$rows|Export-Csv "$Directorio/cache.csv" -NoTypeInformation
$rows
