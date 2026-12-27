param(
 [Parameter(Mandatory)][string]$Entrada,
 [Parameter(Mandatory)][string]$Directorio,
 [int]$Inicio=0,[int]$Segundos=1,[int]$Hilos=8,
 [switch]$Invertir,[switch]$Auditar
)
$ErrorActionPreference='Stop'
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path -LiteralPath $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
if($Segundos -lt 1 -or $Hilos -lt 1 -or $Inicio -lt 0){throw 'Parametros incorrectos'}
New-Item -ItemType Directory -Path $Directorio|Out-Null
$tests=@('regional','cpu','par')
if($Invertir){[array]::Reverse($tests)}
if($Auditar){$tests+='audit'}
$hash=$null
foreach($id in $tests){
    $flags=switch($id){
        'regional'{'--modo','cpu','--regional-cpu'}
        'cpu'{'--modo','cpu','--cotas-cpu'}
        'par'{'--modo','comparar','--cotas'}
        'audit'{'--modo','comparar','--verificar-cotas'}
    }
    & $exe $Entrada "$Directorio/$id.mkv" @flags --segundos $Segundos --inicio $Inicio --qp 30 --hilos $Hilos --sin-perfil
    if($LASTEXITCODE){throw "Error $id"}
    $r=Get-Content "$Directorio/$id.json" -Raw|ConvertFrom-Json
    foreach($v in $r.runs){
        if(!$hash){$hash=$v.sha256}
        if(!$hash -or $v.sha256 -ne $hash){throw "Hash $id"}
        $b=$v.bounds
        if($v.mode -eq 'vulkan' -and (!$b.gpu_grids -or $b.failed -or $b.errors)){throw "GPU $id"}
        if($id -eq 'cpu' -and (!$b.grids -or $b.gpu_grids)){throw 'Cotas CPU'}
        if($id -eq 'audit' -and $v.mode -eq 'vulkan' -and
            ($b.checked -ne $b.gpu_candidates -or !$b.sad.pairs -or $b.sad.pairs -gt $b.baseline.pairs -or
             $b.sad.calls+$b.skipped_groups -ne $b.baseline.calls)){throw 'Contadores SAD'}
        [pscustomobject]@{Test=$id;Mode=$v.mode;Ms=$v.wall_ms;Candidates=$b.candidates;Skipped=$b.skipped_candidates}
    }
}
