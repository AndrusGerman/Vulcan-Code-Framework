#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Directorio,
    [string]$Nsight
)
$ErrorActionPreference='Stop'
$dir=(New-Item -ItemType Directory -Path $Directorio).FullName
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path -LiteralPath $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
$ff=Join-Path $PSScriptRoot 'ffmpeg.exe'
if(!(Test-Path -LiteralPath $ff)){$ff=Join-Path $PSScriptRoot 'ffmpeg/bin/ffmpeg.exe'}
if($Nsight){$Nsight=(Resolve-Path -LiteralPath $Nsight).Path}
Push-Location -LiteralPath $dir
try{
    & $ff -loglevel error -f lavfi -i 'testsrc2=size=528x304:rate=24:duration=4' -pix_fmt yuv420p10le -c:v ffv1 patron.mkv
    if($LASTEXITCODE){throw 'Patrón FFV1'}
    $records=@()
    $types=@('core','sync','gpu')
    if($Nsight){$types+='trace'}
    foreach($type in $types){
        $options=@("$dir/patron.mkv","$dir/$type.mkv",'--modo','vulkan','--rd30','--medir30','--flujo','--sin-perfil','--hilos',8,'--segundos',4,'--qp',30,'--preset','faster','--diagnostico28',$type)
        if($type -eq 'trace'){
            & $Nsight profile --show-output=true --trace=nvtx --sample=none --cpuctxsw=none --export=sqlite -o Perfil30 $exe @options *> "$type.log"
            if($LASTEXITCODE){throw 'Nsight Systems'}
            & $Nsight stats --report nvtx_sum --format csv Perfil30.sqlite *> stats.log
            if($LASTEXITCODE){throw 'Nsight stats'}
            $lines=Get-Content stats.log | Where-Object {$_ -match '^(Time \(%\)|[0-9])'}
            if($lines.Count -lt 2 -or !($lines -match 'Reconstructed map') -or !($lines -match 'Copy submit')){throw 'Faltan marcadores NVTX'}
            $lines|Set-Content Nsight30.csv -Encoding utf8
        }else{
            & $exe @options *> "$type.log"
            if($LASTEXITCODE){throw "Error en $type. Consulta $dir/$type.log"}
        }
        $rep=Get-Content "$type.json" -Raw|ConvertFrom-Json
        $v=$rep.runs[-1];$d=$v.rd28
        # Nsight puede guardar la salida del proceso solo en el informe. En trace
        # exige la evidencia de los rangos, el JSON final y la pista idéntica.
        $end=Select-String -Path "$type.log" -Pattern '\[vk28:end\]'
        $ended=($end -and ($end.Line -match 'errors=0 warnings=\d+ faults=0 callbacks='))
        if($type -eq 'trace' -and !$end){$ended=$d.nvtx_compiled -and (Test-Path Perfil30.nsys-rep)}
        if($rep.backend -ne 'RD30' -or !$v.rd30 -or $v.rd30.errors -or !$v.dependencies30.ctus -or !$v.rd29.read -or $v.rd29.read -ge $v.rd29.equivalent28 -or $rep.fallback25 -or $v.frames -ne 96 -or !$v.sha256 -or !$v.rd19.submissions -or $d.validation -ne $type -or
           $d.errors -or $d.devices -ne 1 -or $v.rd22.restarts25 -or $v.rd19.errors -or
           !$ended){throw "Validación incompleta en $type"}
        $records+=[pscustomobject]@{modo=$type;fotogramas=$v.frames;errores=$d.errors;avisos=$d.warnings;manifiestos=$d.loader_manifest_issues;dispositivos=$d.devices;copias=$d.copies;mapas=$v.rd19.submissions;ctu=$v.dependencies30.ctus;pares=$v.rd30.pairs;pendientes=$v.rd30.both_pending;sha256=$v.sha256}
    }
    $records|Export-Csv Validacion30.csv -Encoding utf8
    if(@($records.sha256|Sort-Object -Unique).Count -ne 1){throw 'Las pistas difieren entre modos'}
    $records|Format-Table modo,fotogramas,errores,avisos,manifiestos,dispositivos,copias,mapas
}finally{Pop-Location}
