#requires -Version 7.0
[CmdletBinding()]
param(
 [Parameter(Mandatory)][string]$Original,
 [Parameter(Mandatory)][string]$Entrada,
 [Parameter(Mandatory)][string]$Directorio,
 [ValidateRange(0,9999999)][int]$Inicio=0,
 [ValidateRange(1,86400)][int]$Segundos=60,
 [ValidateRange(1,10)][int]$Rondas=2,
 [double]$Objetivo=98.70,
 [switch]$Estricto,
 [switch]$ProbarPool,
 [switch]$ExigirIdentidad
)
$ErrorActionPreference='Stop'
$old=(Resolve-Path -LiteralPath $Original).Path
$src=(Resolve-Path -LiteralPath $Entrada).Path
$exe=Join-Path $PSScriptRoot '../bin/vkcf.exe'
if(Test-Path "$PSScriptRoot/vkcf.exe"){$exe=Join-Path $PSScriptRoot 'vkcf.exe'}
$dir=(New-Item -ItemType Directory -Path $Directorio).FullName
$prevPool=$env:VKCF_RESET_POOL
$prevStrict=$env:VVC_STRICT30
$rows=@()
try {
    $env:VVC_STRICT30=if($Estricto){'1'}else{$null}
    $order=@('V30','SIMD','VKCF')
    if($ProbarPool){$order+='Pool'}
    for($i=1;$i -le $Rondas;$i++){
        if($i -gt 1){[array]::Reverse($order)}
        foreach($type in $order){
            $env:VKCF_RESET_POOL=if($type -eq 'Pool'){'1'}else{$null}
            $program=if($type -eq 'VKCF' -or $type -eq 'Pool'){$exe}else{$old}
            $options=if($type -eq 'SIMD'){@('--modo','cpu')}else{@('--modo','vulkan','--rd30')}
            $id=Join-Path $dir "$type-$i"
            & $program $src "$id.mkv" --inicio $Inicio --segundos $Segundos --hilos 8 --qp 30 --preset faster --flujo --sin-perfil @options *> "$id.log"
            if($LASTEXITCODE){throw "$type $i. Consulta $id.log"}
            $rep=Get-Content -LiteralPath "$id.json" -Raw|ConvertFrom-Json
            $v=$rep.runs[-1]
            if($rep.fallback25 -or !$v.sha256 -or $v.frames -lt 1 -or $v.steady_fps -le 0 -or $v.fps -le 0 -or
                ($type -eq 'SIMD' -and $v.mode -ne 'cpu') -or
                ($type -ne 'SIMD' -and ($rep.backend -ne 'RD30' -or $v.rd28.devices -ne 1 -or $v.rd28.errors -or $v.rd30.errors -or $v.rd22.restarts25))){throw "Ejecución inválida $id"}
            if($type -eq 'Pool' -and !$v.rd28.pool_resets){throw 'El experimento requiere bandas UHD con semáforos timeline'}
            $rows+=[pscustomobject]@{perfil=$type;ronda=$i;frames=$v.frames;fps=$v.fps;sostenido=$v.steady_fps;bytes=$v.video_bytes;sha256=$v.sha256;resets=[int]$v.rd28.pool_resets}
            $rows|Export-Csv "$dir/resultados.csv" -Encoding utf8
        }
    }
    if(@($rows.frames|Sort-Object -Unique).Count -ne 1){throw 'Diferente número de fotogramas'}
    $rates=@{}
    foreach($g in $rows|Group-Object perfil){
        $t=($g.Group|ForEach-Object {$_.frames/$_.sostenido}|Measure-Object -Sum).Sum
        $rates[$g.Name]=($g.Group.frames|Measure-Object -Sum).Sum/$t
    }
    $delta=100*($rates.VKCF/$rates.SIMD-1)
    $same=@($rows|Where-Object perfil -ne 'SIMD'|Select-Object -ExpandProperty sha256 -Unique).Count -eq 1
    $report=[ordered]@{fps=$rates;mejora_SIMD=$delta;variacion_v30=100*($rates.VKCF/$rates.V30-1);objetivo=$Objetivo;misma_pista=$same;estricto=[bool]$Estricto}
    $report|ConvertTo-Json|Set-Content "$dir/resumen.json"
    $report|Format-List
    if($ExigirIdentidad -and !$same){throw 'SHA-256 diferentes'}
    if($delta -lt $Objetivo){throw 'Rendimiento inferior al objetivo'}
} finally {
    $env:VKCF_RESET_POOL=$prevPool
    $env:VVC_STRICT30=$prevStrict
}
