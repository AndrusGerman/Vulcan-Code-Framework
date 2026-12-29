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
    "AV2 PD1 family accounting OK, $failed invalid reports rejected"
}finally{Remove-Item -LiteralPath $path}
