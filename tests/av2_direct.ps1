#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
function New-DirectProfile {
    @{cdef_gpu=@{compute=@{calls=4};blocks=518400;streamed=$true}
      cdef_view=@{frames=3;fallback=1;applied=2;host_copy_bytes_saved=199065600}}
}
Assert-Av2Direct @{} 0
$f=New-DirectProfile
$f.cdef_view=@{frames=0;fallback=2;applied=0;host_copy_bytes_saved=0}
Assert-Av2Direct $f 1 -ExpectFallback
$refused=$false
try{Assert-Av2Direct $f 1}catch{$refused=$true}
if(!$refused){throw 'Fallback was counted as acceleration'}
Assert-Av2Direct (New-DirectProfile) 1
foreach($case in 'absent','missing','over','empty','apply','bytes','neg','blocks','off','stream'){
    $p=New-DirectProfile
    switch($case){
        absent {$p.Remove('cdef_view')}
        missing {$p.cdef_view.Remove('fallback')}
        over {$p.cdef_view.fallback=2}
        empty {$p.cdef_view.frames=0}
        apply {$p.cdef_view.applied=4}
        bytes {$p.cdef_view.host_copy_bytes_saved++}
        neg {$p.cdef_view.fallback=-1}
        blocks {$p.cdef_gpu.blocks--}
        stream {$p.cdef_gpu.streamed=$false}
    }
    try { Assert-Av2Direct $p ([int]($case -ne 'off')) } catch { continue }
    throw "Accepted broken direct trace $case"
}
$label='case-rank17-contest5-angle1-key3-stop13-warp0-margin7'
Assert-Av2LoopInputs @($label,"$label-direct2") '1' '1' '1'
$bad=0
foreach($case in 'ok','off','count','size','odd','missing','zero','negative','float'){
    $p=New-DirectProfile
    $p.planes_saved=@{dlf=@{pairs=12;allocation_bytes=240000}}
    $p.dlf_pool=@{created=3;reused=9;allocated_bytes=30000;reused_bytes=90000}
    $mode=2
    switch($case){
        off {$mode=1}
        count {$p.dlf_pool.created++}
        size {$p.dlf_pool.reused_bytes+=2}
        odd {$p.dlf_pool.reused_bytes--;$p.dlf_pool.allocated_bytes++}
        missing {$p.Remove('dlf_pool')}
        zero {$p.dlf_pool.reused=0;$p.dlf_pool.created=12}
        negative {$p.dlf_pool.allocated_bytes=-2}
        float {$p.dlf_pool.reused=9.0}
    }
    try{Assert-Av2Direct $p $mode}catch{if($case -eq 'ok'){throw};$bad++;continue}
    if($case -ne 'ok'){throw "DLF case accepted $case"}
}
"Direct CDEF accounting passed, rejected $bad invalid DLF profiles"
