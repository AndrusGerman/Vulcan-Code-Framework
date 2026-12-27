# Apply after instrumentation and cooperative filtering. Only enter the fiber
# after WPP/IFP checks, keeping the CTU in CTU_ENCODE until completion.
$cu='src/source/Lib/EncoderLib/EncCu.cpp'
$text=Get-Content $cu -Raw
$key='// Preserve implicit splits, channel constraints and an admissible leaf.'
if(!$text.Contains($key)){throw 'Split hook'}
$text=$text.Insert($text.IndexOf($key),@'
if(::multi13::rapid && !isBoundary && !cuECtx.qtEnforced && partitioner.chType==CH_L &&
     !slice.isIntra() && bestCS && bestCS->cost!=MAX_DOUBLE && bestCS->cus.size()==1 &&
     bestCU && !CU::isIntra(*bestCU) && (m_pcEncCfg->m_qtbttSpeedUp<=1 || cuECtx.doMoreSplits)){
    const auto pos=partitioner.currArea().lumaPos();
    const auto height=partitioner.currArea().lumaSize().height;
    auto advice=::multi13::action(slice.poc,pos.x,pos.y,width,height);
    if(::multi13::balance && (bestCU->rootCbf || slice.TLayer<3 ||
          ::multi13::balance==1 || advice<2))advice=0;
    if((!::multi13::sprint||slice.TLayer>=2||!bestCU->rootCbf) &&
       (advice>=2 || (advice==1 && width<=32 && height<=32))){
      if(split==CU_QUAD_SPLIT)cuECtx.didQuadSplit=false;
      if(split==CU_HORZ_SPLIT)cuECtx.didHorzSplit=false;
      if(split==CU_VERT_SPLIT)cuECtx.didVertSplit=false;
      ++::multi13::prunedSplits;
      return false;
    }
  }

'@)
$key='if(reuseMerge)++::field::rd;'
if(!$text.Contains($key)){throw 'Merge hook'}
$text=$text.Insert($text.IndexOf($key)+$key.Length,@'

          if(::multi13::rapid && cu && cu->mergeFlag && bestCS->cost!=MAX_DOUBLE &&
             bestCS->cus.size()==1 && !isBoundary && partitioner.chType==CH_L){
            auto advice=::multi13::action(slice.poc,fieldPos.x,fieldPos.y,fieldArea.width,fieldArea.height);
            bool prune=advice>=3 || (advice==2 && (cu->skip||!cu->rootCbf||fieldArea.width<=32));
            if(::multi13::sprint){
              // Keep long-lived reference pictures more accurate.
              prune=slice.TLayer>=2 ? (advice>=2 || (slice.TLayer>=4 && advice==1 && cu->skip)) : (advice>=3 && (cu->skip||!cu->rootCbf));
            }
            if(::multi13::balance && prune){
              // Protect all references and coded residuals. A low temporal
              // difference between originals does not certify a merge mode.
              prune=::multi13::balance>1 && advice>=2 && slice.TLayer>=2 && (!cu->rootCbf || (advice>=4 && slice.TLayer>=4));
              if(!prune)++::multi13::protectedRD;
            }
            if(prune){
              reuseMerge=true;++::multi13::reuseMerge;
            }
          }
'@)
$start=$text.IndexOf('bool EncCu::xTryIntraMode(')
$idx=$text.IndexOf('// INTRA MODES:',$start)
if($idx -lt 0){throw 'Intra decision hook'}
$text=$text.Insert($idx,@'
if((!::multi13::balance || (::multi13::balance>=2 && slice.TLayer>=3 && bestCU && !bestCU->rootCbf)) && ::multi13::rapid && !slice.isIntra() && !slice.isIRAP() && !partitioner.isConsIntra() &&
       partitioner.chType==CH_L && bestCU && CU::isInter(*bestCU) && cuECtx.bestTU &&
       cuECtx.bestCS && cuECtx.bestCS->cost!=MAX_DOUBLE && bestCU->mergeFlag &&
       ::multi13::action(slice.poc,lumaArea.x,lumaArea.y,lumaArea.width,lumaArea.height)>=2){
      ++::multi13::intraSkips;
      return false;
    }

'@)
$start=$text.IndexOf('void EncCu::xCheckRDCostUnifiedMerge(')
$pattern='for( uint32_t noResidualPass = 0; noResidualPass < 2; noResidualPass++ )'
$idx=$text.IndexOf($pattern,$start)
if($idx -lt 0){throw 'Merge RD loop hook'}
$text=$text.Remove($idx,$pattern.Length).Insert($idx,@'
uint32_t beginPass16=0;
  if(::multi13::sprint && stopCand>0 && slice.TLayer>=3 &&
     partitioner.chType==CH_L && !partitioner.isConsIntra()){
    const auto pos=partitioner.currArea().lumaPos();
    const auto size=partitioner.currArea().lumaSize();
    auto hint=::multi13::action(slice.poc,pos.x,pos.y,size.width,size.height);
    auto item=m_mergeItemList.getMergeItemInList(0);
    if(hint>=(::multi13::balance?3u:2u) && item && item->mergeItemType==MergeItem::MergeItemType::REGULAR){
      if(stopCand>1){stopCand=1;++::multi13::singleRD;}
      // Do not suppress residual evaluation on the lower layers or on an
      // expensive prediction, even if the source-frame field was quiet.
      if(!::multi13::balance && slice.TLayer>=4 && item->cost<=double(size.area())*(hint==4?10.0:hint==3?5.0:2.0)){
        beginPass16=1;++::multi13::skipPass;
      }
    }
  }
  for( uint32_t noResidualPass = beginPass16; noResidualPass < 2; noResidualPass++ )
'@)
$start=$text.IndexOf('void EncCu::addRegularCandsToPruningList(')
$pattern='for( uint32_t uiMergeCand = 0; uiMergeCand < mergeCtx.numValidMergeCand; uiMergeCand++ )'
$idx=$text.IndexOf($pattern,$start)
if($idx -lt 0){throw 'SATD loop hook'}
$text=$text.Remove($idx,$pattern.Length).Insert($idx,@'
unsigned limit16=unsigned(mergeCtx.numValidMergeCand);
  if((!::multi13::balance || ::multi13::balance>=2) && ::multi13::sprint && pu.slice->TLayer>=3 && limit16>2){
    const auto p=pu.lumaPos();
    auto hint=::multi13::action(pu.slice->poc,p.x,p.y,pu.lwidth(),pu.lheight());
    if(hint>=2){limit16=hint>=3?2u:3u;}
  }
  for( uint32_t uiMergeCand = 0; uiMergeCand < mergeCtx.numValidMergeCand; uiMergeCand++ )
'@)
# Retain candidate buffers for tools that can refer back to the full list.
$idx=$text.IndexOf('if( sameMv[uiMergeCand] ) continue;',$start)
if($idx -lt 0){throw 'SATD candidate hook'}
$text=$text.Insert($idx,@'
if(uiMergeCand>=limit16 && m_mergeItemList.size()>0 && !pu.cs->sps->CIIP && !pu.cs->sps->MMVD){
      ++::multi13::reducedME;
      break;
    }

'@)
[IO.File]::WriteAllText((Resolve-Path $cu),$text)
$inter='src/source/Lib/EncoderLib/InterSearch.cpp'
$text='#include "pool16.hpp"'+"`n"+(Get-Content $inter -Raw)
$start=$text.IndexOf('void InterSearch::xTZSearch(')
$pos=$text.IndexOf('// starting point after initial examination',$start)
if($pos -lt 0){throw 'Inter search hook'}
$text=$text.Insert($pos,@'
// Scale each GPU displacement by reference distance. Reprice it on the
  // actual reconstructed plane inside the clipped VVenC search range.
  unsigned level16=0;
  if(::multi13::rapid){
    auto p=cu.lumaPos();
    auto size=cu.lumaSize();
    int vx=0,vy=0;
    level16=::multi13::action(cu.slice->poc,p.x,p.y,size.width,size.height,&vx,&vy);
    int distance=cu.slice->poc-cu.slice->getRefPic(refPicList,iRefIdxPred)->poc;
    if(level16 && (vx||vy) && std::abs(distance)<=8){
      vx*=distance;vy*=distance;
      if(vx>=sr.left&&vx<=sr.right&&vy>=sr.top&&vy<=sr.bottom &&
         (vx!=cStruct.iBestX||vy!=cStruct.iBestY)){
        xTZSearchHelp(cStruct,vx,vy,0,0);++::multi13::seeds;
      }
    }
    if(::multi13::balance){
      const auto area=uint64_t(size.width)*size.height;
      auto error=cStruct.uiBestSad/area;
      // Full search for poor predictors and divergent local motion.
      if(level16==0||error>=(::multi13::balance==3?72u:56u)){
        level16=0;++::multi13::protectedSearch;
      }else if(::multi13::balance==1 || error>=(::multi13::balance==3?7u:4u) ||
               cu.slice->TLayer<3 || level16<3)level16=1;
    }
    if(level16>=2 && cStruct.uiBestSad!=MAX_DISTORTION){
      xTZ8PointDiamondSearch(cStruct,cStruct.iBestX,cStruct.iBestY,1,false);
      rcMv.set(cStruct.iBestX,cStruct.iBestY);
      ruiSAD=cStruct.uiBestSad-m_pcRdCost->getCostOfVectorWithPredictor(cStruct.iBestX,cStruct.iBestY,cStruct.imvShift);
      ++::multi13::shortcut;
      return;
    }
  }

'@)
$pos=$text.IndexOf('// raster search if distance is too big',$start)
if($pos -lt 0){throw 'Grid hook'}
$text=$text.Insert($pos,@'
if(::multi13::rapid && !m_tzQueued && cStruct.uiBestSad!=MAX_DISTORTION){
    if(level16>0 && (!::multi13::balance||(::multi13::balance==3 && cu.slice->TLayer>=3))){
      rcMv.set(cStruct.iBestX,cStruct.iBestY);
      ruiSAD=cStruct.uiBestSad-m_pcRdCost->getCostOfVectorWithPredictor(cStruct.iBestX,cStruct.iBestY,cStruct.imvShift);
      ++::multi13::shortcut;
      return;
    }
  }

'@)
$key='// raster search if distance is too big'
$j=$text.IndexOf($key,$start)
$text=$text.Insert($j,@'
if(::multi13::balance && level16>0 && !m_tzQueued){
    // Drop the rectangular sweep but keep the complete local star refinement.
    ++::multi13::shortcut;
    cStruct.uiBestDistance=std::max(cStruct.uiBestDistance,1u);
  }else

'@)
$end=$text.IndexOf('void InterSearch::xPatternSearchIntRefine',$start)
$key='ruiSAD = cStruct.uiBestSad - m_pcRdCost->getCostOfVectorWithPredictor'
$idx=$text.LastIndexOf($key,$end)
if($idx -lt $start){throw 'RD output hook'}
$text=$text.Insert($idx,@'
if(::pool16::capacity && gpuTotal16!=MAX_DISTORTION && gpuTotal16==cStruct.uiBestSad &&
     winX16==cStruct.iBestX && winY16==cStruct.iBestY){
    ++::pool16::reused;
    ruiSAD=gpuSad16;
    return;
  }

'@)
[IO.File]::WriteAllText((Resolve-Path $inter),$text)
$picture='src/source/Lib/CommonLib/Picture.h'
$header=Get-Content $picture -Raw
if(!$header.Contains('bool                          useSAO;')){throw 'Picture flags hook'}
$header=$header.Replace('bool                          useSAO;', "bool                          useSAO;`n  bool                          skipAlf16=false;")
[IO.File]::WriteAllText((Resolve-Path $picture),$header)
$alf='src/source/Lib/EncoderLib/EncAdaptiveLoopFilter.cpp'
$filter='#include "filters.hpp"'+"`n"+(Get-Content $alf -Raw)
$s=$filter.IndexOf('void EncAdaptiveLoopFilter::getPreBlkStats(')
$idx=$filter.IndexOf('for( int i = 0; i < areaDst.height; i += 4 )',$s)
if($idx -lt 0){throw 'ALF area hook'}
$filter=$filter.Insert($idx,(Get-Content cov17.hpp -Raw)+"`n")
$idx=$filter.IndexOf('// with non-linear ALF most blocks',$s)
if($idx -lt 0){throw 'ALF covariance hook'}
$filter=$filter.Insert($idx,@'
if(collect17){
        size_t start=rows17.size();
        rows17.resize(start+16*n17);
        auto* rows=rows17.data()+start;
        for(int b=0;b<numBins;b++)for(int k=0;k<width17;k++)
          std::memcpy(rows+16*(b*width17+k),&GET_ALF_COVAR(ELocal,b,k,0),32);
        std::memcpy(rows+16*(n17-1),yLocal,32);
        classes17.push_back(classIdx);
        // 512 x 53 x 53 int32 fits in the 8 MiB readback buffer.
        if(classes17.size()==512)flush17();
        continue;
      }

'@)
$idx=$filter.IndexOf('int numClasses = classifier ? MAX_NUM_ALF_CLASSES : 1;',$idx)
if($idx -lt 0){throw 'ALF flush hook'}
$filter=$filter.Insert($idx,"`n  if(collect17)flush17();`n")
$key='if( !pic.cs->sps->alfEnabled || ( pic.cs->sps->maxTLayers'
if(!$filter.Contains($key)){throw 'ALF picture hook'}
$filter=$filter.Replace($key,'if( pic.skipAlf16 || !pic.cs->sps->alfEnabled || ( pic.cs->sps->maxTLayers')
[IO.File]::WriteAllText((Resolve-Path $alf),$filter)
$path='src/source/Lib/EncoderLib/EncSlice.cpp'
$code='#include "multi.hpp"'+"`n"+'#include "pool16.hpp"'+"`n"+(Get-Content $path -Raw)
$code=$code.Replace('::ctumeter::Task timing;', '::pool16::Context* continuation=nullptr; ::trace::Clock::time_point start16{}; ::ctumeter::Task timing;')
$code=$code.Replace('m_sets.resize( numSets, nullptr );','m_sets.resize( numSets + ::pool16::capacity, nullptr );')
$start=$code.IndexOf('void EncSlice::compressSlice( Picture* pic )')
$j=$code.IndexOf('uint32_t  startCtuTsAddr',$start)
if($j -lt 0){throw 'Per-picture plan hook'}
$code=$code.Insert($j,@'
pic->skipAlf16=false;
  if(::multi13::sprint && !slice->isIntra() && !slice->isIRAP() && slice->TLayer>0){
    const unsigned quiet=::multi13::quietShare(slice->poc);
    if(quiet>=(::multi13::balance?(slice->TLayer>=2?45u:75u):(slice->TLayer>=3?55u:80u))){
      if(pic->useSAO && slice->sps->saoEnabled){
        pic->useSAO=false;
        for(auto* s:pic->slices)s->saoEnabled[CH_L]=s->saoEnabled[CH_C]=false;
        ++::multi13::saoFrames;
      }
      if(slice->sps->alfEnabled &&
          (slice->sps->maxTLayers<=1 || slice->TLayer<slice->sps->maxTLayers-m_pcEncCfg->m_alfSpeed)){
        pic->skipAlf16=true;
        ++::multi13::alfFrames;
      }
    }
  }

'@)
$start=$code.IndexOf('bool EncSlice::xProcessCtuTask(')
$j=$code.IndexOf('if( checkReadyState )',$start)
if($j -lt 0){throw 'CTU ready hook'}
$code=$code.Insert($j,"if( !::pool16::ready(ctuEncParam->continuation) ) return false;`n        ")
$start=$code.IndexOf('PerThreadRsrc* taskRsrc',$j)
$stop=$code.IndexOf('::coop::Scope cooperativeScope;',$start)
if($start -lt 0 -or $stop -lt 0){throw 'CTU continuation hook'}
$before=@'
auto& handle=ctuEncParam->continuation;
        const bool resume=handle!=nullptr;
        if(!resume && ::pool16::capacity && encSlice->m_threadPool && !slice.isIntra() &&
           ::raster::fiberPicture(slice.poc))
          handle=::pool16::take();
        const int worker=handle?int(encSlice->m_threadPool->numThreads()+::pool16::index(handle)):threadIdx;
        auto* taskRsrc=&encSlice->m_threadRsrc->get(worker);
        auto* encoder=&taskRsrc->m_encCu;
        if(!resume){
          encoder->bindToPicture( encSlice->m_picEncState );
          encoder->setCtuEncRsrc( &lineEncRsrc->m_CABACEstimator, &taskRsrc->m_CtxCache, &lineEncRsrc->m_ReuseUniMv, &lineEncRsrc->m_BlkUniMvInfoBuffer, &lineEncRsrc->m_AffineProfList, &lineEncRsrc->m_CachedBvs );
        }
        if(::trace::active&&!resume)ctuEncParam->start16=::trace::Clock::now();
        auto startedCTU=ctuEncParam->start16;

'@
$code=$code.Remove($start,$stop-$start).Insert($start,$before)
$old='encCu.encodeCtu( pic, lineEncRsrc->m_prevQp, ctuPosX, ctuPosY );'
if(!$code.Contains($old)){throw 'CTU worker hook'}
$code=$code.Replace($old,@'
        if(handle){
          ::coop::local.notify=[](void* p){static_cast<NoMallocThreadPool*>(p)->signalProgress();};
          // Do not capture any reference to this invocation's stack.
          if(!::pool16::run(handle,threadIdx,[encoder,pic,lineEncRsrc,ctuPosX,ctuPosY]{
            encoder->encodeCtu( pic, lineEncRsrc->m_prevQp, ctuPosX, ctuPosY );
          }))return false;
        }else encoder->encodeCtu( pic, lineEncRsrc->m_prevQp, ctuPosX, ctuPosY );
'@)
[IO.File]::WriteAllText((Resolve-Path $path),'#include "tz.hpp"'+"`n"+$code)
