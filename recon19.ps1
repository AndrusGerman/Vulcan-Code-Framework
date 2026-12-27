# Patch pristine VVenC after rd18.ps1. Map ownership follows the current picture.
$lib='src/source/Lib'
function Read-ReconSource([string]$File){(Get-Content -LiteralPath "$lib/$File" -Raw).Replace("`r`n","`n")}
function Write-ReconSource([string]$File,[string]$Text){[IO.File]::WriteAllText((Resolve-Path "$lib/$File"),$Text)}
$path='CommonLib/Picture.h'
$code=Read-ReconSource $path
$code=Set-HotHook $code 'namespace vvenc {' @'
#include <memory>
namespace recon19 { struct Map; }
namespace vvenc {
'@
$code=Set-HotHook $code '  bool                          skipAlf16=false;' @'
  bool                          skipAlf16=false;
  std::shared_ptr<::recon19::Map> recon19Map;
'@
Write-ReconSource $path $code

$path='CommonLib/RdCost.h'
$code=Read-ReconSource $path
$anchor='  void          setDistortionWeight ('
$code=Set-HotHook $code $anchor @'
  Distortion weight19(ComponentID c,Distortion d) const {
    return isChroma(c)?Distortion(m_distortionWeight[c]*d):d;
  }
  void          setDistortionWeight (
'@
Write-ReconSource $path $code

$path='EncoderLib/EncSlice.cpp'
$code='#include "recon19.hpp"'+"`n"+(Read-ReconSource $path)
$code=Set-HotHook $code '  pic->skipAlf16=false;' @'
  pic->skipAlf16=false;
  pic->recon19Map.reset();
  if(::recon19::enabled && (!::recon19::fast || slice->TLayer>=3) && !slice->isIntra() && slice->sps->chromaFormatIdc==VVENC_CHROMA_420 &&
     slice->sps->bitDepths[CH_L]==10 && slice->sps->bitDepths[CH_C]==10){
    ::recon19::Planes org{},refs[2]{};
    const ::recon19::Planes* ready[2]{};
    for(int c=0;c<3;c++){
      const CPelBuf b=pic->getFilteredOrigBuffer().valid()?pic->getFiltOrigBuf(ComponentID(c)):pic->getOrigBuf(ComponentID(c));
      org.c[c]={b.buf,b.stride,int(b.width),int(b.height)};
    }
    for(int k=0;k<2;k++){
      if(!slice->numRefIdx[k])continue;
      const auto* ref=slice->refPicList[k][0];
      // IFP permits incomplete pictures. Never read a row being reconstructed.
      if(!ref || !ref->isReconstructed.load(std::memory_order_acquire))continue;
      for(int c=0;c<3;c++){
        const CPelBuf b=ref->getRecoBuf(ComponentID(c));
        refs[k].c[c]={b.buf,b.stride,int(b.width),int(b.height)};
      }
      refs[k].poc=ref->poc;
      ready[k]=&refs[k];
    }
    pic->recon19Map=::recon19::prepare(org,ready[0],ready[1],slice->poc,slice->sliceQp);
  }
'@
$code=Set-HotHook $code '  pic->m_ctuLineBottoms = nullptr;' @'
  pic->m_ctuLineBottoms = nullptr;
  pic->recon19Map.reset();
'@
Write-ReconSource $path $code

$path='EncoderLib/EncCu.cpp'
$code='#include "recon19.hpp"'+"`n"+(Read-ReconSource $path)
$code=Set-HotHook $code '    int qp                        = cs.baseQP;' @'
    int qp                        = cs.baseQP;
    bool leaf19=false;
'@
$code=Set-HotHook $code '            auto advice=::multi13::action(slice.poc,fieldPos.x,fieldPos.y,fieldArea.width,fieldArea.height);' @'
            // Fast profile only. Check the winning merge's actual reconstruction
            // before pruning any of the remaining ME, IMV or partition trials.
            if(::recon19::fast && !::recon19::v20 && cs.picture->recon19Map && !cuECtx.qtEnforced &&
               cu->skip && !cu->rootCbf && !cu->ciip && !cu->geo && !cu->affine &&
               slice.TLayer>=3 && !slice.isIRAP() && qp>=22 && qp<=42 &&
               fieldPos.y>=int(cs.picture->getOrigBuf(COMP_Y).height/4) &&
               fieldArea.width>=16 && fieldArea.height>=16 &&
               bestCS->cost<double((uint64_t(12)+fieldArea.area()/8)<<SCALE_BITS)){
              ::recon19::Planes prediction{};
              for(int c=0;c<3;c++){
                const CPelBuf b=bestCS->getRecoBuf(ComponentID(c));
                prediction.c[c]={b.buf,b.stride,int(b.width),int(b.height)};
              }
              uint64_t sums[3]{};
              if(::recon19::lookup(*cs.picture->recon19Map,cu->interDir,fieldPos.x,fieldPos.y,prediction,sums)){
                Distortion cost=0;
                for(int c=0;c<3;c++){
                  const auto id=ComponentID(c);
                  const auto part=m_cRdCost.weight19(id,sums[c]);
                  if(::recon19::audit){
                    ++::recon19::stats.checked;
                    if(part!=m_cRdCost.getDistPart(bestCS->getOrgBuf(id),bestCS->getRecoBuf(id),10,id,DF_SSE))
                      ++::recon19::stats.errors;
                  }
                  cost+=part;
                }
                if(cost==bestCS->dist){
                  leaf19=true;reuseMerge=true;++::recon19::stats.leaves;
                }
              }
            }
            auto advice=::multi13::action(slice.poc,fieldPos.x,fieldPos.y,fieldArea.width,fieldArea.height);
            if(::recon19::v20 && !cuECtx.qtEnforced && !slice.isIRAP() && !cu->ciip &&
               fieldArea.width>=16 && fieldArea.height>=16 && qp>=20 && qp<=44){
              // Decide only after the winning merge has been fully costed.
              const auto layer=slice.TLayer;
              const int level=::recon19::level20;
              const double bits=bestCS->cost/double(uint64_t(1)<<SCALE_BITS);
              const bool simple=cu->skip||!cu->rootCbf;
              const bool quiet=advice>=2;
              const bool upper=layer>=(level>=3?3:4);
              const double cap=level==1?0.055:level==2?0.12:0.24;
              if(upper && simple && bits<6.0+fieldArea.area()*cap &&
                 (quiet||level>=2||layer>=5)){
                reuseMerge=true;++::recon19::s20.guided;
                if(quiet||bits<4.0+fieldArea.area()*cap*0.55){
                  leaf19=true;++::recon19::s20.leaves;
                }
              }else if(upper && quiet && level>=2 && bits<6.0+fieldArea.area()*cap*0.5){
                // Residual present: retain the split and intra trials.
                reuseMerge=true;++::recon19::s20.guided;
              }
            }
'@
$code=Set-HotHook $code '        if( !partitioner.isConsInter() && xTryIntraMode( cs, partitioner ) )' '        if( !leaf19 && !partitioner.isConsInter() && xTryIntraMode( cs, partitioner ) )'
$code=Set-HotHook $code '    for( int i = firstSplit; i < firstSplit + 5; i++ )' '    for( int i = firstSplit; !leaf19 && i < firstSplit + 5; i++ )'
Write-ReconSource $path $code

$path='EncoderLib/InterSearch.h'
$code=Read-ReconSource $path
$code=Set-HotHook $code 'Distortion *puiZeroDist = NULL );' 'Distortion *puiZeroDist = NULL, const Distortion *gpu19 = nullptr );'
Write-ReconSource $path $code

$path='EncoderLib/InterSearch.cpp'
$code='#include "recon19.hpp"'+"`n"+(Read-ReconSource $path)
$code=Set-HotHook $code 'Distortion *puiZeroDist /*= NULL*/)' 'Distortion *puiZeroDist /*= NULL*/,const Distortion *gpu19)'
$code=Set-HotHook $code '          nonCoeffDist = m_pcRdCost->getDistPart(zeroBuf, orgResi, channelBitDepth, compID, DF_SSE); // initialized with zero residual distortion' @'
          nonCoeffDist = gpu19 ? gpu19[compID] : m_pcRdCost->getDistPart(zeroBuf, orgResi, channelBitDepth, compID, DF_SSE);
'@
$code=Set-HotHook $code '  if( skipResidual ) //  No residual coding : SKIP mode' @'
  static_assert(DISTORTION_PRECISION_ADJUSTMENT(10)==0,"RD19 expects full-precision SSE");
  Distortion parts19[3]{};
  bool cached19=false,skip19=false;
  const auto& statsMap=cs.picture->recon19Map;
  if(::recon19::enabled && statsMap && cu.predMode==MODE_INTER && !cu.sbtInfo && !cu.geo && !cu.affine &&
     !cu.ciip && cu.lwidth()>=8 && cu.lheight()>=8 && !partitioner.canSplit(TU_MAX_TR_SPLIT,cs)){
    const unsigned dir=cu.interDir;
    bool stationary=dir>0 && dir<=3;
    for(int k=0;k<2;k++)if(dir&(1u<<k))
      stationary=stationary && cu.refIdx[k]==0 && !cu.mv[k][0].hor && !cu.mv[k][0].ver;
    int dx20=0,dy20=0;
    const bool plain20=::recon19::v20 && (dir==1||dir==2) &&
      cu.mergeType==MRG_TYPE_DEFAULT_N && !cs.pps->weightPred && !cs.pps->weightedBiPred &&
      !cu.mmvdMergeFlag && cu.refIdx[dir==2]==0;
    if(plain20){
      dx20=cu.mv[dir==2][0].hor;dy20=cu.mv[dir==2][0].ver;
    }
    if(stationary||(plain20&&(!dx20||!dy20)&&std::abs(dx20)+std::abs(dy20)==8)){
      ::recon19::Planes pred{};
      for(int c=0;c<3;c++){
        const CPelBuf b=cs.getPredBuf(ComponentID(c));
        pred.c[c]={b.buf,b.stride,int(b.width),int(b.height)};
      }
      uint64_t sums[3]{};
      uint64_t coded20=UINT64_MAX;
      cached19=::recon19::lookup(*statsMap,dir,cu.Y().x,cu.Y().y,pred,sums,plain20,dx20,dy20,&coded20);
      if(cached19){
        for(int c=0;c<3;c++){
          const auto comp=ComponentID(c);
          parts19[c]=m_pcRdCost->weight19(comp,sums[c]);
          if(::recon19::audit){
            const auto cpu=m_pcRdCost->getDistPart(cs.getOrgBuf(comp),cs.getPredBuf(comp),10,comp,DF_SSE);
            ++::recon19::stats.checked;
            if(cpu!=parts19[c]){++::recon19::stats.errors;cached19=false;}
          }
        }
        // Optional approximation: only allow a regular merge on upper layers
        // whose entire zero-residual distortion costs very few estimated bits.
        if(cached19 && ::recon19::fast && cu.Y().y>=int(cs.picture->getOrigBuf(COMP_Y).height/4) && !skipResidual && cu.mergeFlag && !cu.mmvdMergeFlag &&
           cs.slice->TLayer>=3 && cu.qp>=22 && cu.qp<=42){
          const auto total=parts19[0]+parts19[1]+parts19[2];
          const uint64_t budget=4+cu.lwidth()*cu.lheight()/12;
          skip19=m_pcRdCost->calcRdCost(0,total)<double(budget<<SCALE_BITS);
          if(skip19 && ::recon19::v20 && (coded20==UINT64_MAX || coded20<sums[0]+sums[1]+sums[2])){
            if(coded20!=UINT64_MAX)++::recon19::s20.quantVeto;
            skip19=false;
          }
          if(skip19)++::recon19::stats.fast;
        }
      }
    }
  }
  if( skipResidual || skip19 ) //  No residual coding : SKIP mode
'@
$code=Set-HotHook $code '      distortion  += m_pcRdCost->getDistPart( org, reco, sps.bitDepths[ toChannelType( compID ) ], compID, DF_SSE );' @'
      distortion += cached19 ? parts19[comp] : m_pcRdCost->getDistPart( org, reco, sps.bitDepths[ toChannelType( compID ) ], compID, DF_SSE );
'@
$code=Set-HotHook $code '  xEstimateInterResidualQT(cs, partitioner, ctxStart, &zeroDistortion );' @'
  const bool one19=::recon19::enabled && cu.predMode==MODE_INTER && !cu.sbtInfo && !partitioner.canSplit(TU_MAX_TR_SPLIT,cs);
  xEstimateInterResidualQT(cs, partitioner, ctxStart, &zeroDistortion, cached19?parts19:nullptr );
'@
$code=Set-HotHook $code '  Distortion finalDistortion = 0;' @'
  // The single-TU zero candidate has already applied chroma weights once per
  // component. A split would truncate each partial chroma sum separately.
  const bool reuse19=one19 && !cu.rootCbf;
  Distortion finalDistortion = reuse19 && !::recon19::audit ? zeroDistortion : 0;
  if(reuse19)++::recon19::stats.reuse;
  if(!reuse19 || ::recon19::audit)
'@
$code=Set-HotHook $code '  cs.dist     = finalDistortion;' @'
  if(reuse19 && ::recon19::audit){
    ++::recon19::stats.checked;
    if(finalDistortion!=zeroDistortion)++::recon19::stats.errors;
  }
  cs.dist     = finalDistortion;
'@
Write-ReconSource $path $code
