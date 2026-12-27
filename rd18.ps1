# Split the inter transform shortlist from the context-dependent CABAC loop.
$path='src/source/Lib/EncoderLib/InterSearch.cpp'
$code='#include "rd18.hpp"'+"`n"+(Get-Content $path -Raw).Replace("`r`n","`n")
$code=Set-HotHook $code '      for (int transformMode = 0; transformMode < nNumTransformCands; transformMode++)' @'
      // This pass reads the unmodified residual. No quantization context or
      // lambda is consumed until the VVenC loop below. m_mtsCoeffs is TU-local.
      const bool prepared18=::rd18::enabled && nNumTransformCands>1;
      if(prepared18){
        const auto saved=tu.mtsIdx[compID];
        m_pcTrQuant->checktransformsNxN(tu,&trModes,2,compID);
        tu.mtsIdx[compID]=saved;
        ::rd18::prepared.fetch_add(nNumTransformCands,std::memory_order_relaxed);
      }
      for (int transformMode = 0; transformMode < nNumTransformCands; transformMode++)
'@
$code=Set-HotHook $code '            m_pcTrQuant->checktransformsNxN(tu, &trModes, 2, compID);' @'
            if(!prepared18)m_pcTrQuant->checktransformsNxN(tu, &trModes, 2, compID);
'@
$code=Set-HotHook $code '          m_pcTrQuant->transformNxN(tu, compID, cQP, currAbsSum, m_CABACEstimator->getCtx(), true);' @'
          if(prepared18)::rd18::reused.fetch_add(1,std::memory_order_relaxed);
          m_pcTrQuant->transformNxN(tu, compID, cQP, currAbsSum, m_CABACEstimator->getCtx(), true);
'@
[IO.File]::WriteAllText((Resolve-Path $path),$code)
