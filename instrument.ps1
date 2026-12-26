$lib='src/source/Lib'
$prof="$lib/CommonLib/TimeProfiler.h"
$header=Get-Content -Raw $prof
$names=@([regex]::Matches($header,'E_\( (P_\w+)\s*\)')|ForEach-Object {$_.Groups[1].Value}) + @('P_TZ_INTEGER','P_FULL_INTEGER','P_MERGE_RD','P_MCTF_COARSE','P_MCTF_REFINED','P_GPU_HOST','P_MOTION_COMP','P_TZ_DIAMOND','P_TZ_GRID','P_TZ_STAR')
# Track out-of-line methods. Nested stages charge only the innermost scope.
foreach($cls in 'InterSearch','EncCu','IntraSearch','CABACWriter','EncSlice','EncAdaptiveLoopFilter'){
    $path="$lib/EncoderLib/$cls.cpp"
    $body=Get-Content -Raw $path
    $methods=[regex]::Matches($body,"(?m)^(?:void|bool|int|double|unsigned|Distortion|uint32_t|uint64_t|CPelBuf) +${cls}::(\w+)\s*\([^;{}]*\)\s*(?:const\s*)?\{")
    if(!$methods.Count){throw "No methods: $cls"}
    for($j=$methods.Count-1;$j -ge 0;$j--){
        $m=$methods[$j]
        $label="F_${cls}_"+$m.Groups[1].Value
        if($names -cnotcontains $label){$names+=$label}
        $body=$body.Insert($m.Index+$m.Length,"`n  VV_TRACE($label);`n")
    }
    Set-Content $path ('#include "profile.hpp"'+"`n"+$body)
}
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
# Split the existing xTZSearch scope at phase boundaries without changing
# lifetimes of VVenC's local variables. Scope restores the caller on return.
$path="$lib/EncoderLib/InterSearch.cpp"
$code=Get-Content $path -Raw
$start=$code.IndexOf('void InterSearch::xTZSearch(')
foreach($mark in @(
    @('  // start search','P_TZ_DIAMOND'),
    @('  // raster search if distance is too big','P_TZ_GRID'),
    @('  // star refinement','P_TZ_STAR')
)){
    $pos=$code.IndexOf($mark[0],$start)
    if($pos -lt 0){throw $mark[0]}
    $code=$code.Insert($pos,"  if(::trace::active)::trace::enter(::trace::$($mark[1]));`n")
    $start=$pos+1
}
Set-Content $path $code

