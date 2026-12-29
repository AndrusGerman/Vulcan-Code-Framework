function Assert-Av2Coherence($Profile,[int]$Mode){
    $c=$Profile.coherence
    if($Mode -ne [int]$c.mode -or $Mode -notin 0..3){throw 'Coherence mode mismatch'}
    if(!$Mode){return}
    if(!$c.frames -or $c.frames -ne $Profile.open_me.frames -or $Profile.open_me.tree_differences -or
       $c.cells32 -lt 0 -or $c.cells64 -lt 0 -or $c.cells32%16 -or $c.cells64%16 -or
       $c.cells32+$c.cells64+64*$Profile.field.regions128 -ne 16*$Profile.open_me.regions){
        throw 'Inconsistent GPU partition coverage'
    }
}

# Validate one-factor controls against the actual SVT shortcut counters.
function Assert-Av2Review($Profile,[int]$Mode){
    $r=$Profile.review
    if($Mode -ne [int]$r.mode -or $Mode -notin 0..6){throw 'Review mode mismatch'}
    if(!$Mode){return}
    if($r.calls.Count -ne 5 -or $r.layers.Count -ne 5){throw 'Missing review counts'}
    $skips=@($Profile.field.pd0_replaced,$Profile.field.shortlists,
             $Profile.open_me.refinements_saved,$Profile.field.intra_skipped,$Profile.field.refs_pruned)
    for($i=0;$i -lt 5;$i++){
        $counts=$r.layers[$i]
        if($counts.Count -ne 8 -or ($counts|Measure-Object -Sum).Sum -ne $r.calls[$i] -or
           ($counts|Measure-Object -Minimum).Minimum -lt 0){throw "Bad layer accounting $i"}
        if($Mode -eq 6 -or $Mode -eq ($i+1)){
            if(!$r.calls[$i] -or $null -eq $skips[$i] -or $skips[$i]){throw "Review path not exercised $i"}
        }elseif($r.calls[$i]){throw "Unexpected intervention $i"}
    }
}
