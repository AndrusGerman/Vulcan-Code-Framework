# Apply to generated VVenC after pool16.ps1. Fail on upstream layout changes.
function Set-HotHook([string]$Code,[string]$Before,[string]$After){
    if($Code.IndexOf($Before) -lt 0 -or $Code.IndexOf($Before) -ne $Code.LastIndexOf($Before)){throw "Ambiguous hot path: $Before"}
    return $Code.Replace($Before,$After)
}
$path='src/source/Lib/CommonLib/InterPrediction.cpp'
$code='#include "mean171.hpp"'+"`n"+'#include "multi.hpp"'+"`n"+(Get-Content $path -Raw)
$code=Set-HotHook $code '// Final MC' ((Get-Content mean171.inc -Raw)+"`n  // Final MC")
$mark=$code.IndexOf('xWeightedAverage( subCu, predBuf[L0]')
if($mark -lt 0){throw 'DMVR average'}
$stop=$code.IndexOf("`n}",$mark)
$code=$code.Insert($stop,"`n  if(::multi13::audit17)average171(true);`n")
$code=Set-HotHook $code 'const int bilinearBufStride = (cu.Y().width + (2 * DMVR_NUM_ITERATION));' 'int bilinearBufStride = (cu.Y().width + (2 * DMVR_NUM_ITERATION));'
$code=Set-HotHook $code '/*L0 MC for refinement*/' @'
const Pel* direct0=nullptr;
    const Pel* direct1=nullptr;
    // At 10 bits the zero-phase DMVR filter is an identity. Use the same
    // clipped, padded references with their own pitch throughout the grid.
    if(::multi13::balance && !::filters::flow && !::filters::meters[::filters::Dmvr].limit &&
       clpRngs[COMP_Y].bd==10 && IF_INTERNAL_PREC_BILINEAR==10 &&
       !((mergeMVL0.hor|mergeMVL0.ver|mergeMVL1.hor|mergeMVL1.ver)&((1<<mvShift)-1))){
      auto* ref0=cu.slice->getRefPic(L0,cu.refIdx[L0]);
      auto* ref1=cu.slice->getRefPic(L1,cu.refIdx[L1]);
      int pitch=ref0->getRecoBufStride(COMP_Y);
      if(pitch==ref1->getRecoBufStride(COMP_Y)){
        auto at=[&](const Picture* ref,const Mv& mv){
          return ref->getRecoBufPtr(COMP_Y)+(puPos.y+(mv.ver>>mvShift))*pitch+puPos.x+(mv.hor>>mvShift);
        };
        direct0=at(ref0,mergeMVL0);
        direct1=at(ref1,mergeMVL1);
        ::multi13::directPixels.fetch_add(2ull*(cu.lwidth()+padSize)*(cu.lheight()+padSize),std::memory_order_relaxed);
      }
    }
    if(!direct0 || ::multi13::audit17){
    /*L0 MC for refinement*/
'@
$code=Set-HotHook $code 'const Pel* biLinearPredL0 = m_yuvTmp[0].getBuf( COMP_Y ).buf;' @'
}
    const Pel* biLinearPredL0 = m_yuvTmp[0].getBuf( COMP_Y ).buf;
'@
$code=Set-HotHook $code 'const Pel* biLinearPredL1 = m_yuvTmp[1].getBuf( COMP_Y ).buf;' @'
const Pel* biLinearPredL1 = m_yuvTmp[1].getBuf( COMP_Y ).buf;
    if(direct0){
      const int pitch=cu.slice->getRefPic(L0,cu.refIdx[L0])->getRecoBufStride(COMP_Y);
      if(::multi13::audit17){
        constexpr int pad=DMVR_NUM_ITERATION;
        for(int y=-pad;y<int(cu.lheight())+pad;y++){
          const size_t bytes=sizeof(Pel)*(cu.lwidth()+2*pad);
          if(std::memcmp(direct0+y*pitch-pad,biLinearPredL0+y*bilinearBufStride-pad,bytes) ||
             std::memcmp(direct1+y*pitch-pad,biLinearPredL1+y*bilinearBufStride-pad,bytes))
            THROW("DMVR reference mismatch");
        }
      }
      biLinearPredL0=direct0;biLinearPredL1=direct1;bilinearBufStride=pitch;
    }
'@
[IO.File]::WriteAllText((Resolve-Path $path),$code)

# Store a negative readiness hint per slot, keyed to its actual neighbour.
# Forced scans before sleep and on the main thread always bypass hints.
$path='src/source/Lib/EncoderLib/EncSlice.cpp'
$code='#include "ready171.hpp"'+"`n"+(Get-Content $path -Raw)
$code=Set-HotHook $code 'const TaskType currState       = processStates[ ctuRsAddr ];' @'
const TaskType currState       = processStates[ ctuRsAddr ];
  const bool watch171=checkReadyState && ::multi13::balance;
  ::ready171::Notify notify171{(!checkReadyState && ::multi13::balance)?&processStates[ctuRsAddr]:nullptr};
'@
$code=Set-HotHook $code 'processStates[ ctuRsAddr - 1 ] <= currState' '::ready171::waiting(processStates[ctuRsAddr-1],currState,watch171)'
$code=Set-HotHook $code 'processStates[ ctuRsAddr - ctuStride     ] <= CTU_ENCODE' '::ready171::waiting(processStates[ctuRsAddr-ctuStride],CTU_ENCODE,watch171)'
$code=Set-HotHook $code 'processStates[ ctuRsAddr - ctuStride + 1 ] <= CTU_ENCODE && !wppSyncEnabled' '!wppSyncEnabled && ::ready171::waiting(processStates[ctuRsAddr-ctuStride+1],CTU_ENCODE,watch171)'
[IO.File]::WriteAllText((Resolve-Path $path),$code)
$path='src/source/Lib/Utilities/NoMallocThreadPool.h'
$code=(Get-Content $path -Raw)
$code=Set-HotHook $code 'bool* rescheduled = nullptr );' 'bool* rescheduled = nullptr, bool spinning = false );'
$code=Set-HotHook $code 'std::atomic<TaskState> state     { FREE };' @'
std::atomic<TaskState> state     { FREE };
    std::atomic<uint64_t> blockedEpoch{0};
'@
$code=Set-HotHook $code 't.func       = func;' @'
t.blockedEpoch.store(0,std::memory_order_relaxed);
          t.func       = func;
'@
[IO.File]::WriteAllText((Resolve-Path $path),$code)
$path='src/source/Lib/Utilities/NoMallocThreadPool.cpp'
$code='#include "ready171.hpp"'+"`n"+'#include "multi.hpp"'+"`n"+(Get-Content $path -Raw)
$code=Set-HotHook $code 'bool* rescheduled )' 'bool* rescheduled, bool spinning )'
$idle='taskIt = findNextTask( threadId, startSearch );'
$index=$code.IndexOf($idle)
if($index -lt 0 -or $code.LastIndexOf($idle) -le $index){throw 'Idle scans'}
$code=$code.Remove($index,$idle.Length).Insert($index,'taskIt = findNextTask( threadId, startSearch, nullptr, true );')
$code=Set-HotHook $code '  TaskIterator best;' @'
  const bool useHints=(::multi13::balance && (rescheduled || spinning));
  TaskIterator best;
'@
$code=Set-HotHook $code '    auto expected = WAITING;' @'
    if(useHints && ::ready171::unchanged(t.blockedEpoch.load(std::memory_order_relaxed)))continue;
    auto expected = WAITING;
'@
$code=Set-HotHook $code '    ready = ready && ( !t.readyCheck || t.readyCheck( threadId, t.param ) );' @'
    if(ready && t.readyCheck){
      if(useHints)::ready171::blocked=0;
      ready=t.readyCheck(threadId,t.param);
      if(useHints)t.blockedEpoch.store(ready?0 : ::ready171::blocked,std::memory_order_relaxed);
    }
'@
$code=Set-HotHook $code '  const bool success = task.func( threadId, task.param );' @'
  const bool success = task.func( threadId, task.param );
  task.blockedEpoch.store(0,std::memory_order_relaxed);
'@
[IO.File]::WriteAllText((Resolve-Path $path),$code)
