#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
function New-RankTrace([int]$mode){
    $audit=$mode%2 -eq 0
    $layers=foreach($i in 0..7){
        @{blocks=0;unknown=0;trials=@(0,0,0,0);rejected=@(0,0,0,0);winners=@(0,0,0,0)}
    }
    $layers[5].blocks=4
    $layers[5].trials=@(3,0,0,0)
    if($mode -notin 9,10){$layers[5].trials[1]=2}
    if($mode -notin 13,14){$layers[5].trials[2]=2;$layers[5].trials[3]=[int]($mode -gt 10)*5}
    if($audit){$layers[5].rejected[0]=2;$layers[5].winners[0]=1}
    @{rank_gpu=@{mode=$mode;frames=4;tiles=20;layers=$layers;errors=0;checked=20*[int]$audit}
      open_me=@{frames=4}}
}
$checks=0
foreach($mode in 9..18){
    Assert-Av2Rank (New-RankTrace $mode) $mode
    foreach($mutation in 'other','tiles','checked','error','frames','unknown','count','outcome','empty','incorrect','fraction','absent','duplicate','blank'){
        $profile=New-RankTrace $mode
        $r=$profile.rank_gpu
        $l=$r.layers[5]
        switch($mutation){
            other {$r.mode=19}
            tiles {$r.tiles=-1}
            checked {$r.checked++}
            error {$r.errors=1}
            frames {$r.frames++}
            unknown {$l.unknown=1}
            count {$l.trials[0]=-1}
            outcome {$l.rejected[0]++}
            empty {$l.blocks=0}
            incorrect {
                if($mode -le 10){$l.trials[1]++}
                elseif($mode -in 13,14){$l.trials[3]++}
                else{$l.winners[3]=6}
            }
            fraction {$l.trials[0]=4.5}
            absent {$l.winners[0]=$null}
            duplicate {$l.blocks=1;$l.rejected[0]=0;$l.winners[0]=2}
            blank {$l.trials=$l.rejected=$l.winners=@(0,0,0,0)}
        }
        $caught=$false
        try {Assert-Av2Rank $profile $mode} catch {$caught=$true}
        if(!$caught){throw "Accepted $mutation in $mode"}
        $checks++
    }
}
"Rejected $checks inconsistent rank traces"
