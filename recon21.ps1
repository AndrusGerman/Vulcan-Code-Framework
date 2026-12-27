# Apply after recon19.ps1. Each saved result belongs to one regular merge
# candidate in one invocation. No reuse by motion vector alone.
$path='EncoderLib/EncCu.cpp'
$code=Read-ReconSource $path
$code=Set-HotHook $code '  for( uint32_t noResidualPass = beginPass16; noResidualPass < 2; noResidualPass++ )' @'
  ::recon19::Saved21 saved21[8]{};
  for( uint32_t noResidualPass = beginPass16; noResidualPass < 2; noResidualPass++ )
'@
$code=Set-HotHook $code '      xEncodeInterResidual( tempCS, bestCS, partitioner, qp, false, noResidualPass, noResidualPass == 0 ? &mergeItem->noResidual : nullptr );' @'
      {
        auto* entry21=::recon19::v21 && isRglr && !resetCiip2Regular && mrgHadIdx<8 &&
          mergeItem->lumaPredReady && mergeItem->chromaPredReady ? saved21+mrgHadIdx : nullptr;
        if(entry21 && !forceNoResidual){
          for(unsigned k=0;k<2;k++)if((cu->interDir>>k)&1)
            entry21->fractional|=((cu->mv[k][0].hor|cu->mv[k][0].ver)&15)!=0;
        }
        ::recon19::Scope21 scope21(entry21);
        xEncodeInterResidual( tempCS, bestCS, partitioner, qp, false, noResidualPass, noResidualPass == 0 ? &mergeItem->noResidual : nullptr );
      }
'@
$code=Set-HotHook $code '            if(prune){' @'
            if(::recon19::v21){
              const bool uncertain=cu->rootCbf && (slice.TLayer<5 || advice<3 || fieldArea.width>=32);
              const bool split=leaf19 && cs.picture->recon19Map && fieldArea.width==fieldArea.height &&
                ::recon19::protect21(*cs.picture->recon19Map,fieldPos.x,fieldPos.y,fieldArea.width);
              if((uncertain||split) && (prune||reuseMerge||leaf19)){
                ++::recon19::s21.protectedRD;
                leaf19=false;prune=false;reuseMerge=false;
              }
            }
            if(prune){
'@
# xCheckBestMode is the only owner transfer for the regular skip candidate.
# CABAC and the distortion comparison only need syntax and its saved SSE.
$code=Set-HotHook $code '      cuECtx.bestCS = tempCS;' @'
      if(auto* saved=::recon19::current21; saved && saved->deferred){
        tempCS->getRecoBuf().copyFrom(tempCS->getPredBuf());
        saved->deferred=false;++::recon19::s21.restored;
      }
      cuECtx.bestCS = tempCS;
'@
Write-ReconSource $path $code

$path='EncoderLib/InterSearch.cpp'
$code=Read-ReconSource $path
$code=Set-HotHook $code '  const auto& statsMap=cs.picture->recon19Map;' @'
  auto* saved21=::recon19::current21;
  const bool replay21=skipResidual && saved21 && saved21->valid;
  const auto& statsMap=cs.picture->recon19Map;
'@
$code=Set-HotHook $code '  if(::recon19::enabled && statsMap && cu.predMode==MODE_INTER' '  if(!replay21 && ::recon19::enabled && statsMap && cu.predMode==MODE_INTER'
$code=Set-HotHook $code '    if(stationary||(plain20&&(!dx20||!dy20)&&std::abs(dx20)+std::abs(dy20)==8)){' @'
    const int length21=std::abs(dx20)+std::abs(dy20);
    if(stationary||(plain20&&(!dx20||!dy20)&&(length21==8||(::recon19::v21&&length21==4)))){
'@
$code=Set-HotHook $code '    cs.getRecoBuf().copyFrom(cs.getPredBuf() );' @'
    if(replay21 && !::recon19::audit)saved21->deferred=true;
    else cs.getRecoBuf().copyFrom(cs.getPredBuf() );
'@
$code=Set-HotHook $code '    Distortion distortion = 0;

    for (int comp = 0; comp < numValidComponents; comp++)' @'
    Distortion distortion = 0;
    if(replay21){
      ++::recon19::s21.reused;
      if(saved21->fractional)++::recon19::s21.fractional;
      if(saved21->gpu)++::recon19::s21.fromGpu;
      if(!::recon19::audit)distortion=saved21->dist;
    }
    if(!replay21 || ::recon19::audit)
    for (int comp = 0; comp < numValidComponents; comp++)
'@
$code=Set-HotHook $code '    cs.dist     = distortion;' @'
    if(replay21 && ::recon19::audit){
      ++::recon19::s21.verified;
      if(saved21->dist!=distortion)++::recon19::stats.errors;
    }
    cs.dist     = distortion;
'@
$code=Set-HotHook $code '  xEstimateInterResidualQT(cs, partitioner, ctxStart, &zeroDistortion, cached19?parts19:nullptr );' @'
  xEstimateInterResidualQT(cs, partitioner, ctxStart, &zeroDistortion, cached19?parts19:nullptr );
  if(one19 && saved21 && !saved21->valid){
    ++::recon19::s21.eligible;
    saved21->valid=true;saved21->dist=zeroDistortion;saved21->gpu=cached19;
  }
'@
Write-ReconSource $path $code
