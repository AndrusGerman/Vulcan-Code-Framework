#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
function New-FrameTrace {
    @{storage=@{mapped=$true;failures=0;outstanding=0;chunks=1;allocations=155;assigned=192MB;reserved=256MB
                peak_working_set=300MB;peak_commit=140MB;alignment=4096}
      pools=@{children=@{count=4};parents=@{count=74};ready=@{resident=88MB}}
      frame_storage=@{heap_fallback=0;omitted_cdef=@{calls=4;bytes=40MB};motion=@{calls=0;bytes=0}
         decision=@{calls=20;bytes=35MB};vkcf_map=@{calls=80;bytes=52MB};final_blocks=@{calls=47;bytes=3513344}}}
}
Assert-Av2FrameStorage @{} 0
Assert-Av2FrameStorage (New-FrameTrace) 1
foreach($case in 'fallback','live','negative','missing','empty','align','excess','calls','children','parents',
                 'omitted','disabled','mixed','ready','peak','stale','float'){
    $p=New-FrameTrace
    $f=$p.frame_storage
    switch($case){
        fallback {$f.heap_fallback++}
        live {$p.storage.outstanding++}
        negative {$f.decision.bytes=-1}
        missing {$f.Remove('motion')}
        empty {$f.final_blocks.calls=0}
        align {$p.storage.alignment=65536}
        excess {$f.final_blocks.bytes=180MB}
        calls {$f.final_blocks.calls=81}
        children {$p.pools.children.count--}
        parents {$f.vkcf_map.calls=73}
        omitted {$f.omitted_cdef.calls=3}
        mixed {$p.storage.mapped=$false}
        ready {$p.pools.ready.Remove('resident')}
        peak {$p.storage.Remove('peak_commit')}
        stale {$f.Remove('heap_fallback')}
        float {$f.motion.bytes=1.5}
    }
    try{Assert-Av2FrameStorage $p ([int]($case -ne 'disabled'))}catch{continue}
    throw "Accepted corrupt frame table $case"
}
'Rejected 17 inconsistent frame storage measurements'
