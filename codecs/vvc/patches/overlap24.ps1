# The encoder thread alone owns picture lists and the Vulkan submission ring.
$path24='src/source/Lib/CommonLib/MCTF.cpp'
$code24=[IO.File]::ReadAllText((Resolve-Path $path24)).Replace("`r","")
$code24=Set-HotHook $code24 '      filter( picFifo, filterIdx );' @'
      filter( picFifo, filterIdx );
      // Also runs after the early BIM return. Do not publish the picture first.
      if(::mctf23::overlap)
        ::mctf23::finishBlend(m_filterPoc,*picFifo[filterIdx],[this]{pollStartStage();});
'@
$code24=Set-HotHook $code24 '  m_filterPoc += 1;' @'
  m_filterPoc += 1;
  // The FIFO is POC ordered. Prime eligible future searches in order,
  // and only after the entire initial reference window has arrived.
  if(::mctf23::overlap && !m_encCfg->m_fga &&
     m_encCfg->m_vvencMCTF.MCTFFutureReference && !::mctf23::busy()){
    for(auto next:picList){
      int p=next->poc;
      if(p<m_filterPoc)continue;
      if(p-m_filterPoc>14)break;
      if(m_encCfg->m_framesToBeEncoded>0 && p>=m_encCfg->m_framesToBeEncoded)break;
      if(!next->gopEntry || next->gopEntry->m_mctfIndex<0 ||
         (!next->useMCTF && !next->gopEntry->m_isStartOfGop))continue;
      const int level=m_encCfg->m_vvencMCTF.numFrames-next->gopEntry->m_mctfIndex-1;
      if(level<0||level>9)break;
      const int drop=(m_MCTFSpeedVal>>(level*3))&7;
      if(drop>=VVENC_MCTF_RANGE)continue;
      const int reach=VVENC_MCTF_RANGE-2-drop;
      if(reach<1 || (picList.back()->poc<p+reach && !picList.back()->isFlush))break;
      std::vector<Picture*> ahead;
      for(auto r:picList)if(r->poc!=p && std::abs(r->poc-p)<=reach)ahead.push_back(r);
      if(!ahead.empty()){
        const double qp=m_encCfg->m_QP+m_encCfg->m_QPFraction;
        ::mctf23::BlendPlan plan{m_refStrengths[m_encCfg->m_picReordering?0:1],
          m_filterStrength[next->gopEntry->m_mctfIndex],m_chromaFactor,
          m_sigmaMultiplier*(128.0+3.0/256.0*qp*qp*qp),m_encCfg->m_QP<=32};
        ::mctf23::prefetch(p,next->getOrigBuffer(),ahead,m_mctfUnitSize,m_area.width>=1920,
          m_searchPttrn,m_interpolationFilter4,m_interpolationFilter8,next->useMCTF?&plan:nullptr);
      }
      if(!::mctf23::deep || ::mctf23::busy())break;
    }
  }
'@
$code24=Set-HotHook $code24 'sigmaSqCh,m_chromaFactor,m_encCfg->m_QP<=32,[this]' 'sigmaSqCh,m_chromaFactor,m_encCfg->m_QP<=32,!m_encCfg->m_fga,[this]'
[IO.File]::WriteAllText((Resolve-Path $path24),$code24.Replace("`r",""))
$enc25=Resolve-Path 'src/source/Lib/EncoderLib/EncLib.cpp'
$c25=[IO.File]::ReadAllText($enc25).Replace("`r","")
$c25=Set-HotHook $c25 '#include "CommonLib/MCTF.h"' @'
#include "CommonLib/MCTF.h"
#include "mctf23.hpp"
'@
$c25=Set-HotHook $c25 'leadFrames + 1 + VVENC_MCTF_RANGE )' 'leadFrames + 1 + VVENC_MCTF_RANGE + (::mctf23::deep ? 14 : 0) )'
[IO.File]::WriteAllText($enc25,$c25.Replace("`r",""))
