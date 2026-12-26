$file='src/source/Lib/EncoderLib/InterSearch.cpp'
$all=Get-Content -Raw $file
$start=$all.IndexOf('inline void InterSearch::xTZSearchHelp(')
$end=$all.IndexOf('inline void InterSearch::xTZ2PointSearch(')
if($start -lt 0 -or $end -le $start){throw 'TZ layout changed'}
$code=$all.Substring($start,$end-$start)
foreach($needle in 'xTZAcceptIfBetter( rcStruct, candidate, m_cDistParam.distFunc( m_cDistParam ) );','xTZAcceptIfBetter( rcStruct, m_tzQueue[k], m_cDistParam.distFunc( m_cDistParam ) );','m_cDistParam.sadFourPositions( m_cDistParam, refs, sads );'){
    if(!$code.Contains($needle)){throw $needle}
    $four=if($needle.Contains('sadFourPositions')){'true'}else{'false'}
    $code=$code.Replace($needle,"::trace::sad($four); "+$needle)
}
Set-Content $file ('#include "candidates.hpp"'+"`n"+$all.Substring(0,$start)+$code+$all.Substring($end))
$file='src/source/Lib/CommonLib/InterPrediction.cpp'
$code=Get-Content $file -Raw
$i=$code.IndexOf('void InterPrediction::xPredInterUni(')
if($i -lt 0){throw 'InterPrediction'}
$code=$code.Insert($code.IndexOf('{',$i)+1,"`n  VV_TRACE(P_MOTION_COMP);`n")
Set-Content $file ('#include "profile.hpp"'+"`n"+$code)

