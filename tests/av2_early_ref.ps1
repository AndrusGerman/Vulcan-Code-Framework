#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
function New-EarlyTrace([int]$mode){
    $r=@{mode=$mode;frames=3;tiles=6120;checked=6120*[int]($mode%2 -eq 0);errors=0
         layers=@(foreach($i in 0..7){
             @{blocks=2;proposed=7;protected=3;filtered=2;groups=10;winners=2;hits=1}
         })}
    @{open_me=@{frames=3};contest_gpu=@{frames=3;tiles=6120};rank_gpu=@{mode=17;tiles=6120};early_gpu=$r}
}
Assert-Av2Early @{} 0
$count=0
foreach($mode in 1..4){
    Assert-Av2Early (New-EarlyTrace $mode) $mode
    foreach($case in 'mode','coverage','check','errors','rank','tx','tiles','layers','tooMany',
                     'groups','unused','overlap','missing','disable','hits','winners','negative'){
        $p=New-EarlyTrace $mode
        $a=$p.early_gpu
        $l=$a.layers[3]
        $policy=$mode
        switch($case){
            mode {$a.mode++}
            coverage {$p.open_me.frames++}
            check {$a.checked++}
            errors {$a.errors++}
            rank {$p.rank_gpu.mode=14}
            tx {$p.tx_gpu=@{mode=1}}
            tiles {$a.tiles++}
            layers {$a.layers=$a.layers[0..6]}
            tooMany {$l.proposed=11+2*[int]($mode -ge 3)}
            groups {$l.groups=1}
            unused {foreach($entry in $a.layers){$entry.filtered=0;$entry.groups=0;$entry.hits=0}}
            overlap {$l.protected=6}
            missing {$l.Remove('hits')}
            disable {$policy=0}
            hits {$l.hits=3}
            winners {$l.winners=3}
            negative {$l.blocks=-1}
        }
        $caught=$false
        try{Assert-Av2Early $p $policy}catch{$caught=$true}
        if(!$caught){throw "Accepted invalid reference trace for $mode/$case"}
        ++$count
    }
}
"Rejected $count inconsistent early reference histories"
