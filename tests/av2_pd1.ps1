#requires -Version 7.0
$ErrorActionPreference='Stop'
function New-FastBucket([int]$n){
    @{tested=$n;pruned=$n;pixels=256*$n;prediction_ms=1.0*$n;distortion_ms=0;decision_ms=0;pruned_ms=1.0*$n}
}
function New-Measurement($values){@{pd1=@{inter_picture=$values}}}
function New-Profile{
    @{failures=0;mismatches=0;pd1=@{calls=1}
      decisions=New-Measurement @{large=@{setup_mv_ms=2;shortlist_ms=10;refine_ms=5;final_rd_ms=4;winner_ms=3}}
      shortlist=New-Measurement @{intra_directional=New-FastBucket 1;intra_other=New-FastBucket 1
          intra_mrl=New-FastBucket 1;intrabc=New-FastBucket 0;inter_single=New-FastBucket 3;inter_compound=New-FastBucket 2}
      single_motion=New-Measurement @{warped_or_other=New-FastBucket 2;tip=New-FastBucket 1
          anchor_match=New-FastBucket 1;within_one=New-FastBucket 1}
      warp_motion=New-Measurement @{delta=New-FastBucket 1;stack=New-FastBucket 1}
      compound_motion=New-Measurement @{refinemv=New-FastBucket 2;rank_proposed=New-FastBucket 1}}
}
$path=[IO.Path]::GetTempFileName()
try{
    $failed=0
    foreach($case in 'valid','unknown','wrong','double','negative','counter','family','coverage','time','pixel','timing'){
        $p=New-Profile
        switch($case){
            unknown {$p.mismatches=1}
            wrong {$p.single_motion.pd1.inter_picture.tip.tested=3}
            double {$p.compound_motion.pd1.inter_picture.other=New-FastBucket 1}
            negative {$p.shortlist.pd1.inter_picture.intra_mrl.pruned=-1}
            counter {$p.shortlist.pd1.inter_picture.intra_other.pruned=7}
            family {$p.warp_motion.pd1.inter_picture.Remove('stack')}
            coverage {$p.decisions.pd1.inter_picture.large.shortlist_ms=4}
            time {$p.shortlist.pd1.inter_picture.intra_other.pruned_ms=8}
            pixel {$p.warp_motion.pd1.inter_picture.stack.pixels++}
            timing {$p.compound_motion.pd1.inter_picture.refinemv.decision_ms++}
        }
        $p|ConvertTo-Json -Depth 6|Set-Content -LiteralPath $path
        try{$a=& "$PSScriptRoot/../benchmarks/av2-pd1.ps1" -Profile $path}
        catch{if($case -eq 'valid'){throw};$failed++;continue}
        if($case -ne 'valid' -or $a.tested -ne 8 -or $a.pruned -ne 8 -or
           $a.fastWorkerMs -ne 8 -or $a.prunedWorkerMs -ne 8 -or $a.families.Count -ne 7){
            throw "Invalid PD1 aggregation $case"
        }
    }
    $p=New-Profile
    $p.pd1_phases=@{}
    foreach($kind in 'setup','intra','inter_empty','inter_residual'){
        $p.pd1_phases[$kind]=@{}
        foreach($area in 'le_8x8','le_16x16','le_32x32','le_64x64','larger'){
            $times=if($kind -eq 'setup'){
                @{initial=1;mv_table=0;prepare_search=0;me_refine=0;prune_subpel=0;pme=0;configure=1}
            }else{
                @{prediction=0;prepare_tx=0;luma_or_intra=1;chroma=0;finish=0}
            }
            $p.pd1_phases[$kind][$area]=@{worker_ms=$times;calls=1;pixels=64}
            $p.decisions.pd1.inter_picture[$area]=@{blocks=1;finalists=3;setup_mv_ms=2;shortlist_ms=10;refine_ms=0;final_rd_ms=3;winner_ms=0}
        }
    }
    $p.decisions.pd1.inter_picture.Remove('large')
    foreach($case in 'valid','calls','overlap','time','missing','setup'){
        $q=$p|ConvertTo-Json -Depth 7|ConvertFrom-Json -AsHashtable
        switch($case){
            calls {$q.pd1_phases.setup.le_8x8.calls=2}
            overlap {$q.decisions.pd1.inter_picture.larger.finalists=2}
            time {$q.pd1_phases.inter_empty.larger.worker_ms.chroma=1}
            missing {$q.pd1_phases.intra.le_64x64.worker_ms.Remove('finish')}
            setup {$q.pd1_phases.setup.le_32x32.worker_ms.initial=2}
        }
        $q|ConvertTo-Json -Depth 7|Set-Content -LiteralPath $path
        try{$a=& "$PSScriptRoot/../benchmarks/av2-pd1.ps1" -Profile $path}
        catch{if($case -eq 'valid'){throw};$failed++;continue}
        if($case -ne 'valid' -or $a.phases.setup.calls -ne 5 -or $a.phases.inter_empty.luma_or_intra -ne 5){
            throw "Invalid phase accounting $case"
        }
    }
    "AV2 PD1 family accounting OK, $failed invalid reports rejected"
}finally{Remove-Item -LiteralPath $path}
