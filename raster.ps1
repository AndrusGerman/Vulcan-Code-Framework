$sl='src/source/Lib/EncoderLib/EncSlice.cpp'
$slice=Get-Content $sl -Raw
$slice=$slice.Insert($slice.IndexOf('{',$slice.IndexOf('struct CtuEncParam'))+1,"`n  ::ctumeter::Task timing;`n")
$offset=$slice.IndexOf('bool EncSlice::xProcessCtuTask(')
$pos=$slice.IndexOf('// process ctu',$offset)
$end=$slice.IndexOf('if( checkReadyState )',$pos)
$checks=$slice.Substring($pos,$end-$pos)
if(([regex]::Matches($checks,'return false;')).Count -ne 4){throw 'CTU dependencies changed'}
for($n=0;$n -lt 4;$n++){
    $k=$checks.IndexOf('return false;')
    $checks=$checks.Remove($k,13).Insert($k,"return currState==CTU_ENCODE ? ctuEncParam->timing.blocked($n) : false;")
}
$slice=$slice.Remove($pos,$end-$pos).Insert($pos,$checks)
$call='encCu.encodeCtu( pic, lineEncRsrc->m_prevQp, ctuPosX, ctuPosY );'
if(!$slice.Contains($call)){throw 'CTU call'}
$slice=$slice.Replace($call, 'auto startedCTU=::trace::active ? ::trace::Clock::now() : ::trace::Clock::time_point{};'+[char]10+$call+[char]10+'if(::trace::active)ctuEncParam->timing.finish(slice.poc,ctuRsAddr,startedCTU);')
Set-Content $sl ('#include "ctumeter.hpp"'+[char]10+$slice)
$enc='src/source/Lib/EncoderLib/EncCu.cpp'
$data=Get-Content -Raw $enc
$at=$data.IndexOf('void EncCu::xCompressCtu(')
if($at -lt 0){throw 'CTU layout'}
$data=$data.Insert($data.IndexOf('{',$at)+1,"`n  ::raster::Region regionPlan(cs.slice->poc,ctuRsAddr);`n")
$data=$data.Insert($data.IndexOf('{',$at)+1,"`n"+(Get-Content field-ctu.inc -Raw)+"`n")
$me='if( xTryInterMeMode( cs, partitioner ) )'
$idx=$data.IndexOf($me,$data.IndexOf('void EncCu::xCompressCU('))
if($idx -lt 0){throw 'Inter RD layout'}
$data=$data.Remove($idx,$me.Length).Insert($idx,@'
const auto fieldArea=partitioner.currArea().lumaSize();
          const auto fieldPos=partitioner.currArea().lumaPos();
          bool reuseMerge=::field::adaptive && cu && cu->mergeFlag && bestCS->cost!=MAX_DOUBLE &&
            bestCS->cus.size()==1 && !isBoundary && partitioner.chType==CH_L &&
            (cu->skip || !cu->rootCbf || (fieldArea.width<=16&&fieldArea.height<=16&&
              ::field::flat(slice.poc,fieldPos.x,fieldPos.y,fieldArea.width,fieldArea.height))) &&
            ::field::structure(slice.poc,fieldPos.x,fieldPos.y,fieldArea.width,fieldArea.height)==1;
          if(reuseMerge)++::field::rd;
          if( !reuseMerge && xTryInterMeMode( cs, partitioner ) )
'@)
$imv='if( xTryInterImvMode( cs, partitioner ) )'
$imvPos=$data.IndexOf($imv,$idx)
if($imvPos -lt 0){throw 'IMV layout'}
$data=$data.Remove($imvPos,$imv.Length).Insert($imvPos,'if( !reuseMerge && xTryInterImvMode( cs, partitioner ) )')
$endSplit='  return m_pcEncCfg->m_qtbttSpeedUp <= 1 || !!cuECtx.doMoreSplits;'
$splitPos=$data.IndexOf($endSplit,$data.IndexOf('bool EncCu::xTrySplit('))
if($splitPos -lt 0){throw 'Split layout'}
$data=$data.Insert($splitPos,@'
  // Preserve implicit splits, channel constraints and an admissible leaf.
  if(::field::adaptive && !isBoundary && !cuECtx.qtEnforced && partitioner.chType==CH_L &&
     !slice.isIntra() && bestCS && bestCS->cost!=MAX_DOUBLE && bestCS->cus.size()==1 &&
     bestCU && !CU::isIntra(*bestCU) && (m_pcEncCfg->m_qtbttSpeedUp<=1 || cuECtx.doMoreSplits)){
    const auto pos=partitioner.currArea().lumaPos();
    int region=::field::structure(slice.poc,pos.x,pos.y,width,partitioner.currArea().lumaSize().height);
    bool leaf=region==1 && (!bestCU->rootCbf || (width<=32 && bestCU->mergeFlag) ||
        ::field::flat(slice.poc,pos.x,pos.y,width,partitioner.currArea().lumaSize().height));
    bool axis=((region==2||region==4) && (split==CU_HORZ_SPLIT||split==CU_TRIH_SPLIT)) ||
              ((region==3||region==5) && (split==CU_VERT_SPLIT||split==CU_TRIV_SPLIT));
    if(leaf||axis){
      if(split==CU_QUAD_SPLIT)cuECtx.didQuadSplit=false;
      if(split==CU_HORZ_SPLIT)cuECtx.didHorzSplit=false;
      if(split==CU_VERT_SPLIT)cuECtx.didVertSplit=false;
      if(leaf)++::field::leaves;else ++::field::directional;
      return false;
    }
  }
  // Turbo only. Never suppress mandatory splits, chroma or the sole valid mode.
  if(::field::turbo && !isBoundary && !cuECtx.qtEnforced && partitioner.chType==CH_L &&
     (split==CU_QUAD_SPLIT||split==CU_TRIH_SPLIT||split==CU_TRIV_SPLIT||split==CU_HORZ_SPLIT||split==CU_VERT_SPLIT) &&
     bestCS && bestCS->cost!=MAX_DOUBLE && bestCS->cus.size()==1 && bestCU && (!bestCU->rootCbf || (width<=16 && split!=CU_QUAD_SPLIT)) && !slice.isIntra() &&
     (m_pcEncCfg->m_qtbttSpeedUp<=1 || cuECtx.doMoreSplits)){
    auto pos=partitioner.currArea().lumaPos();
    if(::field::quiet(slice.poc,pos.x,pos.y,width,partitioner.currArea().lumaSize().height)){
      if(split==CU_QUAD_SPLIT)cuECtx.didQuadSplit=false;
      if(split==CU_HORZ_SPLIT)cuECtx.didHorzSplit=false;
      if(split==CU_VERT_SPLIT)cuECtx.didVertSplit=false;
      ++::field::splits;return false;
    }
  }

'@)
Set-Content $enc ('#include "field.hpp"'+"`n"+'#include "tz.hpp"'+"`n"+$data)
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
    if((::raster::dense||(::coop::enabled&&!::raster::audit)) && !prepared && iDist>=iRaster && iDist<iSearchRange &&
       cStruct.uiBestDistance>=unsigned(iRaster) && !(bNewZeroNeighbourhoodTest&&bTestZeroVector&&!bBestCandidateZero))
      tryRaster(sr,iRaster,true);

'@)
$at=$text.IndexOf('  // raster search if distance is too big')
$zero=$text.IndexOf('        if( bTestZeroVectorStop',$stop)
if($zero -lt 0 -or $zero -ge $at){throw 'Zero diamond layout'}
$text=$text.Insert($zero,@'
        // The second diamond is now past its small radii. Larger
        // displacements can still win without shrinking this grid.
        if((::raster::dense||(::coop::enabled&&!::raster::audit)) && !prepared && iDist>=iRaster && iDist<(iSearchRange>>1)
            && cStruct.uiBestDistance>=unsigned(iRaster))
          tryRaster(sr,iRaster,true);

'@)
$at=$text.IndexOf('  // raster search if distance is too big')
$point=$text.IndexOf('  // calculate only 2 missing points',$stop)
if($point -lt 0 -or $point -ge $at){throw 'Refinement layout'}
$text=$text.Insert($point,@'
  // The remaining two-point refinement can only assign distances
  // 0 or 2, both below the raster spacing (5 or 8).
  if((::raster::dense||(::coop::enabled&&!::raster::audit)) && !prepared && bUseAdaptiveRaster && cStruct.uiBestDistance==1){
    SearchRange reduced=sr;
    reduced.left/=2;reduced.right/=2;reduced.top/=2;reduced.bottom/=2;
    tryRaster(reduced,iRaster+1,true);
  }

'@)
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
# Keep the original AVX2 implementation for control runs. The regional
# specialization checks a lower bound at 8 sampled rows for width 32
# and every 4 for wider blocks. No partial SAD can win.
$avx='src/source/Lib/CommonLib/x86/RdCostX86.h'
$srcAVX=Get-Content $avx -Raw
$at=$srcAVX.IndexOf('static void xGetFourSads_AVX2(')
$tpl=$srcAVX.LastIndexOf('template<int iWidth>', $at)
$srcAVX=$srcAVX.Remove($tpl,'template<int iWidth>'.Length).Insert($tpl,'template<int iWidth,bool regionalScan=false,bool multiScan=false>')
$srcAVX=$srcAVX.Replace('8 / rowsPerWidening','(regionalScan && iWidth>=64 ? 4 : 8) / rowsPerWidening')
$srcAVX=$srcAVX.Replace('iWidth >= 64 && --blocksUntilCheck','(iWidth >= 64 || (regionalScan && iWidth==32)) && --blocksUntilCheck')
$srcAVX=$srcAVX.Replace('const int    rowsPerWidening = 16 * 16 / iWidth;', 'const int    rowsPerWidening = multiScan ? (iWidth>=64 ? 2 : 128/iWidth) : 16 * 16 / iWidth;')
$srcAVX=$srcAVX.Replace('(regionalScan && iWidth>=64 ? 4 : 8) / rowsPerWidening','multiScan ? 1 : (regionalScan && iWidth>=64 ? 4 : 8) / rowsPerWidening')
$srcAVX=$srcAVX.Replace('(iWidth >= 64 || (regionalScan && iWidth==32))','(multiScan || iWidth >= 64 || (regionalScan && iWidth==32))')
$srcAVX=$srcAVX.Replace('= xGetFourSads_AVX2<16>;', '= ::multi13::active ? &xGetFourSads_AVX2<16,true,true> : &xGetFourSads_AVX2<16>;')
$exitLine='return;   // all four lose whatever the remaining rows add, and the caller only compares'
$finishLine='  storeSums( sum32_0, sum32_1, sum32_2, sum32_3 );'
$eightLine='  xStoreFourSads( _mm_hadd_epi32('
foreach($needle in $exitLine,$finishLine,$eightLine){if(!$srcAVX.Contains($needle)){throw 'SAD counter hook missing'}}
$srcAVX=$srcAVX.Replace($exitLine,"::regional::measured(iWidth,y,rows,rowStep); $exitLine")
$endSAD=$srcAVX.LastIndexOf($finishLine,$srcAVX.IndexOf('static void xGetFourSads8_AVX2'))
$srcAVX=$srcAVX.Insert($endSAD,"  ::regional::measured(iWidth,rows,rows,rowStep);`n")
$srcAVX=$srcAVX.Replace($eightLine,"  ::regional::measured(8,rows,rows,rowStep);`n"+$eightLine)
foreach($width in 32,64,128){
 $original="= xGetFourSads_AVX2<$width>;"
 if(!$srcAVX.Contains($original)){throw 'AVX2 four-position entry missing'}
 $srcAVX=$srcAVX.Replace($original,"= ::multi13::active ? &xGetFourSads_AVX2<$width,true,true> : ::regional::active ? &xGetFourSads_AVX2<$width,true> : &xGetFourSads_AVX2<$width,false>;")
}
[IO.File]::WriteAllText((Resolve-Path $avx),'#include "regional.hpp"'+"`n"+$srcAVX)
Set-Content $file ('#include "field.hpp"'+"`n"+'#include "coop.hpp"'+"`n"+'#include <emmintrin.h>'+"`n"+'#include "tz.hpp"'+"`n"+$text)
