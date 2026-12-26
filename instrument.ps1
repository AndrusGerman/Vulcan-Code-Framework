$lib='src/source/Lib'
$prof="$lib/CommonLib/TimeProfiler.h"
$header=Get-Content -Raw $prof
$names=@([regex]::Matches($header,'E_\( (P_\w+)\s*\)')|ForEach-Object {$_.Groups[1].Value}) + @('P_TZ_INTEGER','P_FULL_INTEGER','P_MERGE_RD','P_MCTF_COARSE','P_MCTF_REFINED','P_GPU_HOST','P_MOTION_COMP')
if ($names.Count -lt 40){throw 'Stage list changed'}
Set-Content stages.inc (($names -join ",\n").Replace('\n',"`n")+",")
Set-Content labels.inc ('"'+($names -join '","')+'"')
Add-Content $prof @'
#include "profile.hpp"
#undef PROFILER_SCOPE_AND_STAGE
#undef PROFILER_SCOPE_AND_STAGE_EXT
#undef PROFILER_SCOPE_TOP_LEVEL_EXT
#undef PROFILER_EXT_ACCUM_AND_START_NEW_SET
#define PROFILER_SCOPE_AND_STAGE(c,p,s) VV_TRACE(s)
#define PROFILER_SCOPE_AND_STAGE_EXT(c,p,s,cs,ch) VV_TRACE(s)
#define PROFILER_SCOPE_TOP_LEVEL_EXT(c,p,s,cs) VV_TRACE(s)
#define PROFILER_EXT_ACCUM_AND_START_NEW_SET(c,p,s,cs,ch) do {if(::trace::active)::trace::enter(::trace::s);}while(0)
'@
function Add-Measure($file,$fn,$stage){
    $path="$lib/$file.cpp"
    $data=Get-Content -Raw $path
    $start=$data.IndexOf($fn)
    if($start -lt 0){throw $fn}
    $pos=$data.IndexOf('{',$start)+1
    Set-Content $path $data.Insert($pos," `n  VV_TRACE($stage);`n")
}
Add-Measure 'EncoderLib/InterSearch' 'void InterSearch::xTZSearch(' 'P_TZ_INTEGER'
Add-Measure 'EncoderLib/InterSearch' 'void InterSearch::xPatternSearch(' 'P_FULL_INTEGER'
Add-Measure 'EncoderLib/EncCu' 'void EncCu::xCheckRDCostUnifiedMerge(' 'P_MERGE_RD'
$path="$lib/CommonLib/MCTF.cpp"
$code=Get-Content $path -Raw
$code=$code.Replace('PROFILER_SCOPE_AND_STAGE( 1, _TPROF, P_MCTF_SEARCH );','::trace::Scope stageME(previous ? ::trace::P_MCTF_REFINED : ::trace::P_MCTF_COARSE);')
Set-Content $path $code

