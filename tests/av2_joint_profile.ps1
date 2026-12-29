#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
function New-JointProfile([long]$rounds){
    @{compute=@{calls=1}; mode=2; checked=8; differences=0; pairs=32
      exhaustive_pairs=5760; exhaustive_rounds=180; rounds=$rounds
      pair_evaluations=$rounds*32}
}
$cases=0
foreach($count in 43,74,148){
    Assert-Av2JointRounds (New-JointProfile $count)
    foreach($kind in 'badCounts','reordered','score','missing','fraction','few','many','extra','baseline','pairLimit'){
        $j=New-JointProfile $count
        switch($kind){
            badCounts {$j.pair_evaluations++}
            reordered {$j.differences=1}
            score {$j.checked--}
            missing {$j.Remove('rounds')}
            fraction {$j.rounds=43.5}
            few {$j.rounds=42;$j.pair_evaluations=42*32}
            many {$j.rounds=149;$j.pair_evaluations=149*32}
            extra {$j.exhaustive_rounds++}
            baseline {$j.exhaustive_pairs--}
            pairLimit {$j.pairs=1025;$j.exhaustive_pairs=180*1025;$j.pair_evaluations=$count*1025}
        }
        $caught=$false
        try {Assert-Av2JointRounds $j} catch {$caught=$true}
        if(!$caught){throw "Invalid work accepted for $kind at $count"}
        ++$cases
    }
}
"Rejected $cases inconsistent joint profiles"
