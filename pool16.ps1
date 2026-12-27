# Apply after instrumentation and cooperative filtering. Only enter the fiber
# after WPP/IFP checks, keeping the CTU in CTU_ENCODE until completion.
$inter='src/source/Lib/EncoderLib/InterSearch.cpp'
$text='#include "pool16.hpp"'+"`n"+(Get-Content $inter -Raw)
$start=$text.IndexOf('void InterSearch::xTZSearch(')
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
$code=$code.Replace('::ctumeter::Task timing;', '::pool16::Context* continuation=nullptr; ::ctumeter::Task timing;')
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
        auto startedCTU=::trace::active ? ::trace::Clock::now() : ::trace::Clock::time_point{};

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
