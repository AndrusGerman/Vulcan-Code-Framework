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
Assert-Av2MiLayout @{} 0
foreach($case in 'ok','disabled','mismatch','omitted','query','miss','bytes','rows','peak','total','negative','overflow','count'){
    $p=New-FrameTrace
    $p.mi_layout=@{mode=2;page_size=4096;query_errors=0;misses=0;pages=1104;resident=620
        slots=@(1..4|ForEach-Object {@{stride=64;rows=32;bytes=1130496;pages=276;resident=155}})}
    $m=$p.mi_layout
    switch($case){
        ok {Assert-Av2MiLayout $p 2}
        mismatch {$m.mode=1}
        omitted {$p.Remove('mi_layout')}
        query {$m.query_errors++}
        miss {$m.misses++}
        bytes {$m.slots[0].bytes--}
        rows {$m.slots[1].rows=31}
        peak {$p.storage.peak_working_set=2MB}
        total {$m.resident--}
        negative {$m.slots[2].resident=-1}
        overflow {$m.slots[3].resident=277;$m.resident+=122}
        count {$m.slots=$m.slots[0..2];$m.pages=828;$m.resident=465}
    }
    if($case -eq 'ok'){continue}
    try{Assert-Av2MiLayout $p (2*[int]($case -ne 'disabled'))}catch{continue}
    throw "Accepted corrupt mode information layout $case"
}
'Rejected 12 inconsistent mode information measurements'
Assert-Av2LoopInputs @('test-stop7','test-stop7-direct1') '1' '1' '1'
Assert-Av2LoopInputs @('test','test-stop2','test-stop2-direct1') '2' '1' '1'
Assert-Av2LoopInputs @('test') '' '' ''
foreach($test in @(
    {Assert-Av2LoopInputs @('test-stop7-direct1') '1' '1' '1'},
    {Assert-Av2LoopInputs @('test-stop2','test-stop2-direct1') '1' '1' '1'},
    {Assert-Av2LoopInputs @('test') '1' '0' '1'},
    {Assert-Av2LoopInputs @('test') '2' '1' '0'},
    {Assert-Av2LoopInputs @('test') '3' '1' '1'}
)){
    try{& $test}catch{continue}
    throw "Invalid benchmark preflight accepted $test"
}
'Rejected 5 incomplete benchmark configurations'
Assert-Av2WorkerStorage @{} 0
foreach($case in 'ok','disabled','policy','mapping','negative','missing','calls','float','fraction',
                 'size','stride','count','total','assigned','macro','cache','extraWorker'){
    $p=New-FrameTrace
    $p.storage.assigned=220MB
    $p.storage.allocations=180
    $p.pools.ready.count=4
    $p.worker_storage=@{rate_costs=@{calls=4;bytes=30036544};mode_cache=@{calls=4;bytes=3384320}
        candidates=@{calls=4;bytes=3214400};macroblock=@{calls=4;bytes=8171648}}
    $s=$p.worker_storage
    switch($case){
        ok {Assert-Av2WorkerStorage $p 1}
        policy {$p.Remove('worker_storage')}
        mapping {$p.storage.mapped=$false}
        negative {$s.mode_cache.bytes=-4}
        missing {$s.Remove('macroblock')}
        calls {$s.rate_costs.calls--}
        float {$s.rate_costs.bytes=30036544.0}
        fraction {$s.mode_cache.bytes++}
        size {$s.rate_costs.bytes+=4}
        stride {$s.candidates.bytes+=4}
        count {$p.pools.ready.Remove('count')}
        total {$p.storage.allocations=162}
        assigned {$p.storage.assigned=130MB}
        macro {$s.macroblock.bytes+=4}
        cache {$s.mode_cache.bytes+=4}
        extraWorker {$p.pools.ready.count++}
    }
    if($case -eq 'ok'){continue}
    try{Assert-Av2WorkerStorage $p ([int]($case -ne 'disabled'))}catch{continue}
    throw "Invalid worker table accepted $case"
}
'Rejected 16 inconsistent worker storage measurements'
