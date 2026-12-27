$path='src/source/Lib/CommonLib/MCTF.cpp'
$m23=[IO.File]::ReadAllText((Resolve-Path $path)).Replace("`r","")
$m23=Set-HotHook $m23 '#include "MCTF.h"' @'
#include "MCTF.h"
#include "mctf23.hpp"
'@
$m23=Set-HotHook $m23 '    if(!makePyramid(origBuf,' @'
    CHECK(::mctf23::active && (m_searchPttrn<1 || !m_lowResFltSearch || m_lowResFltApply ||
          m_encCfg->m_internalBitDepth[CH_L]!=10 || m_encCfg->m_internalBitDepth[CH_C]!=10 ||
          m_encCfg->m_internChromaFormat!=CHROMA_420),"MCTF23 requires speed 1-4 and 10-bit 420");
    if((!::mctf23::active||::mctf23::audit)&&!makePyramid(origBuf,
'@
$m23=Set-HotHook $m23 '    ref.srcPic = &srcPic;' @'
    ref.srcPic = &srcPic;
    if(::mctf23::active&&!::mctf23::audit)continue;
'@
$m23=Set-HotHook $m23 '  subsampleReferences( refs, addLevel );' @'
  if(!::mctf23::active||::mctf23::audit){
  subsampleReferences( refs, addLevel );
'@
$m23=Set-HotHook $m23 '    motionEstimationLumaJobs( jobs );' @'
    motionEstimationLumaJobs( jobs );
  }
  }
  if(::mctf23::active){
    ::mctf23::search(m_filterPoc,origBuf,refPics,srcFrameInfo,m_mctfUnitSize,addLevel,m_searchPttrn,
        m_interpolationFilter4,m_interpolationFilter8,[this]{pollBeforeWait();});
'@
$m23=Set-HotHook $m23 '  if(!srcFrameInfo.empty())srcFrameInfo.front().vkGeneration=++::filters::serial;' '  if(!::mctf23::active&&!srcFrameInfo.empty())srcFrameInfo.front().vkGeneration=++::filters::serial;'
$m23=Set-HotHook $m23 "  if( m_threadPool )`n  {`n    struct FltParams" @'
  auto gpuFilter23=[&]{
    ::mctf23::blend(m_filterPoc,srcFrameInfo,newOrgPic,overallStrength,m_refStrengths[m_encCfg->m_picReordering?0:1],
        sigmaSqCh,m_chromaFactor,m_encCfg->m_QP<=32,[this]{pollStartStage();});
  };
  if(::mctf23::active&&!::mctf23::audit&&!srcFrameInfo.empty()){gpuFilter23();return;}
  if( m_threadPool )
  {
    struct FltParams
'@
$m23=Set-HotHook $m23 "  }`n}`n`n} // namespace vvenc" @'
  }
  if(::mctf23::audit&&!srcFrameInfo.empty())gpuFilter23();
}

} // namespace vvenc
'@
[IO.File]::WriteAllText((Resolve-Path $path),$m23.Replace("`r",""))
