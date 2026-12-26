# Compare paired inter reports for exactly the same encoded picture sequence.
param(
    [Parameter(Mandatory=$true)][string] $Anterior,
    [Parameter(Mandatory=$true)][string] $Actual
)
$ErrorActionPreference='Stop'
function Read-InterBenchmark([string]$Path){
    $doc=Get-Content -LiteralPath $Path -Raw -Encoding UTF8 | ConvertFrom-Json
    if(!$doc.identical -or $doc.profile -or !$doc.runs.Count){throw "Informe sin paridad o con perfilado activo en $Path"}
    $ref=$doc.runs[0]
    $batches=0L
    $work=0L
    $pairs=@()
    foreach($round in ($doc.runs | Group-Object round)){
        $cpu=@($round.Group | Where-Object mode -eq 'cpu')
        $gpu=@($round.Group | Where-Object mode -eq 'vulkan')
        if($cpu.Count -ne 1 -or $gpu.Count -ne 1 -or !$gpu[0].tz_gpu.inter -or $gpu[0].tz_gpu.checked -or $gpu[0].tz_gpu.errors -or !$gpu[0].gpu.batches){
            throw "Se requiere un par CPU e inter sin auditoria por ronda en $Path"
        }
        foreach($pass in $round.Group){
            if(!$pass.raster_simd -or !$pass.pipeline -or $pass.wall_ms -le 0 -or $pass.sha256 -ne $ref.sha256 -or $pass.frames -ne $ref.frames -or $pass.decoder -ne $ref.decoder -or $pass.threads -ne $ref.threads){throw "Condiciones distintas en $Path"}
        }
        $batches+=$gpu[0].gpu.batches
        $work+=$gpu[0].tz_gpu.candidates
        $pairs+=[pscustomobject]@{
            Version=$doc.version
            Ronda=$round.Name
            CPU_ms=[math]::Round($cpu[0].wall_ms,2)
            Vulkan_ms=[math]::Round($gpu[0].wall_ms,2)
            Cambio_pct=[math]::Round(100*($gpu[0].wall_ms/$cpu[0].wall_ms-1),3)
            Envios=$gpu[0].gpu.batches
            Candidatos=$gpu[0].tz_gpu.candidates
        }
    }
    if(!$work){throw "Sin candidatos en $Path"}
    [pscustomobject]@{
        Key=@($ref.sha256,$ref.frames,$ref.decoder,$ref.threads,$doc.preset,$doc.start_seconds,$pairs.Count) -join '/'
        Pairs=$pairs
        Batches=$batches
        Work=$work
    }
}
$old=Read-InterBenchmark $Anterior
$new=Read-InterBenchmark $Actual
if($old.Key -ne $new.Key){throw 'Se requieren el mismo flujo, ajustes y numero de rondas'}
$old.Pairs+$new.Pairs | Format-Table -AutoSize
[pscustomobject]@{
    Envios_pct=[math]::Round(100*($new.Batches/$old.Batches-1),2)
    Candidatos_pct=[math]::Round(100*($new.Work/$old.Work-1),2)
    Candidatos_por_envio_pct=[math]::Round(100*(($new.Work/$new.Batches)/($old.Work/$old.Batches)-1),2)
}
