# Apply after RD21. Only reuse the immutable prediction of the same merge item.
$path='EncoderLib/EncCu.cpp'
$code=Read-ReconSource $path
$code=Set-HotHook $code '      PelUnitBuf  dstPredBuf = tempCS->getPredBuf();' @'
      PelUnitBuf  dstPredBuf = tempCS->getPredBuf();
      PelUnitBuf  source22;
'@
$code=Set-HotHook $code '          dstPredBuf.copyFrom( mergeItem->getPredBuf( localUnitArea ), mergeItem->lumaPredReady, mergeItem->chromaPredReady );' @'
        {
          if(::recon19::v22 && forceNoResidual && isRglr && mrgHadIdx<8 && saved21[mrgHadIdx].valid &&
             !::recon19::audit && !m_pcEncCfg->m_SBT && mergeItem->lumaPredReady && mergeItem->chromaPredReady){
            source22=mergeItem->getPredBuf(localUnitArea);
            saved21[mrgHadIdx].source=&source22;
            ++::recon19::s22.copies;
          }else dstPredBuf.copyFrom(mergeItem->getPredBuf(localUnitArea),mergeItem->lumaPredReady,mergeItem->chromaPredReady);
        }
'@
$code=Set-HotHook $code '        tempCS->getRecoBuf().copyFrom(tempCS->getPredBuf());' @'
        if(saved->source){
          tempCS->getPredBuf().copyFrom(*static_cast<PelUnitBuf*>(saved->source));
          ++::recon19::s22.restored;
        }
        tempCS->getRecoBuf().copyFrom(tempCS->getPredBuf());
'@
Write-ReconSource $path $code
$path='EncoderLib/InterSearch.cpp'
$code=Read-ReconSource $path
$code=Set-HotHook $code '      cached19=::recon19::lookup(*statsMap,dir,cu.Y().x,cu.Y().y,pred,sums,plain20,dx20,dy20,&coded20);' @'
      // The alternate half-sample filter is a distinct predictor.
      const bool identity22=plain20 && (!::recon19::v22 || cu.imv!=IMV_HPEL);
      cached19=::recon19::lookup(*statsMap,dir,cu.Y().x,cu.Y().y,pred,sums,identity22,dx20,dy20,&coded20);
'@
$code=Set-HotHook $code '  // we''ve now encoded the CU, and so have a valid bit cost' @'
  // A bounded exact path for single YUV 4:2:0 TUs. CBF=0 means the
  // residual memory may be stale. Joint chroma has both planes.
  bool onDevice22=false;
  uint32_t dist22[3]{};
  if(::recon19::v22 && statsMap && one19 && cu.rootCbf && cs.tus.size()==1 &&
     (cu.lwidth()==16 || cu.lwidth()==32) && cu.lwidth()==cu.lheight() &&
     numValidComponents==3 && luma && chroma && ::recon19::claim22(*statsMap)){
    ::recon19::Plane22 buffers[3]{};
    bool valid=true;
    for(int i=0;i<3;i++){
      const auto id=ComponentID(i);
      const auto pr=cs.getPredBuf(id),re=cs.getResiBuf(id);
      const auto org=cs.getOrgBuf(id);
      auto dst=cs.getRecoBuf(id);
      const auto& range=cs.slice->clpRngs[id];
      const unsigned n=cu.lwidth()>>(i?1:0);
      valid=valid && range.min()==0 && range.max()==1023 &&
            pr.width==n && pr.height==n && re.width==n && re.height==n &&
            org.width==n && org.height==n && dst.width==n && dst.height==n;
      const bool coded=TU::getCbf(firstTU,id) || (i && firstTU.jointCbCr);
      buffers[i]={pr.buf,coded?re.buf:nullptr,org.buf,dst.buf,pr.stride,re.stride,org.stride,dst.stride};
    }
    if(valid)onDevice22=::recon19::reconstruct22(buffers,cu.lwidth(),dist22);
  }
  // we've now encoded the CU, and so have a valid bit cost
'@
$code=Set-HotHook $code '    // Block by block: a block without a residual (a zero cbf, unless joint CbCr codes the chroma) reconstructs to the' @'
    if(!onDevice22)
    // Block by block: a block without a residual (a zero cbf, unless joint CbCr codes the chroma) reconstructs to the
'@
$code=Set-HotHook $code '    finalDistortion += m_pcRdCost->getDistPart( org, reco, sps.bitDepths[toChannelType(compID)], compID, DF_SSE );' @'
    finalDistortion += onDevice22 ? m_pcRdCost->weight19(compID,dist22[comp]) :
      m_pcRdCost->getDistPart(org,reco,sps.bitDepths[toChannelType(compID)],compID,DF_SSE);
'@
Write-ReconSource $path $code
