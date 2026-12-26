param([Parameter(Mandatory)][string]$Original,[Parameter(Mandatory)][string]$Repeticion)
$ErrorActionPreference='Stop'
$a=Get-Content -LiteralPath $Original -Raw|ConvertFrom-Json
$b=Get-Content -LiteralPath $Repeticion -Raw|ConvertFrom-Json
foreach($k in 'rate','preset','threads','start_seconds','profile','version','backend'){
    if($a.$k -ne $b.$k){throw "Diferencia de configuracion $k"}
}
$x=$a.runs[0];$y=$b.runs[0]
foreach($k in 'width','height','frames','decoder','mode','pipeline','raster_simd'){
    if($x.$k -ne $y.$k){throw "Diferencia de entrada $k"}
}
if(!$x.field.pictures -or !$y.field.pictures -or $x.field.wrong -or $y.field.wrong){throw 'Fallo de campo'}
[pscustomobject]@{Frames=$x.frames;Primera=$x.wall_ms/1000;Segunda=$y.wall_ms/1000;VariacionTiempo=100*($y.wall_ms/$x.wall_ms-1);VariacionBytes=100*($y.video_bytes/$x.video_bytes-1);Identico=$x.sha256 -eq $y.sha256}
