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
    if(advice>=2 || (advice==1 && width<=32 && height<=32)){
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
            if(advice==3 || (advice==2 && (cu->skip||!cu->rootCbf||fieldArea.width<=32))){
              reuseMerge=true;++::multi13::reuseMerge;
            }
          }
'@)
$start=$text.IndexOf('bool EncCu::xTryIntraMode(')
$idx=$text.IndexOf('// INTRA MODES:',$start)
if($idx -lt 0){throw 'Intra decision hook'}
$text=$text.Insert($idx,@'
if(::multi13::rapid && !slice.isIntra() && !slice.isIRAP() && !partitioner.isConsIntra() &&
       partitioner.chType==CH_L && bestCU && CU::isInter(*bestCU) && cuECtx.bestTU &&
       cuECtx.bestCS && cuECtx.bestCS->cost!=MAX_DOUBLE && bestCU->mergeFlag &&
       ::multi13::action(slice.poc,lumaArea.x,lumaArea.y,lumaArea.width,lumaArea.height)>=2){
      ++::multi13::intraSkips;
      return false;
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
    if(level16>0){
      rcMv.set(cStruct.iBestX,cStruct.iBestY);
      ruiSAD=cStruct.uiBestSad-m_pcRdCost->getCostOfVectorWithPredictor(cStruct.iBestX,cStruct.iBestY,cStruct.imvShift);
      ++::multi13::shortcut;
      return;
    }
  }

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
$path='src/source/Lib/EncoderLib/EncSlice.cpp'
$code='#include "pool16.hpp"'+"`n"+(Get-Content $path -Raw)
$code=$code.Replace('::ctumeter::Task timing;', '::pool16::Context* continuation=nullptr; ::trace::Clock::time_point start16{}; ::ctumeter::Task timing;')
$code=$code.Replace('m_sets.resize( numSets, nullptr );','m_sets.resize( numSets + ::pool16::capacity, nullptr );')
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
