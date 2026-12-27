$file='src/source/Lib/EncoderLib/EncSlice.cpp'
$t='#include "filters.hpp"'+"`n"+(Get-Content $file -Raw)
$t=$t.Replace('struct CtuEncParam',@'
struct SavedSAO {
  PelStorage buf;
  ::filters::Ticket packet=std::make_shared<::filters::Packet>(::filters::SaoAll);
};
struct CtuEncParam
'@).Replace('::ctumeter::Task timing;','::ctumeter::Task timing; std::shared_ptr<SavedSAO> saved;')
$i=$t.IndexOf('        if( checkReadyState )',$t.IndexOf('case SAO_FILTER:'))
$t=$t.Insert($i,"        if(ctuEncParam->saved && !ctuEncParam->saved->packet->done.load(std::memory_order_acquire))return false;`n")
$a=$t.IndexOf('          encSao.setCtuEncRsrc(',$i)
$b=$t.IndexOf('          encSao.decideCtuParams(',$a)
$t=$t.Insert($t.IndexOf(';',$b)+1,"`n          saved.reset();")
$t=$t.Remove($a,$b-$a).Insert($a,(Get-Content overlap-sao.inc -Raw)+"`n")
[IO.File]::WriteAllText((Resolve-Path $file),$t)
$file='src/source/Lib/CommonLib/InterPrediction.cpp'
$t=Get-Content $file -Raw
$i=$t.IndexOf('    int num = 0;',$t.IndexOf('void DMVR::xProcessDMVR('))
$t=$t.Insert($i,(Get-Content dmvr-flow.inc -Raw)+"`n")
$a=$t.IndexOf('        minCost  = distParam.distFunc(', $i)
$b=$t.IndexOf('        if( minCost <', $a)
$t=$t.Remove($a,$b-$a).Insert($a,@'
        if(prepareTail && num>=blocks/4)minCost=centres[num];
        else{
          minCost=distParam.distFunc(distParam)>>1;
          minCost-=minCost>>2;
          if(packet)++::filters::perf.host;
        }

'@)
$needle='if(bd==10 && dx<=16 && dy<=16 && distParam.subShift==1 && probe.take(dm))'
if(!$t.Contains($needle)){throw 'DMVR hook'}
$t=$t.Replace($needle,@'
if(packet && nextGpu<packet->items.size() && packet->items[nextGpu].index==unsigned(num)){
            if(nextGpu==0 && !packet->consume())THROW("DMVR batch failed");
            costsVk=std::move(packet->items[nextGpu++].output);
          }else if(!::filters::flow && bd==10 && dx<=16 && dy<=16 && distParam.subShift==1 && probe.take(dm))
'@)
[IO.File]::WriteAllText((Resolve-Path $file),$t)
