$file='src/source/Lib/EncoderLib/InterSearch.cpp'
$text=Get-Content -Raw $file
$at=$text.IndexOf('  // raster search if distance is too big')
if($at -lt 0){throw 'Raster not found'}
$text=$text.Insert($at,(Get-Content raster.inc -Raw)+"`n")
foreach($r in 'localsr','sr'){
    $d=if($r -eq 'localsr'){'iWindowSize'}else{'iRaster'}
    $begin=$text.IndexOf("for( iStartY = $r.top;",$at)
    $end=$text.IndexOf('xTZSearchFlush( cStruct );',$begin)
    if($begin -lt 0 -or $end -lt 0){throw 'Raster layout changed'}
    $text=$text.Insert($end+'xTZSearchFlush( cStruct );'.Length,"`n    }")
    $text=$text.Insert($begin,"if(!tryRaster($r,$d)){`n    ")
}
Set-Content $file ('#include "tz.hpp"'+"`n"+$text)
