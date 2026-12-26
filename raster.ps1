$enc='src/source/Lib/EncoderLib/EncCu.cpp'
$data=Get-Content -Raw $enc
$at=$data.IndexOf('void EncCu::xCompressCtu(')
if($at -lt 0){throw 'CTU layout'}
$data=$data.Insert($data.IndexOf('{',$at)+1,"`n  ::raster::Region regionPlan(cs.slice->poc,ctuRsAddr);`n")
Set-Content $enc ('#include "tz.hpp"'+"`n"+$data)
$file='src/source/Lib/EncoderLib/InterSearch.cpp'
$hdr='src/source/Lib/EncoderLib/InterSearch.h'
$decl=Get-Content $hdr -Raw
if(!$decl.Contains('const Pel*      piRefY;')){throw 'TZ reference'}
Set-Content $hdr $decl.Replace('const Pel*      piRefY;', 'const Pel*      piRefY; const Picture* stableFrame;')
$text=Get-Content -Raw $file
$text=$text.Replace('TZSearchStruct cStruct;', 'TZSearchStruct cStruct; cStruct.stableFrame=nullptr;').Replace('cStruct.piRefY        = buf.buf;', 'cStruct.piRefY = buf.buf; if(::raster::resident && refPic->isReconstructed.load())cStruct.stableFrame=refPic;')
$at=$text.IndexOf('  // raster search if distance is too big')
if($at -lt 0){throw 'Raster not found'}
$before=$text.LastIndexOf('  // start search',$at)
if($before -lt 0){throw 'Diamond layout'}
$text=$text.Insert($before,(Get-Content raster.inc -Raw)+"`n")
$stop=$text.IndexOf('    if( bFirstSearchStop',$before)
$text=$text.Insert($stop,@'
    // Once a full scan is indicated, start it while larger radii
    // are still being tested. Never speculate across a zero reset.
    if(::raster::dense && !prepared && iDist>=iRaster && iDist<iSearchRange &&
       cStruct.uiBestDistance>=unsigned(iRaster) && !(bNewZeroNeighbourhoodTest&&bTestZeroVector))
      tryRaster(sr,iRaster,true);

'@)
$at=$text.IndexOf('  // raster search if distance is too big')
foreach($kind in 0,1){
    $fn=if($kind){'xTZ8PointDiamondSearch ( cStruct, iStartX, iStartY, iDist, bStarRefinementCornersForDiamondDist1 );'}else{'xTZ8PointDiamondSearch( cStruct, iStartX, iStartY, iDist, bFirstCornersForDiamondDist1 );'}
    $index=$text.IndexOf($fn,$before)
    if($index -lt 0){throw 'Diamond probe layout'}
    $text=$text.Remove($index,$fn.Length).Insert($index,@"
int px=0,py=0;
      bool probed=::raster::dense && ::raster::audit && iDist==1 && crossProbe(iStartX,iStartY,px,py);
      $fn
      if(probed)::raster::sample($kind,px!=iStartX||py!=iStartY,px==cStruct.iBestX&&py==cStruct.iBestY);
"@)
}
$at=$text.IndexOf('  // raster search if distance is too big')
foreach($r in 'localsr','sr'){
    $d=if($r -eq 'localsr'){'iWindowSize'}else{'iRaster'}
    $begin=$text.IndexOf("for( iStartY = $r.top;",$at)
    $end=$text.IndexOf('xTZSearchFlush( cStruct );',$begin)
    if($begin -lt 0 -or $end -lt 0){throw 'Raster layout changed'}
    $text=$text.Insert($end+'xTZSearchFlush( cStruct );'.Length,"`n    }")
    $text=$text.Insert($begin,"if(!tryRaster($r,$d)){`n    ")
}
$dist='uiDist = distNoMv + m_pcRdCost->getCostOfVectorWithPredictor( cMvTest.hor, cMvTest.ver, 0 );'
if(!$text.Contains($dist)){throw 'Refinement cost changed'}
$text=$text.Replace($dist,'uiDist = distNoMv + vectorPrice;').Replace('Distortion distNoMv;',@'
const auto vectorPrice=m_pcRdCost->getCostOfVectorWithPredictor(cMvTest.hor,cMvTest.ver,0);
    // Only Q-pel. H-pel also uses the losing costs to select the next pattern.
    if(::raster::inter && iFrac==1 && vectorPrice>=uiDistBest)continue;
    Distortion distNoMv;
'@)
Set-Content $file ('#include <emmintrin.h>'+"`n"+'#include "tz.hpp"'+"`n"+$text)
