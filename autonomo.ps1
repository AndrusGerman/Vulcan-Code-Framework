param(
 [Parameter(Mandatory)][string]$Entrada,
 [Parameter(Mandatory)][string]$Directorio,
 [int]$Inicio=0,[int]$Segundos=4,[int]$Hilos=8,[int]$Rondas=1,
 [switch]$Auditar,[switch]$Perfiles
)
$ErrorActionPreference='Stop'
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path -LiteralPath $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
if($Segundos -lt 1 -or $Hilos -lt 1 -or $Inicio -lt 0 -or $Rondas -lt 1){throw 'Parametros incorrectos'}
New-Item -ItemType Directory -Path $Directorio|Out-Null
$hash=$null
$rows=foreach($round in 1..$Rondas){
    $tests=if($Perfiles){'regional','8','16','32','auto'}else{'regional','auto'}
    if($round%2 -eq 0){[array]::Reverse($tests)}
    if($Auditar -and $round -eq 1){$tests+='audit'}
    foreach($id in $tests){
        $flags=switch($id){
            'audit'{'--modo','comparar','--verificar-autonomo'}
            'regional'{'--modo','cpu','--regional-cpu'}
            default{'--modo','vulkan','--autonomo','--cache-vram',$id}
        }
        $base="$Directorio/$round-$id"
        & $exe $Entrada "$base.mkv" @flags --segundos $Segundos --inicio $Inicio --qp 30 --hilos $Hilos --sin-perfil *> "$base.log"
        if($LASTEXITCODE){throw "Error $id. Consulta $base.log"}
        $report=Get-Content "$base.json" -Raw|ConvertFrom-Json
        $v=$report.runs[-1]
        if(!$hash){$hash=$v.sha256}
        if(!$hash -or $v.sha256 -ne $hash -or !$report.identical){throw "Hash $id"}
        $p=$v.multi
        $a=$v.autonomous
        if($id -ne 'regional'){
            if(!$p.used -or $p.errors -or $v.tz_gpu.errors -or $v.regional.errors -or
               $p.submissions+$a.copy_batches+$a.tz_batches -ne $v.gpu.batches -or
               $p.built+$p.reused -ne $p.references -or $p.peak_slots -gt $a.high -or $p.occupied -gt $a.peak_bytes -or
               $a.original_sent -gt $a.original_raw){throw "Contadores incorrectos o faltan muestras en $id"}
            if($id -eq 'audit' -and (!$a.tz_grids -or $a.tz_checked -ne $a.tz_candidates -or !$p.checked -or $p.used -ne $v.regional.samples)){throw 'Auditoria'}
        }
        [pscustomobject]@{Round=$round;Test=$id;Ms=$v.wall_ms;Slots=$a.high;PeakBytes=$a.peak_bytes;Reuse=$p.reused;Reloads=$p.reloads;SAD=$a.reused_sads;TZ=$a.tz_grids;Candidates=$a.tz_candidates;Hash=$hash}
    }
}
$rows|Export-Csv "$Directorio/autonomo.csv" -NoTypeInformation
$rows
