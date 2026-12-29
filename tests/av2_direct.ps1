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
'Direct CDEF accounting passed'
