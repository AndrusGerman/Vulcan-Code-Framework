#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
function New-CacheReport([int]$policy){
    $s=@{cache_override=$policy}
    if($policy){
        $s.reuse=@{queries=10;matches=7;checked=7*[int]!($policy%2);errors=0;rejected=6;pixels=1536}
    }
    if($policy -ge 3){
        $s.extra=@{queries=4;matches=3;rejected=2;pixels=512}
    }
    $s
}
$failed=0
foreach($stop in 9,11,13){
    $base="trial-stop$stop"
    Assert-Av2LoopInputs @("$base-warp0","$base-warp1","$base-warp2","$base-warp3","$base-warp4") '' '' ''
    foreach($cache in 0..4){
        $p=New-CacheReport $cache
        Assert-Av2WarpCache $p $stop $cache
        if($cache){
            try{Assert-Av2LoopInputs @($base,"$base-warp$cache") '' '' ''}catch{$failed++;continue}
            throw 'Accepted a run without the matching cache-off control'
        }
    }
    foreach($cache in 3,4){
        foreach($case in 'missing','forged','unreported','unexpected','badTotal','overlap','delta','empty','negative',
                         'badPolicy','typo','changed','checked','badPixels','coverage','additional','noExtra'){
            $p=New-CacheReport $cache
            $mode=$stop
            $expected=$cache
            switch($case){
                missing {$p.Remove('cache_override')}
                forged {$p.cache_override=0}
                unreported {$expected=-1}
                unexpected {$mode=10}
                badTotal {$p.extra.queries=14}
                overlap {$p.extra.matches=1}
                delta {$p.extra.pixels=1536}
                empty {$p.extra.Remove('queries')}
                negative {$p.extra.queries=-4}
                badPolicy {$expected=$p.cache_override=0}
                typo {$p.cache_override=[string]$cache}
                changed {$p.reuse.errors=1}
                checked {$p.reuse.checked++}
                badPixels {$p.extra.pixels++}
                coverage {$p.extra.queries=8}
                additional {$expected=$p.cache_override=$cache-2}
                noExtra {$p.Remove('extra')}
            }
            try{Assert-Av2WarpCache $p $mode $expected}catch{$failed++;continue}
            throw "Accepted cache mismatch $stop/$cache/$case"
        }
    }
}
"Rejected $failed inconsistent cache profiles and missing controls"
