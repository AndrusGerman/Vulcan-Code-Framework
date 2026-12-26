param(
 [Parameter(Mandatory)][string]$Entrada,
 [Parameter(Mandatory)][string]$Directorio,
 [int]$Inicio=0,[int]$Segundos=1,[int]$Hilos=8,
 [switch]$Invertir
)
$ErrorActionPreference='Stop'
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path -LiteralPath $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
if($Segundos -lt 1 -or $Inicio -lt 0 -or $Hilos -lt 1){throw 'Parametros incorrectos'}
New-Item -ItemType Directory -Path $Directorio|Out-Null
$order=if($Invertir){'pool','fresh'}else{'fresh','pool'}
$hash=$null
foreach($id in ($order+'study')){
    $flags=@('--modo','vulkan','--regional','--repetir','4')
    if($id -eq 'pool'){$flags+='--reusar-vk'}
    if($id -eq 'study'){$flags=@('--modo','comparar','--investigar')}
    & $exe $Entrada "$Directorio/$id.mkv" @flags --inicio $Inicio --segundos $Segundos --qp 30 --hilos $Hilos --sin-perfil
    if($LASTEXITCODE){throw $id}
    $r=Get-Content "$Directorio/$id.json" -Raw|ConvertFrom-Json
    foreach($v in $r.runs){
        if(!$hash){$hash=$v.sha256}
        if(!$hash -or $hash -ne $v.sha256){throw "Hash $id"}
        $g=$v.regional
        if(!$g.device){continue}
        if($g.errors -or $v.field.wrong -or ($g.reused -ne ($id -eq 'pool' -and $v.round -gt 1))){throw "Error regional $id"}
        if($id -eq 'study' -and (!$g.hits -or $g.samples -ne $g.hits -or !$g.checked -or !$g.oracle)){throw 'Faltan muestras. Aumenta Segundos.'}
        [pscustomobject]@{Test=$id;Round=$v.round;InitMs=$v.gpu.init_ms;WallMs=$v.wall_ms;Hits=$g.hits}
    }
}
