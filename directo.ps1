param([Parameter(Mandatory)][string[]]$Informes,[Parameter(Mandatory)][string]$Destino)
$ErrorActionPreference='Stop'
if(Test-Path -LiteralPath $Destino){throw 'Usa un destino nuevo'}
$rows=@(foreach($path in $Informes){
    $r=Get-Content -Raw -LiteralPath $path -Encoding UTF8|ConvertFrom-Json
    $a=@($r.runs|Where-Object {$_.mode -eq 'cpu'})
    $b=@($r.runs|Where-Object {$_.mode -eq 'vulkan'})
    if($r.backend -ne 'Directo' -or $a.Count -ne 1 -or $b.Count -ne 1 -or !$r.identical){throw "Se necesita un par Directo verificado en $path"}
    $x=$a[0];$v=$b[0];$t=$v.tz_gpu;$d=$v.filters.dmvr;$s=$v.filters.sao_all
    if($v.sha256 -ne $x.sha256 -or $v.frames -ne $x.frames -or $d.errors -or $s.errors -or $t.errors){throw "Paridad incorrecta en $path"}
    [pscustomobject]@{
        Ensayo=[IO.Path]::GetFileNameWithoutExtension($path);Resolucion="$($v.width)x$($v.height)";Frames=$v.frames;Inicio=$r.start_seconds
        Limite=$t.limit;Auditoria=[bool]($d.checked -or $t.checked -or $s.checked);CPU_s=$x.wall_ms/1000;Vulkan_s=$v.wall_ms/1000
        Factor=$v.wall_ms/$x.wall_ms;SHA256=$v.sha256;TZ=$t.grids;Candidatos=$t.candidates;TZ_verificados=$t.checked
        DMVR=$v.direct.dmvr_winners;DMVR_verificados=$v.direct.dmvr_verified;SAO=$s.jobs;SAO_valores_verificados=$s.checked
        Envios_TZ=$v.gpu.batches;Envios_DMVR=$d.batches;Envios_SAO=$s.batches
        Shader_TZ_ms=$v.gpu.shader_ms;Shader_DMVR_ms=$d.shader_ms;Shader_SAO_ms=$s.shader_ms
        Espera_TZ_ms=$t.worker_ms;Espera_DMVR_ms=$d.worker_ms;Espera_SAO_ms=$s.worker_ms
    }
})
$dir=(New-Item -ItemType Directory -Path $Destino).FullName
$rows|Export-Csv -NoTypeInformation -Encoding UTF8 "$dir/Directo710.csv"
$json=ConvertTo-Json -InputObject $rows -Depth 4 -Compress
(Get-Content "$PSScriptRoot/directo.html" -Raw -Encoding UTF8).Replace('__DATA__',$json.Replace('<','\u003c'))|Set-Content "$dir/Directo710.html" -Encoding UTF8
