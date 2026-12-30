#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
Assert-Av2LayerBudget @{} 0
$bad=0
# At 85% confidence and 3% unstable cells, load=3 and tier=3.
foreach($mode in 7,8,9,11,13,14,15,17,19,21,23,25,27,29){
    $q=switch($mode){
        7 {1,4,5,3}
        8 {0,2,3,6}
        9 {3,5,6,3}
        11 {3,7,7,5}
        13 {3,5,6,3}
        14 {0,2,3,6}
        15 {3,5,6,3}
        17 {3,5,6,3}
        19 {3,4,5,3}
        21 {3,4,5,1}
        23 {3,4,5,0}
        25 {3,4,5,2}
        27 {3,4,5,2}
        29 {3,4,5,2}
    }
    $busy=if($mode -ge 19){1}else{3}
    $word=0xa8000000L+$busy*524288+85*4096+$q[0]+8*$q[1]+64*$q[2]+512*$q[3]
    foreach($case in 'ok','inactive','other','tag','bit','percent','negative','fractional','same','wrong','ref','cap','delta','total','incomplete','missing','unknown','mixed','truncated','usage','credit','headroom','hist','coverage','audit','totalBoost'){
        $b=@{mode=$mode;maps=6;checked=6;differences=0;changed=0;eligible=0;qindex_delta=0}
        $t=@{pictures=@();allocation=@();count=6}
        $p=@{open_me=@{frames=6};rate_trace=$t;budget_gpu=$b}
        if($mode -ge 13){
            $p.reference_votes=@{frames=6;cells=51;checked=42*[int]($mode -eq 14);boost=0}
            $p.local_gpu=@{inter=51}
        }
        foreach($i in 0..5){
            $r=[int]($i -lt 5)
            $t.pictures+=@{poc=$i;layer=$i;reference=$r}
            $delta=@(0,$q[0],$q[0],$q[1],$q[2],[int]($q[3] -gt 0))[$i]
            $t.allocation+=@{poc=$i;layer=$i;reference=$r;word=$word;room=if($r){20}else{1};delta=$delta}
            if($mode -ge 13){
                $t.allocation[$i].demand=@(1024,384,128,64,1,0)[$i]
                $t.allocation[$i].headroom=if(!$i){3}else{20}
                $v=switch($mode){
                    13 {3,4,2,0,0,0}
                    14 {0,0,0,0,0,0}
                    15 {3,6,3,0,0,0}
                    17 {3,7,4,1,0,0}
                    19 {3,6,3,0,0,0}
                    21 {3,7,4,1,0,0}
                    23 {3,9,6,3,0,0}
                    25 {3,4,2,0,0,0}
                    27 {1,2,1,0,0,0}
                    29 {1,2,1,0,0,0}
                }
                $t.allocation[$i].boost=$v[$i]
                $p.reference_votes.boost+=$v[$i]
            }
            if($i -gt 0 -and ($mode -notin 8,14 -or $i -ge 3)){$b.eligible++}
            if($delta){$b.changed++;$b.qindex_delta+=$delta}
        }
        $a=$t.allocation[4]
        $policy=$mode
        switch($case){
            inactive {$policy=0}
            other {$b.mode++}
            tag {$a.word=$word -bxor 0x40000000}
            bit {$a.word=$word -bxor 8}
            percent {$a.word=$word -bor (127*4096)}
            negative {$a.delta=-1}
            fractional {$a.delta=0.5}
            same {$a.poc=1}
            wrong {$a.layer=1}
            ref {$a.reference=0}
            cap {$a.room=1}
            delta {$a.delta++}
            total {$b.qindex_delta++}
            incomplete {$b.checked--}
            missing {$t.allocation=$t.allocation[0..4]}
            unknown {$a.poc=99}
            mixed {$t.pictures[5].poc=1}
            truncated {$t.truncated=$true}
            usage {$t.allocation[5].demand=5}
            credit {$a.boost=2}
            headroom {if($mode -lt 13){$a.demand=2}else{$a.headroom=0.9}}
            hist {$p.reference_votes=@{cells=52}}
            coverage {if($mode -lt 13){$a.boost=1}else{$p.reference_votes.frames=8}}
            audit {if($mode -lt 13){$a.boost=1}else{$p.reference_votes.checked++}}
            totalBoost {if($mode -lt 13){$a.boost=1}else{$p.reference_votes.boost++}}
        }
        try{Assert-Av2LayerBudget $p $policy}catch{
            if($case -eq 'ok'){throw}
            $bad++
            continue
        }
        if($case -ne 'ok'){throw "Accepted $case for $mode"}
    }
}
"Rejected $bad invalid picture budgets"
