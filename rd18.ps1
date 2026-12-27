# Split the inter transform shortlist from the context-dependent CABAC loop.
$path='src/source/Lib/EncoderLib/InterSearch.cpp'
$code='#include "rd18.hpp"'+"`n"+(Get-Content $path -Raw).Replace("`r`n","`n")
$code=Set-HotHook $code '      for (int transformMode = 0; transformMode < nNumTransformCands; transformMode++)' @'
      // This pass reads the unmodified residual. No quantization context or
      // lambda is consumed until the VVenC loop below. m_mtsCoeffs is TU-local.
      const bool primary18=::rd18::enabled && nNumTransformCands==1 &&
        m_pcTrQuant->prepareInter18(tu,compID);
      const bool prepared18=::rd18::enabled && nNumTransformCands>1;
      if(prepared18){
        const auto saved=tu.mtsIdx[compID];
        m_pcTrQuant->checktransformsNxN(tu,&trModes,2,compID);
        tu.mtsIdx[compID]=saved;
        ::subpel172::local().rdPrepared+=nNumTransformCands;
      }
      for (int transformMode = 0; transformMode < nNumTransformCands; transformMode++)
'@
$code=Set-HotHook $code '            m_pcTrQuant->checktransformsNxN(tu, &trModes, 2, compID);' @'
            if(!prepared18)m_pcTrQuant->checktransformsNxN(tu, &trModes, 2, compID);
'@
$code=Set-HotHook $code '          m_pcTrQuant->transformNxN(tu, compID, cQP, currAbsSum, m_CABACEstimator->getCtx(), true);' @'
          if(prepared18)++::subpel172::local().rdReused;
          m_pcTrQuant->transformNxN(tu, compID, cQP, currAbsSum, m_CABACEstimator->getCtx(), true);
'@
$code=Set-HotHook $code '          m_pcTrQuant->transformNxN(tu, compID, cQP, currAbsSum, m_CABACEstimator->getCtx());' @'
          m_pcTrQuant->transformNxN(tu, compID, cQP, currAbsSum, m_CABACEstimator->getCtx(), primary18);
          if(primary18)++::subpel172::local().rdReused;
'@
[IO.File]::WriteAllText((Resolve-Path $path),$code)

$path='src/source/Lib/CommonLib/TrQuant.h'
$code=Get-Content $path -Raw
$code=Set-HotHook $code '  void checktransformsNxN (' "  bool prepareInter18( TransformUnit& tu, ComponentID compID );`n  void checktransformsNxN ("
[IO.File]::WriteAllText((Resolve-Path $path),$code)

$path='src/source/Lib/CommonLib/TrQuant.cpp'
$code=Get-Content $path -Raw
$code=Set-HotHook $code 'void TrQuant::checktransformsNxN(' @'
bool TrQuant::prepareInter18(TransformUnit& tu,ComponentID compID){
  if(tu.noResidual || compID!=COMP_Y || m_keepPrimary || tu.cu->lfnstIdx ||
     tu.cu->bdpcmM[CH_L] || !CU::isInter(*tu.cu))return false;
  const auto& rect=tu.blocks[compID];
  const int w=rect.width,h=rect.height;
  if(w<4 || h<4 || w>32 || h>32)return false;
  const auto saved=tu.mtsIdx[compID];
  tu.mtsIdx[compID]=0;
  CoeffBuf coeff(m_mtsCoeffs[0],rect);
  xT(tu,compID,tu.cs->getResiBuf(rect),coeff,w,h);
  tu.mtsIdx[compID]=saved;
  auto& counts=::subpel172::local();
  ++counts.rdSingle;++counts.rdPrepared;
  const int side=std::max(w,h);
  ++counts.rdShape[side<=4?0:side<=8?1:side<=16?2:3];
  return true;
}

void TrQuant::checktransformsNxN(
'@
[IO.File]::WriteAllText((Resolve-Path $path),$code)
