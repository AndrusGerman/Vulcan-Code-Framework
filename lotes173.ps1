# Applied after the 17.2 patches. Keep upstream call sites checked for uniqueness.
$path='src/source/Lib/CommonLib/MCTF.h'
$code='namespace lotes173 { struct Plan; }'+"`n"+(Get-Content $path -Raw)
$code=Set-HotHook $code 'const bool doubleRes, int blockY, int bitDepth ) const;' 'const bool doubleRes, int blockY, int bitDepth, ::lotes173::Plan* plan173=nullptr, bool produce173=false ) const;'
[IO.File]::WriteAllText((Resolve-Path $path),$code)
$path='src/source/Lib/CommonLib/MCTF.cpp'
$code='#include "lotes173.hpp"'+"`n"+(Get-Content $path -Raw).Replace("`r`n","`n")
$code=Set-HotHook $code 'const bool doubleRes, int blockY, int bitDepth ) const' 'const bool doubleRes, int blockY, int bitDepth, ::lotes173::Plan* plan173, bool produce173 ) const'
$code=Set-HotHook $code '  Start planned[32];' ((Get-Content plan173.inc -Raw)+"`n  Start planned[32];")
$code=Set-HotHook $code '    const bool refined=next<available;
    Start single;
    if(!refined)integerStart(blockX,range,d,single);
    const auto& current=refined?planned[next++]:single;' @'
    bool refined=next<available;
    Start single;
    const bool stripe=refined;
    if(plan173 && unsigned(blockX/blockSize)<plan173->cols){
      unsigned cell=unsigned(blockY/blockSize)*plan173->cols+unsigned(blockX/blockSize);
      if(cell>=plan173->first && cell-plan173->first<plan173->count){
        if(!joined173)joined173=plan173->acquire();
        if(joined173){
          const auto& ready173=plan173->cells[cell-plan173->first];
          single.cx=ready173.cx;single.cy=ready173.cy;
          single.best.set(ready173.x,ready173.y,ready173.error);
          ++used173;
          refined=true;
        }
      }
    }
    if(!refined)integerStart(blockX,range,d,single);
    const auto& current=stripe?planned[next++]:single;
'@
$code=Set-HotHook $code '    struct EstParams' ((Get-Content schedule173.inc -Raw)+"`n    struct EstParams")
$code=Set-HotHook $code '    struct EstParams
    {' "    struct EstParams`n    {`n      ::lotes173::Plan* plan;"
$code=Set-HotHook $code 'params->doubleRes, params->blockY, params->bitDepth );' 'params->doubleRes, params->blockY, params->bitDepth, params->plan );'
$code=Set-HotHook $code 'cEstParams.bitDepth = bitDepth;' @'
cEstParams.bitDepth = bitDepth;
        cEstParams.plan=scheduled173.count && &job==&jobs.back()?&scheduled173:nullptr;
'@
$code=Set-HotHook $code '    pollBeforeWait();
    taskCounter.wait();
  }
  else
  {
    for( const MotionSearchJob& job : jobs )' @'
    pollBeforeWait();
    taskCounter.wait();
    if(scheduled173.count)scheduled173.done.get();
  }
  else
  {
    for( const MotionSearchJob& job : jobs )
'@
[IO.File]::WriteAllText((Resolve-Path $path),$code)

$path='src/source/Lib/CommonLib/InterPrediction.cpp'
$code=(Get-Content $path -Raw).Replace("`r`n","`n")
$code=Set-HotHook $code 'bool prepareTail=::filters::flow && ::coop::stage(2)' @'
auto& budget173=::filters::meters[::filters::Dmvr];
    const bool ahead173=::filters::group173 && budget173.issued.load(std::memory_order_relaxed)<budget173.limit;
    bool prepareTail=(::filters::flow || ahead173) && ::coop::stage(2)
'@
$code=Set-HotHook $code 'blocks>=16 && blocks<=64 && !::coop::local.exhausted;' 'blocks>=(ahead173?8:16) && blocks<=64 && (ahead173||!::coop::local.exhausted);'
$code=Set-HotHook $code 'if(!packet&&!::coop::claim(cu.slice->poc,true))' 'if(!ahead173&&!packet&&!::coop::claim(cu.slice->poc,true))'
$code=Set-HotHook $code '::filters::meters[::filters::Dmvr].issued.load(std::memory_order_relaxed)>=::filters::meters[::filters::Dmvr].limit){' @'
(!packet || num<blocks/4) &&
           (::filters::group173 || budget173.issued.load(std::memory_order_relaxed)>=budget173.limit)){
'@
$code=Set-HotHook $code 'else if(!::filters::flow && bd==10 && dx<=16' 'else if(!::filters::flow && !::filters::group173 && bd==10 && dx<=16'
[IO.File]::WriteAllText((Resolve-Path $path),$code)

$path='src/source/Lib/CommonLib/TrQuant.cpp'
$code=(Get-Content $path -Raw).Replace("`r`n","`n")
$code=Set-HotHook $code '    std::vector<int> coeffVk;' "    std::vector<int16_t> verifyData173;`n    std::vector<int> coeffVk;"
$code=Set-HotHook $code '      coeffVk.resize(width*height*(fq?2:1));
      if(!::filters::run(transformKind,data,shift_1st,shift_2nd,1,coeffVk))coeffVk.clear();probe.finish();' @'
      if(::filters::defer173 && !fq){
        verifyData173=std::move(data);
      }else{
        coeffVk.resize(width*height*(fq?2:1));
        if(!::filters::run(transformKind,data,shift_1st,shift_2nd,1,coeffVk))coeffVk.clear();
        probe.finish();
      }
'@
$code=Set-HotHook $code '    if(!coeffVk.empty())for(int q=0;q<width*height;q++){' @'
    if(!verifyData173.empty())
      ::filters::verify173(transformKind,std::move(verifyData173),shift_1st,shift_2nd,dstCoeff.buf,width*height);
    if(!coeffVk.empty())for(int q=0;q<width*height;q++){
'@
[IO.File]::WriteAllText((Resolve-Path $path),$code)
