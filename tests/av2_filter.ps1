#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
$base='dual-flujo-local3-rank17-contest5-angle1-key3-stop13-warp0'
Assert-Av2TemporalProfile @{} 0
foreach($bad in "$base-root27-tf5","$base-root27-tf1-tf2","$base-root28-tf1","cpu-tf2","$base-tf0"){
    try{Get-Av2BranchMode $bad|Out-Null}catch{continue}
    throw "Invalid selector $bad"
}
$count=0
foreach($filter in 1..4){
    $branch=Get-Av2BranchMode "$base-root27-tf$filter"
    if($branch.filter -ne $filter -or $branch.base -ne $base -or $branch.root -ne 27){throw 'Temporal suffix'}
    foreach($live in $false,$true){
        foreach($case in 'ok','partial','absent','chroma','negative','skipped','missing','profile','mixed','audit','diff','invalid','frames'){
            $v=@{calls=21;pixels=174182400;chroma_frames=21;references=65;profile=$filter;verify_live=$live;checked=23400*[int]$live;differences=0}
            $p=@{mode=71;tf_gpu=$v}
            switch($case){
                partial {$v.references=20}
                absent {$v.calls=0}
                chroma {$v.chroma_frames++}
                negative {$v.pixels=-1}
                skipped {$v.pixels=0}
                missing {$v.Remove('differences')}
                profile {$v.profile=0}
                mixed {$v.verify_live=!$live}
                audit {$v.checked=[int](!$live)}
                diff {$v.differences=1}
                invalid {$p.mode=69}
                frames {$v.calls=12.5}
            }
            try{Assert-Av2TemporalProfile $p $filter -Live:$live}catch{
                if($case -eq 'ok'){throw}
                $count++
                continue
            }
            if($case -ne 'ok'){throw "Accepted $case"}
        }
    }
}
"Rejected $count inconsistent temporal filter traces"
