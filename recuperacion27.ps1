#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Entrada,
    [Parameter(Mandatory)][string]$Directorio,
    [ValidateRange(0,9999999)][int]$Inicio=0,
    [switch]$Auditar
)
$ErrorActionPreference='Stop'
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path -LiteralPath $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
$src=(Resolve-Path -LiteralPath $Entrada).Path
$dir=(New-Item -ItemType Directory -Path $Directorio).FullName
$profile=if($Auditar){'--auditar27'}else{'--rd27'}

    foreach($id in 'control','replay'){

        & $exe $src "$dir/$id.mkv" --modo vulkan $profile --flujo --inicio $Inicio --segundos 1 --preset faster --qp 30 --hilos 8 --sin-perfil *> "$dir/$id.log"
        if($LASTEXITCODE){throw "$id terminó con código $LASTEXITCODE"}
        $rep=Get-Content "$dir/$id.json" -Raw|ConvertFrom-Json
        $run=$rep.runs[-1]
        if($rep.fallback25 -or $run.rd19.errors -or $run.multi.errors -or $run.rd18.errors){throw "Error de GPU en $id"}
        if(!$run.rd22.uhd_guard -or $run.rd22.isolated25 -or $run.rd19.submissions -or $run.rd22.restarts25 -or
           !(Select-String -Path "$dir/$id.log" -SimpleMatch 'UHD guard') -or (Select-String -Path "$dir/$id.log" -Pattern 'idle=-4|DeviceLost')){
            throw 'Se requiere UHD y el dispositivo auxiliar desactivado'
        }
        if($id -eq 'control'){
            if($run.rd22.restarts25){throw 'El control reinició el dispositivo'}
            $hash=$run.sha256
            $count=$run.frames
        }elseif(!$hash -or $hash -ne $run.sha256 -or $count -ne $run.frames){
            throw 'Diferencia al repetir la prueba'
        }
    }
    [pscustomobject]@{cuadros=$count;sha256=$hash;reinicios=$run.rd22.restarts25;salida=0}
