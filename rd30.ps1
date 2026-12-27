# Apply after RD27. No dependency is bypassed by the readiness profiler.
$path='EncoderLib/EncSlice.cpp'
$code=Read-ReconSource $path
# Avoid a full copy of the CTU address vector on every comparison, in all modes.
$code=Set-HotHook $code 'bool operator!=(CtuTsIterator other) const' 'bool operator!=(const CtuTsIterator& other) const'
$code=Set-HotHook $code '        auto startedCTU=ctuEncParam->start16;' @'
        if(!resume)ctuEncParam->timing.dep.begin();
        if(::rd30::enabled&&!handle){
          ::rd30::scratch.begin(slice.poc);
          if(!slice.isIntra())::multi13::bind30(slice.poc);
        }
        auto startedCTU=ctuEncParam->start16;
'@
$code=Set-HotHook $code 'if(::trace::active)ctuEncParam->timing.finish(slice.poc,ctuRsAddr,startedCTU);' @'
        if(::rd30::enabled&&!handle)::rd30::scratch.flush();
        ctuEncParam->timing.dep.end();
        if(::trace::active)ctuEncParam->timing.finish(slice.poc,ctuRsAddr,startedCTU);
'@
Write-ReconSource $path $code
$path='EncoderLib/InterSearch.cpp'
$code=Read-ReconSource $path
$code='#include "rd30.hpp"'+[char]10+$code
$code=Set-HotHook $code '  xEstimateInterResidualQT(cs, partitioner, ctxStart, &zeroDistortion, cached19?parts19:nullptr );' @'
  // A zero-MV uniprediction at reference 0 has identical pixels across
  // aligned parent/child partitions of this CTU. Reweight after summing.
  bool fromTiles=false;
  if(::rd30::enabled && !cached19 && one19 && luma && chroma && numValidComponents==3 &&
     ::rd30::scratch.owner==cu.slice->poc && (cu.interDir==1||cu.interDir==2) &&
     !cu.geo && !cu.affine && !cu.ciip && !cu.mmvdMergeFlag && cu.mergeType==MRG_TYPE_DEFAULT_N &&
     !cs.pps->weightPred && !cs.pps->weightedBiPred && sps.chromaFormatIdc==VVENC_CHROMA_420 &&
     ((cu.Y().x|cu.Y().y|cu.lwidth()|cu.lheight())&15)==0){
    const unsigned list=cu.interDir==2;
    if(cu.refIdx[list]==0&&!cu.mv[list][0].hor&&!cu.mv[list][0].ver){
      const CPelBuf planes[]={cs.getResiBuf(COMP_Y),cs.getResiBuf(COMP_Cb),cs.getResiBuf(COMP_Cr)};
      uint64_t sums[3]{};
      ::rd30::distortion(list,cu.Y().x,cu.Y().y,cu.lwidth(),cu.lheight(),planes,sums);
      fromTiles=true;
      for(int k=0;k<3;k++){
        auto c=ComponentID(k);
        parts19[k]=m_pcRdCost->weight19(c,sums[k]);
        if(::recon19::audit && parts19[k]!=m_pcRdCost->getDistPart(cs.getOrgBuf(c),cs.getPredBuf(c),10,c,DF_SSE)){
          fromTiles=false;++::rd30::mismatch;++::recon19::stats.errors;
        }
      }
    }
  }
  xEstimateInterResidualQT(cs, partitioner, ctxStart, &zeroDistortion, (cached19||fromTiles)?parts19:nullptr );
'@
Write-ReconSource $path $code

$path='Utilities/NoMallocThreadPool.cpp'
$code=Read-ReconSource $path
$code='#include "rd30.hpp"'+[char]10+$code
$code=Set-HotHook $code '  const bool useHints=(::multi13::balance && (rescheduled || spinning));' @'
  const bool useHints=(::multi13::balance && (rescheduled || spinning));
  // The cursor rotates after each task. Every fourth search prioritizes
  // the oldest picture. Readiness and barriers always have final authority.
  static thread_local unsigned rotation30=0;
  const bool takeReady30=useHints && rescheduled && ::rd30::rotate && ((++rotation30&3u)!=0);
'@
$code=Set-HotHook $code '    if(priority==0 || (useHints && priority<=bound171 &&' '    if(priority==0 || takeReady30 || (useHints && priority<=bound171 &&'
Write-ReconSource $path $code
