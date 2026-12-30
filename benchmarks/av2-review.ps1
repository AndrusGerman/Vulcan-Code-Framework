function Assert-Av2GdfPlanes($Profile,[ValidateRange(0,2)][int]$Mode,[int]$Width=0,[int]$Height=0){
    $r=$Profile.gdf_planes
    $a=$Profile.gdf_reuse
    if($null -ne $a.staging_bytes -or $null -ne $a.staged_units -or ($Mode -and $a)){
        foreach($name in 'staging_bytes','staged_units','units'){
            $v=$a.$name
            if(($v -isnot [int] -and $v -isnot [long]) -or $v -lt 0){throw "Invalid GDF $name"}
        }
        if($a.staging_bytes -notin 0,16777216 -or $a.staged_units -ne [int][bool]$a.staging_bytes*$a.units){
            throw 'Invalid GDF readback coverage'
        }
    }
    if(!$Mode){
        if($null -ne $r){throw 'Unexpected GDF plane upload'}
        return
    }
    $g=$Profile.gdf
    foreach($pair in @(@($r,'mode','shared','frames','units','uploaded_bytes','legacy_bytes'),
                      @($g,'frames','units','checked','differences'))){
        foreach($name in $pair[1..($pair.Count-1)]){
            $v=$pair[0].$name
            if(($v -isnot [int] -and $v -isnot [long]) -or $v -lt 0){throw "Invalid GDF $name"}
        }
    }
    if($r.mode -ne $Mode -or !$r.frames -or $r.shared -gt $r.frames -or $r.frames -gt $g.frames -or
       $r.units -lt $r.frames -or $r.units -gt $g.units -or $r.units -gt 2048L*$r.frames -or
       $r.legacy_bytes -ne 27968L*$r.units -or $r.uploaded_bytes -le 8L*$r.units -or
       $r.uploaded_bytes -gt 27968L*2048*$r.frames -or $g.differences -or
       $g.checked -ne $(if($Profile.mode -eq 10){$g.units}elseif($Mode -eq 2){$r.units}else{0})){
        throw 'GDF frame upload or score coverage mismatch'
    }
    if($Width -and $Height){
        $stripes=[long][Math]::Ceiling(($Height+8)/64.0)
        $units=[long][Math]::Ceiling($Width/64.0)*$stripes*$r.frames
        $expected=2L*$Width*($Height*(3L*$r.frames-$r.shared)+4L*$stripes*$r.frames)+8L*$units
        if($units -ne $r.units -or $r.uploaded_bytes -ne $expected){throw 'GDF plane geometry mismatch'}
    }
}
function Assert-Av2Frames($Profile,[bool]$Direct,[long]$Count){
    $h=$Profile.host_timing
    if([bool]$h.frame_api -ne $Direct -or $Count -le 0){throw 'AV2 frame transport mismatch'}
    if(!$Direct){return}
    foreach($n in 'borrowed_frames','converted_frames'){
        if($h.$n -isnot [long] -and $h.$n -isnot [int]){throw "Missing or invalid $n"}
        if($h.$n -lt 0 -or $h.$n -gt $Count){throw "Unexpected $n"}
    }
    if(($h.borrowed_frames+$h.converted_frames) -ne $Count -or
       !$h.process_peak_commit -or !$h.process_peak_working_set -or $h.child_peak_commit){
        throw 'Incomplete direct frame profile'
    }
}
function Assert-Av2Gap($Profile){
    $activity=$Profile.activity
    $gap=$activity.longest_queue_gap
    $epsilon=0.000001
    if($null -eq $activity.dropped -or $activity.dropped -or $activity.intervals -lt 1 -or
       !$gap -or !$gap.areas -or $gap.ms -le 0 -or
       [math]::Abs($gap.ms-$Profile.device_trace.longest_gap.gap_ms) -gt $epsilon){
        throw 'Incomplete activity coverage'
    }
    foreach($time in $gap.ms,$gap.uncovered_ms,$gap.overlap_ms){
        if($null -eq $time -or ![double]::IsFinite($time) -or $time -lt 0){throw 'Invalid gap time'}
    }
    $covered=$gap.overlap_ms+$gap.uncovered_ms
    $shared=0.0
    foreach($item in $gap.areas.psobject.Properties){
        $row=$item.Value
        foreach($time in $row.wall_ms,$row.worker_ms){
            if($null -eq $time -or ![double]::IsFinite($time) -or $time -le 0){throw 'Invalid stage time'}
        }
        if($row.wall_ms -gt $gap.ms+$epsilon -or $row.worker_ms+$epsilon -lt $row.wall_ms){
            throw 'Stage outside gap'
        }
        if($item.Name -in 'lock_wait','submit_fence'){continue}
        if($null -eq $row.alone_ms -or ![double]::IsFinite($row.alone_ms) -or $row.alone_ms -lt 0 -or
           $row.alone_ms -gt $row.wall_ms+$epsilon -or $row.wall_ms-$row.alone_ms -gt $gap.overlap_ms+$epsilon){
            throw 'Invalid exclusive stage time'
        }
        $covered+=$row.alone_ms
        $shared+=$row.wall_ms-$row.alone_ms
    }
    if([math]::Abs($covered-$gap.ms) -gt $epsilon -or $shared+$epsilon -lt 2*$gap.overlap_ms){
        throw 'Invalid gap accounting'
    }
}
function Assert-Av2History($Profile){
    $t=$Profile.device_trace
    if(!$t.batch -or $t.batch -ne $t.completed -or $t.submitted -ne $t.completed -or
       $t.device_lost -or $t.host -ne 'idle' -or $t.recent.Count -ne [math]::Min(16,[int]$t.batch)){
        throw 'Incomplete device history'
    }
    $id=$t.batch-$t.recent.Count
    foreach($sample in $t.recent){
        $id++
        if($sample.batch -ne $id){throw 'Nonconsecutive queue history'}
    }
    foreach($s in @($t.recent)+@($t.slowest_fence,$t.longest_gap)){
        foreach($v in $s.engine,$s.batch,$s.recorded_mask,$s.map,$s.first_row,$s.rows,$s.planes,
                       $s.upload_bytes,$s.readback_bytes,$s.joint_blocks,$s.joint_pairs){
            if(($v -isnot [int] -and $v -isnot [long]) -or $v -lt 0){throw 'Invalid device history counter'}
        }
        if($s.complete -isnot [bool] -or $s.timed -isnot [bool]){throw 'Invalid device history state'}
        if(!$s.complete -or !$s.timed -or $s.batch -lt 1 -or $s.batch -gt $t.batch -or
           ($s.recorded_mask -band 130) -ne 130 -or $s.engine -lt 0 -or $s.engine -gt 8){
            throw 'Unfinished device sample'
        }
        foreach($time in $s.gap_ms,$s.submit_to_fence_ms,$s.gpu_ms){
            if($null -eq $time -or ![double]::IsFinite($time) -or $time -lt 0){throw 'Invalid queue time'}
        }
        if($s.gap_ms -gt $t.longest_gap.gap_ms -or $s.submit_to_fence_ms -gt $t.slowest_fence.submit_to_fence_ms){
            throw 'Invalid queue maximum'
        }
        if($s.map){
            if($s.engine -ne 4 -or $s.rows -lt 1 -or $s.first_row -lt 0 -or $s.planes -notin 1,2,3 -or
               $s.joint_pairs -or $s.joint_blocks -or !($s.recorded_mask -band 260) -or
               [bool]$s.upload_bytes -ne [bool]($s.recorded_mask -band 512) -or
               [bool]$s.readback_bytes -ne [bool]($s.recorded_mask -band 32) -or
               (!$Profile.cdef_gpu.streamed -and $s.upload_bytes -and $s.first_row)){throw 'Incomplete CDEF map history'}
            if($Profile.cdef_gpu.streamed -and (!$s.upload_bytes -or !$s.readback_bytes -or
               $s.upload_bytes -gt $Profile.cdef_gpu.peak_upload_bytes -or
               $s.readback_bytes -gt $Profile.cdef_gpu.peak_readback_bytes)){
                throw 'Incomplete CDEF band transfers'
            }
        }elseif($s.recorded_mask -band 64){
            if($s.engine -ne 4 -or $s.joint_pairs -lt 1 -or $s.joint_pairs -gt 1024 -or
               $s.joint_blocks -lt 1 -or $s.joint_blocks -gt 4096){throw 'Incomplete joint history'}
        }elseif($s.engine -eq 4 -or $s.joint_pairs -or $s.joint_blocks -or $s.upload_bytes -or $s.readback_bytes -or $s.rows -or
                ($s.recorded_mask -band 804)){throw 'Mixed device history'}
    }
}
function Assert-Av2JointRounds($j){
    if(!$j){return}
    # Older binaries predate the GPU convergence counter.
    if($null -eq $j.rounds -and $null -eq $j.exhaustive_rounds -and
       $null -eq $j.pair_evaluations -and $null -eq $j.exhaustive_pairs){return}
    $calls=$j.compute.calls
    foreach($v in $calls,$j.rounds,$j.pairs,$j.pair_evaluations,$j.exhaustive_pairs,$j.exhaustive_rounds){
        if(($v -isnot [int] -and $v -isnot [long]) -or $v -lt 0){throw 'Invalid joint work counter'}
    }
    if($j.pairs -lt $calls -or $j.pairs -gt 1024L*$calls -or $j.differences -or
       $j.exhaustive_rounds -ne 180L*$calls -or $j.exhaustive_pairs -ne 180L*$j.pairs -or
       $j.rounds -lt 43L*$calls -or $j.rounds -gt 148L*$calls -or
       $j.pair_evaluations -lt 43L*$j.pairs -or $j.pair_evaluations -gt 148L*$j.pairs -or
       ($calls -eq 1 -and $j.pair_evaluations -ne $j.pairs*$j.rounds) -or
       ($j.mode -eq 2 -and $j.checked -ne 8L*$calls)){throw 'Inconsistent joint search history'}
}
function Assert-Av2CdefBatch($Profile,[ValidateRange(0,8)][int]$Expected,[ValidateRange(0,2)][int]$Staged=0,[ValidateRange(0,1)][int]$Compact=0){
    Assert-Av2JointRounds $Profile.joint_gpu
    $m=$Profile.cdef_gpu
    if(!$m){return}
    if([int]$m.staged -ne [int]($Staged -gt 0) -or [bool]$m.streamed -ne ($Staged -eq 2)){
        throw 'CDEF transfer policy mismatch'
    }
    if($null -ne $m.streamed -or $Staged -eq 2){
        if($m.streamed -isnot [bool] -or ($m.streamed -and !$Expected)){throw 'Invalid CDEF stream policy'}
        foreach($n in 'upload_commands','readback_commands','peak_upload_bytes','peak_readback_bytes'){
            if(($m.$n -isnot [int] -and $m.$n -isnot [long]) -or $m.$n -lt 0){throw "Invalid CDEF $n"}
        }
        $up=if($m.streamed){$m.submits}else{$m.uploads}
        $down=if($m.streamed){$m.submits}else{$m.copies}
        if($m.upload_commands -ne $up -or $m.readback_commands -ne $down -or
           [bool]$up -ne [bool]$m.peak_upload_bytes -or !$m.peak_readback_bytes -or
           $m.peak_upload_bytes%4 -or $m.peak_readback_bytes%4 -or
           $m.peak_upload_bytes -gt $m.upload_capacity -or $m.peak_upload_bytes -gt $m.uploaded_bytes -or
           $m.peak_readback_bytes -gt $m.copied_bytes -or
           [long]$up*$m.peak_upload_bytes -lt $m.uploaded_bytes -or
           [long]$down*$m.peak_readback_bytes -lt $m.copied_bytes){
            throw 'Inconsistent CDEF transfer commands'
        }
    }
    $dense=$m.copied_bytes
    if([int]$m.compact -ne $Compact -or ($Compact -and !$Expected)){throw 'CDEF compact policy mismatch'}
    if($null -ne $m.compact -or $null -ne $m.dense_bytes){
        if($m.compact -isnot [bool]){throw 'Missing CDEF layout'}
        foreach($n in 'dense_bytes','copied_bytes','columns_y','columns_uv','luma_trials','chroma_trials','blocks'){
            if(($m.$n -isnot [int] -and $m.$n -isnot [long]) -or $m.$n -lt 0){throw "Invalid CDEF $n"}
        }
        $dense=$m.dense_bytes
        if(!$m.blocks -or !$m.compute.calls -or $m.blocks%$m.compute.calls -or $dense -gt 124L*$m.blocks -or $dense -lt 4L*$m.blocks -or
           $dense -lt $m.copied_bytes -or ($dense-4L*$m.blocks)%40 -or
           $m.columns_y -gt 10 -or $m.columns_uv -gt 10 -or ($m.columns_uv -and !$m.columns_y) -or
           $m.luma_trials -gt 10L*$m.blocks -or $m.chroma_trials -gt 20L*$m.blocks -or $m.chroma_trials%2 -or
           ($Compact -and $m.copied_bytes -ne 4L*($m.blocks+$m.luma_trials+$m.chroma_trials)) -or
           (!$Compact -and ($dense -ne $m.copied_bytes -or $m.columns_y -notin 0,10 -or $m.columns_uv -notin 0,10))){
            throw 'Inconsistent CDEF score layout'
        }
        $perMap=[long]($m.blocks/$m.compute.calls)
        if(($dense-4L*$m.blocks)%(40L*$perMap) -or $m.luma_trials%$perMap -or
           $m.chroma_trials%(2L*$perMap) -or $dense -lt 4L*($m.blocks+$m.luma_trials+$m.chroma_trials)){
            throw 'Incomplete CDEF score plane'
        }
    }
    if($null -ne $m.staged -or $null -ne $m.upload_capacity -or $null -ne $m.uploads -or $null -ne $m.uploaded_bytes){
        if($m.staged -isnot [bool]){throw 'Missing transfer policy'}
        foreach($n in 'upload_capacity','uploads','uploaded_bytes'){
            if(($m.$n -isnot [int] -and $m.$n -isnot [long]) -or $m.$n -lt 0){throw "Invalid CDEF $n"}
        }
        if($Staged){
            if(($m.blocks -isnot [long] -and $m.blocks -isnot [int]) -or $m.blocks -lt 1 -or
               ($m.copied_bytes -isnot [long] -and $m.copied_bytes -isnot [int]) -or
               !$m.uploads -or $m.uploads -ne $m.compute.calls -or $m.blocks%$m.uploads -or
               $m.uploaded_bytes -lt 128L*$m.blocks -or $m.uploaded_bytes -gt 384L*$m.blocks -or
               $m.uploaded_bytes -gt [long]$m.upload_capacity*$m.uploads -or
               $m.uploaded_bytes%128 -or $m.upload_capacity%128){throw 'Incomplete CDEF transfer'}
            # At fixed geometry each map reads 1, 2 or 3 pairs of planes
            # in luma-sized units and produces 1, 11 or 31 words per block.
            $b=[long]($m.blocks/$m.uploads)
            $extra=$m.uploaded_bytes/(128L*$b)-$m.uploads
            $scores=($dense/(4L*$b)-$m.uploads)/10
            $uv=$scores-$extra
            $y=$extra-2*$uv
            if($m.uploaded_bytes%(128L*$b) -or $dense%(4L*$b) -or
               $scores -ne [long]$scores -or $uv -lt 0 -or $y -lt 0 -or $uv+$y -gt $m.uploads -or
               $m.upload_capacity -lt 128L*$b*(1+[int]($y+$uv -gt 0)+[int]($uv -gt 0))){
                throw 'Inconsistent CDEF plane counts'
            }
        }elseif($m.uploads -or $m.uploaded_bytes -or $m.upload_capacity){throw 'Unexpected CDEF transfer'}
    }
    # Profiles before 2.91 do not have these three counters.
    if(!$Expected -and $null -eq $m.staged -and $null -eq $m.fused_batch -and $null -eq $m.bands -and $null -eq $m.dispatches){return}
    foreach($n in 'fused_batch','bands','dispatches','submits','copies'){
        if(($m.$n -isnot [long] -and $m.$n -isnot [int]) -or $m.$n -lt 0){throw "Invalid CDEF $n"}
    }
    $calls=$m.compute.calls
    if(($calls -isnot [long] -and $calls -isnot [int]) -or $calls -lt 1 -or
       $m.fused_batch -ne $Expected -or $m.copies -ne $calls -or
       $m.bands -lt $m.submits -or $m.submits -lt $calls -or $m.bands % $calls -ne 0 -or
       $m.submits -ne $calls*[math]::Ceiling(($m.bands/$calls)/[math]::Max(1,$Expected)) -or
       $m.dispatches -lt $m.bands -or $m.dispatches -gt 3*$m.bands -or
       ($Expected -and $m.dispatches -ne $m.bands)){throw 'Inconsistent CDEF batch counters'}
}
# All frames in a timed comparison share one geometry. The largest input
# transfer is the first band of the map with the most source planes.
function Assert-Av2BandGeometry($Profile,[int]$Width,[int]$Height){
    $m=$Profile.cdef_gpu
    if(!$m.streamed){return}
    $w=8*[int][math]::Ceiling($Width/8)
    $h=8*[int][math]::Ceiling($Height/8)
    if($Width -le 0 -or $Height -le 0 -or $w -gt 8192 -or $h -gt 8192 -or
       !$m.fused_batch -or !$m.compute.calls -or $m.blocks -ne $m.compute.calls*($w/8)*($h/8)){
        throw 'Invalid CDEF transfer geometry'
    }
    $rows=if($m.band_rows){[math]::Min([int]($h/8),[int]($m.band_rows*$m.fused_batch))}else{[int]($h/8)}
    if($rows -lt 1){throw 'Invalid CDEF transfer height'}
    $b=[long]($w/8)*($h/8)
    $pairs=$m.uploaded_bytes/(128L*$b)-$m.compute.calls
    $scored=($m.dense_bytes/(4L*$b)-$m.compute.calls)/10
    $hasUV=$scored -gt $pairs
    $planes=1+[int]($pairs -gt 0)+[int]$hasUV
    $halo=if(8*$rows -lt $h){4*$w*(1+[int]$hasUV)}else{0}
    $peak=16*$w*$rows*$planes+$halo
    $unit=4*($w/8)*$rows
    if($m.peak_upload_bytes -ne $peak -or $m.peak_readback_bytes%$unit -or
       $m.peak_readback_bytes -lt $unit -or $m.peak_readback_bytes -gt (1+10*[int]($pairs -gt 0)+20*[int]$hasUV)*$unit){
        throw 'Incorrect CDEF transfer peak'
    }
    foreach($s in @($Profile.device_trace.recent)+@($Profile.device_trace.slowest_fence,$Profile.device_trace.longest_gap)){
        if(!$s.map){continue}
        $remaining=[int]($h/8)-$s.first_row
        $n=[math]::Min([int]$rows,[int]$remaining)
        if($remaining -le 0 -or $s.first_row%$rows -or $s.rows -ne $n -or $s.planes -notin 1,2,3){
            throw 'Out-of-range CDEF slice'
        }
        $delta=4*$w*(1+[int]($s.planes -eq 3))*([int]($remaining -gt $n)-[int]($s.first_row -ne 0))
        $step=4*($w/8)*$n
        if($s.upload_bytes -ne 16*$w*$n*$s.planes+$delta -or $s.readback_bytes%$step -or
           $s.readback_bytes -lt $step -or $s.readback_bytes -gt @(0,1,11,31)[$s.planes]*$step){
            throw 'Incorrect CDEF slice bytes'
        }
    }
}
function Assert-Av2Storage($Profile,[int]$Expected){
    $s=$Profile.storage
    if($Expected -notin 0,1 -or [int][bool]$s.mapped -ne $Expected){throw 'Storage policy mismatch'}
    if(!$Expected){return}
    if($s.failures -ne 0 -or $s.outstanding -ne 0 -or $s.chunks -lt 1 -or $s.chunks -gt 64 -or
       $s.allocations -lt $s.chunks -or $s.assigned -lt 131072 -or $s.reserved -gt 12GB -or
       $s.reserved -lt $s.assigned -or !$s.peak_working_set){throw 'Incomplete mapped picture storage'}
}
# Validate the strict one-suffix controls before scheduling even the CPU.
# Reuse this matcher in the post-encode digest check.
function Get-Av2RequiredPeer([string]$Mode){
    if($Mode -match '^(.+)-(?:scout[246]|ray[246]|root(?:[2468]|1[02468]|2[02468]|3[0246])|origin[12])$'){return "$($Matches[1])-margin7"}
    if($Mode -match '^(.+-stop(?:9|1[13]))-warp[1-4]$'){return "$($Matches[1])-warp0"}
    if($Mode -match '^(.+)-(?:(?:tx|dip)[2468]|(?:intra|fan|quota)[246]|(?:phase|margin)[2468]|rmv[1-4]|tip8x[12]|angle[24]|key[24]|stop(?:[2468]|1[024])|final[2468]|direct[12]|seed[246]|early[24]|contest(?:[2468]|10))$'){
        return $Matches[1]
    }
}
function Assert-Av2LoopInputs([string[]]$Modes,[string]$Layout,[string]$FrameStorage,[string]$Mapped){
    foreach($candidate in $Modes){
        $peer=Get-Av2RequiredPeer $candidate
        if($peer -and $peer -notin $Modes){throw "Add control $peer for $candidate"}
    }
    if($Layout -and $Layout -notmatch '^[012]\z'){throw 'Expected MI layout 0, 1 or 2'}
    if([int]$Layout -and ($FrameStorage -ne '1' -or $Mapped -ne '1')){
        throw 'MI layout requires mapped frame storage'
    }
}

function Assert-Av2WorkerStorage($Profile,[ValidateRange(0,1)][int]$Expected){
    $w=$Profile.worker_storage
    if(!$Expected){
        if($null -ne $w){throw 'Unrequested worker storage'}
        return
    }
    Assert-Av2FrameStorage $Profile 1
    $n=$Profile.pools.ready.count
    if(($n -isnot [long] -and $n -isnot [int]) -or $n -lt 1 -or $n -gt 4096){throw 'Invalid worker count'}
    $sum=0L
    foreach($field in 'rate_costs','mode_cache','macroblock','candidates'){
        $t=$w.$field
        foreach($k in 'calls','bytes'){
            if(($t.$k -isnot [long] -and $t.$k -isnot [int]) -or $t.$k -lt 1){
                throw "Missing worker table $field $k"
            }
        }
        if($t.calls -ne $n -or $t.bytes%$n){throw "Worker storage mismatch in $field"}
        $bytes=[long]($t.bytes/$n)
        if(($field -eq 'rate_costs' -and $bytes -ne 7509136) -or
           ($field -eq 'macroblock' -and $bytes -ne 2042912) -or
           ($field -eq 'candidates' -and $bytes%656) -or
           ($field -eq 'mode_cache' -and $bytes%16)){throw "Wrong size of $field"}
        $sum+=$t.bytes
    }
    $count=4L*$n
    foreach($field in 'motion','decision','vkcf_map','final_blocks'){
        $sum+=$Profile.frame_storage.$field.bytes
        $count+=$Profile.frame_storage.$field.calls
    }
    if($sum -gt $Profile.storage.assigned -or $count -gt $Profile.storage.allocations){throw 'Worker totals exceed arena'}
}

function Assert-Av2MiLayout($Profile,[ValidateRange(0,2)][int]$Expected){
    $m=$Profile.mi_layout
    if(!$Expected){
        if($null -ne $m){throw 'Unrequested mode information layout'}
        return
    }
    Assert-Av2FrameStorage $Profile 1
    foreach($n in 'mode','query_errors','misses','page_size','pages','resident'){
        if(($m.$n -isnot [int] -and $m.$n -isnot [long]) -or $m.$n -lt 0){throw "Invalid MI counter $n"}
    }
    if($m.mode -ne $Expected -or $m.page_size -ne 4096 -or $m.query_errors -or $m.misses -or
       $m.slots.Count -ne $Profile.pools.children.count){throw 'Incomplete MI layout'}
    $total=0L
    $valid=0L
    foreach($slot in $m.slots){
        foreach($n in 'stride','rows','bytes','pages','resident'){
            if(($slot.$n -isnot [int] -and $slot.$n -isnot [long]) -or $slot.$n -lt 0){throw "Invalid MI slot $n"}
        }
        if(!$slot.stride -or !$slot.rows -or $slot.stride%32 -or $slot.rows%32 -or
           $slot.bytes -ne 552L*$slot.stride*$slot.rows -or $slot.pages -ne [math]::Ceiling($slot.bytes/$m.page_size) -or
           $slot.resident -gt $slot.pages){throw 'Invalid MI extent'}
        $total+=$slot.pages
        $valid+=$slot.resident
    }
    if($total -ne $m.pages -or $valid -ne $m.resident -or $valid*$m.page_size -gt $Profile.storage.peak_working_set){
        throw 'Inconsistent MI residency'
    }
}

function Assert-Av2FrameStorage($Profile,[ValidateRange(0,1)][int]$Expected){
    $f=$Profile.frame_storage
    if(!$Expected){
        if($null -ne $f -or $Profile.storage.alignment -eq 4096){throw 'Unexpected compact frame storage'}
        return
    }
    Assert-Av2Storage $Profile 1
    $s=$Profile.storage
    if(!$f -or $null -eq $f.heap_fallback -or $f.heap_fallback -ne 0 -or
       $s.alignment -ne 4096 -or !$s.peak_commit -or !$Profile.pools.ready.resident){
        throw 'Incomplete frame storage measurement'
    }
    $bytes=0L
    $calls=0L
    foreach($field in 'motion','decision','vkcf_map','final_blocks','omitted_cdef'){
        $table=$f.$field
        foreach($k in 'calls','bytes'){
            if(($table.$k -isnot [int] -and $table.$k -isnot [long]) -or $table.$k -lt 0){
                throw "Invalid frame table $field $k"
            }
        }
        if([bool]$table.bytes -ne [bool]$table.calls -or (!$table.calls -and $field -ne 'motion')){
            throw "Missing frame table $field"
        }
        if($field -ne 'omitted_cdef'){
            $calls+=$table.calls
            $bytes+=$table.bytes
        }
    }
    $pictures=[long]$Profile.pools.children.count
    if(!$pictures -or $f.omitted_cdef.calls -ne $pictures -or $f.decision.calls -ne 5*$pictures -or
       $f.vkcf_map.calls -lt $Profile.pools.parents.count -or $bytes -gt $s.assigned -or
       $calls -gt $s.allocations){throw 'Frame storage does not match the SVT pools'}
}
function Assert-Av2Angle($Profile,[ValidateRange(0,4)][int]$Mode){
    $a=$Profile.angle_gpu
    if([int]$a.mode -ne $Mode){throw 'Angular mode mismatch'}
    if(!$Mode){return}
    $audit=$Mode%2 -eq 0
    if(!$Profile.contest_gpu.mode -or !$a.frames -or $a.frames -ne $Profile.open_me.frames -or
       !$a.quadrants -or $a.quadrants -ne 4*$Profile.contest_gpu.tiles -or $a.errors -ne 0 -or
       $a.checked -ne [int]$audit*$a.quadrants -or $a.layers.Count -ne 8){throw 'Missing angular evidence'}
    $total=0
    foreach($l in $a.layers){
        foreach($v in $l.blocks,$l.trials,$l.excluded,$l.rejected,$l.wins,$l.misses){
            if(($v -isnot [int] -and $v -isnot [long]) -or $v -lt 0){throw 'Invalid angular count'}
        }
        if($l.trials -lt $l.blocks -or $l.trials -gt 512L*$l.blocks -or $l.wins -gt $l.blocks -or
           $l.excluded -gt $l.trials -or $l.misses -gt $l.wins -or $l.misses+$l.rejected -gt $l.excluded -or
           $null -eq $l.excluded_worker_ms -or ![double]::IsFinite($l.excluded_worker_ms) -or $l.excluded_worker_ms -lt 0 -or
           (!$audit -and ($l.rejected -or $l.misses -or $l.excluded_worker_ms))){throw 'Inconsistent angular outcome'}
        $total+=$l.excluded
    }
    if(!$total){throw 'Unused angular shortcut'}
}
function Assert-Av2Final($Profile,[ValidateRange(0,8)][int]$Mode){
    $f=$Profile.final_gpu
    if(!$Mode){
        if($null -ne $f){throw 'Unexpected final refinement policy'}
        return
    }
    foreach($key in 'mode','frames','quadrants','checked','errors'){
        if(($f.$key -isnot [int] -and $f.$key -isnot [long]) -or $f.$key -lt 0){throw "Invalid final counter $key"}
    }
    if($f.mode -ne $Mode -or $Profile.stop_gpu.mode -ne 9 -or $Profile.key_angle_gpu.mode -ne 3 -or
       !$f.frames -or $f.frames -ne $Profile.stop_gpu.frames -or $f.errors -or
       !$f.quadrants -or $f.quadrants -ne $Profile.stop_gpu.quadrants -or
       $f.checked -ne [int]($Mode%2 -eq 0)*$f.quadrants -or $f.layers.Count -ne 8){
        throw 'Incomplete final refinement coverage'
    }
    $votes=0L
    foreach($l in $f.layers){
        $work=if($Mode -gt 4){'node_pixels'}else{'removed'}
        if(($Mode -gt 4 -and $null -ne $l.removed) -or ($Mode -le 4 -and $null -ne $l.node_pixels)){
            throw 'Wrong units for AV2 final policy'
        }
        foreach($key in 'eligible','votes',$work,'changed'){
            if(($l.$key -isnot [int] -and $l.$key -isnot [long]) -or $l.$key -lt 0){throw "Invalid final layer $key"}
        }
        $ms=$l.worker_ms
        if($ms -isnot [ValueType] -or $ms -is [bool] -or ![double]::IsFinite($ms) -or $ms -lt 0 -or
           $l.votes -gt $l.eligible -or
           ($Mode -le 4 -and ($l.removed -lt $l.votes -or $l.removed -gt 512L*$l.votes)) -or
           ($Mode -gt 4 -and ($l.node_pixels -lt 256L*$l.votes -or $l.node_pixels -gt 16384L*$l.votes -or $l.node_pixels%256)) -or
           $l.changed -gt $l.votes -or (!$l.votes -and $ms) -or ($Mode%2 -and ($ms -or $l.changed)) -or
           (!($Mode%2) -and $l.votes -and !$ms)){throw 'Invalid final refinement counts'}
        $votes+=$l.votes
    }
    if(!$votes){throw 'No final refinement opportunity'}
}
function Assert-Av2WarpCounts($r,[bool]$Audit,[switch]$Extra){
    foreach($key in 'queries','matches','rejected','pixels'){
        if(($r.$key -isnot [int] -and $r.$key -isnot [long]) -or $r.$key -lt 0){
            throw "Missing warp reuse counter $key"
        }
    }
    if(!$Extra){
        foreach($key in 'errors','checked'){
            if(($r.$key -isnot [int] -and $r.$key -isnot [long]) -or $r.$key -lt 0){
                throw "Missing warp verification counter $key"
            }
        }
        if($r.errors -or $r.checked -ne [int]$Audit*$r.matches){throw 'Warp variance divergence'}
    }
    if($r.matches -gt $r.queries -or $r.rejected -gt $r.matches -or
        $r.pixels -lt 16L*$r.rejected -or $r.pixels -gt 65536L*$r.rejected -or $r.pixels%16){
        throw 'Invalid warp reuse coverage'
    }
}
function Get-Av2BranchMode([string]$Mode){
    $filter=0
    if($Mode -match '^(dual-flujo-.+-root(?:[13579]|[12][13579]|3[135]))-tf([1234])$'){
        $filter=[int]$Matches[2]
        $Mode=$Matches[1]
    }
    if($Mode -match '-tf'){throw "Invalid temporal selector $Mode"}
    $r=@{base=$Mode;filter=$filter;intra=0;fan=0;quota=0;phase=0;margin=0;scout=0;origin=0;ray=0;root=0}
    if($Mode -match '^(.+-rank17-contest5-angle1-key3-stop13-warp0)-(intra|fan|quota|margin|phase|scout|origin|ray|root)([1-9]|1[0-9]|2[0-9]|3[0-6])$'){
        $maxMode=if($Matches[2] -eq 'root'){36}elseif($Matches[2] -in 'phase','margin'){8}else{6}
        if([int]$Matches[3] -gt $maxMode){throw "Invalid branch selector $Mode"}
        $r.base=$Matches[1]
        $r[$Matches[2]]=[int]$Matches[3]
        if($r.origin -gt 2){throw "Invalid origin mode $Mode"}
        if($r.scout -or $r.origin -or $r.ray -or $r.root){$r.margin=7}
    }
    if($r.base -match '-(?:intra|fan|quota|margin|phase|scout|origin|ray|root)\d+(?:-|$)'){throw "Invalid or combined partition selectors $Mode"}
    $r
}
function Assert-Av2Phase($Profile,[ValidateRange(0,8)][int]$Mode){
    $v=$Profile.phase_gpu
    if(!$Mode){
        if($null -ne $v){throw 'Unexpected phase search'}
        return
    }
    if($Profile.mode -ne 71 -or $Profile.stop_gpu.mode -ne 13 -or $Profile.stop_gpu.cache_override -ne 0 -or
       $Profile.key_angle_gpu.mode -ne 3 -or $Profile.angle_gpu.mode -ne 1 -or $Profile.intra_gate -or
       $Profile.fan_gpu -or $Profile.split_quota -or $v.mode -isnot [int] -and $v.mode -isnot [long] -or
       $v.mode -ne $Mode -or !$Profile.open_me.anchors -or $Profile.open_me.anchor_errors -ne 0 -or
       $Profile.open_me.probe_costs -ne 9L*$Profile.open_me.anchors){throw 'Missing Vulkan phase map'}
    if($Mode -ge 7){
        $g=$v.response
        foreach($field in 'frames','tiles','errors','checked'){
            $n=$g.$field
            if(($n -isnot [int] -and $n -isnot [long]) -or $n -lt 0){throw "Invalid response $field"}
        }
        if(!$g.frames -or !$g.tiles -or $g.frames -ne $Profile.open_me.frames -or $g.tiles -ne $Profile.contest_gpu.tiles -or
           $g.errors -or $g.checked -gt $g.tiles -or ($Mode -eq 8 -and $g.checked -lt $g.frames) -or
           ($Mode -eq 7 -and $g.checked)){throw 'Unverified response map'}
    }elseif($v.response){throw 'Unexpected response map'}
    $used=0L
    foreach($kind in 'me','pme'){
        $b=$v.$kind
        foreach($k in 'calls','pixels','votes','covered_pixels','neighbors','improved','matched'){
            $n=$b.$k
            if(($n -isnot [int] -and $n -isnot [long]) -or $n -lt 0){throw "Invalid phase $kind/$k"}
        }
        $miss=$b.calls-$b.votes
        $uncovered=$b.pixels-$b.covered_pixels
        if(($Mode -ge 7 -and $b.neighbors) -or $miss -lt 0 -or $b.neighbors -gt $b.votes -or $b.improved -gt $b.neighbors -or
           $b.matched -gt $b.votes -or ($Mode%2 -and $b.matched) -or
           $uncovered -lt 1025L*$miss -or $uncovered -gt 65536L*$miss -or
           $b.covered_pixels -lt 1025L*$b.votes -or $b.covered_pixels -gt 65536L*$b.votes){
            throw "Inconsistent phase work $kind"
        }
        $used+=$b.votes
    }
    if(!$used){throw 'No GPU phase consumed'}
}
function Assert-Av2Ray($Profile,[ValidateRange(0,6)][int]$Mode){
    $v=$Profile.ray_gpu
    if(!$Mode){
        if($null -ne $v){throw 'Unexpected ray search'}
        return
    }
    foreach($key in 'mode','frames','quadrants','checked','errors','blocks','trials','excluded','rejected','misses'){
        $n=$v.$key
        if(($n -isnot [int] -and $n -isnot [long]) -or $n -lt 0){throw "Invalid ray field $key"}
    }
    $a=$Profile.angle_gpu.layers[0]
    $f=$Profile.fan_gpu
    $audit=$Mode%2 -eq 0
    if($Profile.mode -ne 71 -or $Profile.margin_gpu.mode -ne 7 -or $Profile.scout_gpu -or $Profile.origin_gpu -or
       $Profile.tip_moments.mode -ne 1 -or $f.mode -ne 5 -or $v.mode -ne $Mode -or
       !$v.frames -or $v.frames -ne $f.frames -or !$v.quadrants -or $v.quadrants -gt $f.quadrants -or
       $v.quadrants%$v.frames -or $v.errors -or $v.checked -ne [int]$audit*$v.quadrants -or
       !$v.blocks -or $v.blocks -gt $a.blocks -or $v.trials -lt $v.blocks -or
       $v.trials -gt ($a.trials-$a.excluded-$f.excluded) -or !$v.excluded -or $v.excluded -gt $v.trials -or
       $v.rejected -gt $v.excluded -or $v.misses -gt $a.wins -or $v.misses -gt $v.excluded -or $v.misses -gt $v.blocks -or
       ($v.worker_ms -isnot [double] -and $v.worker_ms -isnot [long] -and $v.worker_ms -isnot [int]) -or
       ![double]::IsFinite($v.worker_ms) -or $v.worker_ms -lt 0 -or
       (!$audit -and ($v.rejected -or $v.misses -or $v.worker_ms))){throw 'Inconsistent ray coverage'}
}
function Assert-Av2Origin($Profile,[ValidateRange(0,2)][int]$Mode){
    $v=$Profile.origin_gpu
    if(!$Mode){
        if($null -ne $v){throw 'Unexpected TIP center reuse'}
        return
    }
    foreach($key in 'mode','hits','pixels','large','checked','errors','skipped_pixels'){
        $n=$v.$key
        if(($n -isnot [int] -and $n -isnot [long]) -or $n -lt 0){throw "Invalid center field $key"}
    }
    if($Profile.mode -ne 71 -or $Profile.margin_gpu.mode -ne 7 -or $Profile.scout_gpu -or
       $Profile.tip_moments.mode -ne 1 -or !$Profile.tip_moments.frames -or
       $Mode -ne $v.mode -or $v.errors -or !$v.hits -or $v.large -gt $v.hits -or
       $v.pixels%64 -or $v.pixels -lt 64L*($v.hits-$v.large)+4096L*$v.large -or
       $v.pixels -gt 2048L*($v.hits-$v.large)+65536L*$v.large -or
       $v.checked -ne [int]($Mode -eq 2)*$v.hits -or
       $v.skipped_pixels -ne [int]($Mode -eq 1)*$v.pixels){throw 'Inconsistent TIP center reuse'}
}
function Assert-Av2Scout($Profile,[ValidateRange(0,6)][int]$Mode){
    $s=$Profile.scout_gpu
    if(!$Mode){
        if($null -ne $s){throw 'Unexpected reference refinement map'}
        return
    }
    foreach($key in 'mode','frames','tiles','checked','errors'){
        $v=$s.$key
        if(($v -isnot [int] -and $v -isnot [long]) -or $v -lt 0){throw "Invalid scout field $key"}
    }
    $audit=$Mode%2 -eq 0
    if($Profile.margin_gpu.mode -ne 7 -or $Profile.fan_gpu.mode -ne 5 -or $s.mode -ne $Mode -or
       !$s.frames -or !$s.tiles -or $s.frames+$Profile.fan_gpu.frames -ne $Profile.margin_gpu.frames -or
       4L*$s.tiles+$Profile.fan_gpu.quadrants -ne $Profile.margin_gpu.quadrants -or
       $s.checked -ne [int]$audit*$s.tiles -or $s.errors -or $s.layers.Count -ne 8){throw 'Scout coverage'}
    $cuts=0L
    $width=[int][Math]::Floor(($Mode-1)/2)
    for($l=0;$l -lt 8;$l++){
        if($s.layers[$l].Count -ne 7){throw 'Scout bins'}
        for($g=0;$g -le 6;$g++){
            $b=$s.layers[$l][$g]
            foreach($key in 'calls','selected','integer','fractional','changed','winners','changed_winners'){
                $n=$b.$key
                if(($n -isnot [int] -and $n -isnot [long]) -or $n -lt 0){throw "Invalid scout counter $key"}
            }
            $eligible=if($g -gt 3){$g -ge 6-$width -and $l -ge 3-$width}else{$g -ge 3-$width}
            if(((!$l -or !$g) -and $b.calls) -or $b.selected -gt $b.calls -or
               (!$eligible -and $b.selected) -or ($eligible -and ($width -or $g -gt 3) -and $b.selected -ne $b.calls) -or
               $b.integer -gt $b.selected -or $b.fractional -gt $b.selected -or
               $b.changed -gt $b.selected -or $b.winners -gt $b.selected -or
               $b.changed_winners -gt [Math]::Min([long]$b.changed,[long]$b.winners) -or
               $b.changed+$b.winners-$b.changed_winners -gt $b.selected -or
               $b.worker_ms -isnot [ValueType] -or $b.worker_ms -is [bool] -or ![double]::IsFinite($b.worker_ms) -or
               $b.worker_ms -lt 0 -or ((!$audit -or !$b.selected) -and $b.worker_ms)){throw "Scout outcomes $l/$g"}
            $cuts+=$b.integer+$b.fractional
        }
    }
    if(!$cuts){throw 'No refinements selected'}
}
function Assert-Av2Margin($Profile,[ValidateRange(0,8)][int]$Mode){
    $m=$Profile.margin_gpu
    if(!$Mode){
        if($null -ne $m){throw 'Unexpected margin profile'}
        return
    }
    $audit=$Mode%2 -eq 0
    foreach($k in 'mode','frames','quadrants','errors','checked'){
        $n=$m.$k
        if(($n -isnot [int] -and $n -isnot [long]) -or $n -lt 0){throw "Invalid margin $k"}
    }
    if($m.mode -ne $Mode -or $Profile.mode -ne 71 -or $Profile.stop_gpu.mode -ne 13 -or
       $Profile.stop_gpu.cache_override -ne 0 -or $Profile.key_angle_gpu.mode -ne 3 -or
       $Profile.angle_gpu.mode -ne 1 -or $Profile.contest_gpu.mode -ne 5 -or
       $Profile.phase_gpu -or $Profile.intra_gate -or $Profile.split_quota -or
       ($Mode -lt 7 -and $Profile.fan_gpu) -or ($Mode -ge 7 -and $Profile.fan_gpu.mode -ne ($Mode-2)) -or
       !$m.frames -or !$m.quadrants -or $m.frames -ne $Profile.open_me.frames -or
       $m.quadrants -ne 4L*$Profile.contest_gpu.tiles -or $m.errors -or
       $m.checked -ne [int]$audit*$m.quadrants -or $m.layers.Count -ne 8){throw 'Invalid spatial margin coverage'}
    $used=0L
    for($l=0;$l -lt 8;$l++){
        $layer=$m.layers[$l]
        if($layer.Count -ne 7){throw 'Incomplete spatial grades'}
        for($k=0;$k -lt 7;$k++){
            $b=$layer[$k]
            $reverse=$k -ge 4
            if($Mode -ge 7){
                $threshold=if(!$reverse){2}elseif($l -le 2){4}elseif($l -eq 3){5}else{6}
                $target=$k -ge $threshold
            }else{$target=$k -ge (3+3*[int]$reverse-[Math]::Floor(($Mode-1)/2))}
            $allowed=if($reverse){$b.blocks}else{0}
            if($l -lt 5 -and $k -and !$reverse -and $b.blocks){throw 'Excluded intra in a protected layer'}
            foreach($key in 'blocks','candidates','intra_winners'){
                $v=$b.$key
                if(($v -isnot [int] -and $v -isnot [long]) -or $v -lt 0){throw "Invalid margin data $key"}
            }
            $time=$b.worker_ms
            if($time -isnot [ValueType] -or $time -is [bool] -or ![double]::IsFinite($time) -or $time -lt 0 -or
               $b.intra_winners -gt $b.blocks -or (!$b.candidates -and $time) -or
               (!$target -and $b.candidates) -or ($target -and $b.candidates -lt $b.blocks) -or
               (!$b.blocks -and $b.candidates) -or (!$audit -and $target -and ($time -or $b.intra_winners -ne $allowed))){
                throw "Invalid spatial margin outcomes $k"
            }
            $used+=$b.candidates
        }
    }
    if(!$used){throw 'No intra classes selected'}
}

function Assert-Av2Quota($Profile,[ValidateRange(0,6)][int]$Mode){
    $q=$Profile.split_quota
    if(!$Mode){
        if($null -ne $q){throw 'Unexpected split quota'}
        return
    }
    $audit=$Mode%2 -eq 0
    foreach($field in 'mode','frames','tiles','checked','errors'){
        $n=$q.$field
        if(($n -isnot [int] -and $n -isnot [long]) -or $n -lt 0){throw "Invalid split field $field"}
    }
    if($Profile.mode -ne 71 -or $Profile.stop_gpu.mode -ne 13 -or $Profile.stop_gpu.cache_override -ne 0 -or
       $Profile.key_angle_gpu.mode -ne 3 -or $Profile.angle_gpu.mode -ne 1 -or $Profile.intra_gate -or $Profile.fan_gpu -or
       $q.mode -ne $Mode -or !$q.frames -or $q.frames -ne $Profile.open_me.frames -or !$q.tiles -or
       $q.tiles -ne $Profile.contest_gpu.tiles -or $q.errors -or $q.checked -ne [int]$audit*$q.tiles -or
       $q.shapes.Count -ne 3){throw 'Invalid quota coverage'}
    $used=0L
    for($i=0;$i -lt 3;$i++){
        $s=$q.shapes[$i]
        if($s.after.Count -ne 3){throw 'Incomplete split timing'}
        foreach($n in @($s.considered,$s.votes,$s.remaining_pixels,$s.better,$s.winners)+@($s.after)){
            if(($n -isnot [int] -and $n -isnot [long]) -or $n -lt 0){throw 'Invalid split counter'}
        }
        if($s.votes -gt $s.considered -or $s.better -gt $s.votes -or $s.winners -gt $s.better -or
           $s.remaining_pixels -lt 64L*$s.votes -or $s.remaining_pixels -gt 12288L*$s.votes -or
           ($s.after|Measure-Object -Sum).Sum -ne $s.votes -or ($i -lt 2 -and ($s.after[1] -or $s.after[2])) -or
           $null -eq $s.inclusive_worker_ms -or $s.inclusive_worker_ms -lt 0 -or ![double]::IsFinite($s.inclusive_worker_ms) -or
           (!$audit -and ($s.better -or $s.inclusive_worker_ms)) -or (!$s.votes -and $s.inclusive_worker_ms)){
            throw "Inconsistent split outcomes $i"
        }
        $used+=$s.votes
    }
    if(!$used){throw 'No splits reached the proposed cutoff'}
}

function Assert-Av2Fan($Profile,[ValidateRange(0,6)][int]$Mode){
    if(!$Mode -and $Profile.margin_gpu.mode -in 7,8){$Mode=$Profile.margin_gpu.mode-2}
    $f=$Profile.fan_gpu
    if(!$Mode){
        if($null -ne $f){throw 'Unexpected base angular map'}
        return
    }
    foreach($field in 'mode','frames','quadrants','checked','errors','blocks','trials','excluded','rejected','misses'){
        $n=$f.$field
        if(($n -isnot [int] -and $n -isnot [long]) -or $n -lt 0){throw "Invalid base angular field $field"}
    }
    $a=$Profile.angle_gpu
    $l=$a.layers[0]
    $audit=$Mode%2 -eq 0
    if($Profile.mode -ne 71 -or $Profile.stop_gpu.mode -ne 13 -or $Profile.stop_gpu.cache_override -ne 0 -or
       $Profile.key_angle_gpu.mode -ne 3 -or $a.mode -ne 1 -or $Profile.intra_gate -or
       $f.mode -ne $Mode -or !$f.frames -or $f.frames -gt $a.frames -or !$f.quadrants -or
       $f.quadrants*$a.frames -ne $a.quadrants*$f.frames -or $f.errors -or
       $f.checked -ne [int]$audit*$f.quadrants -or !$f.blocks -or $f.blocks -gt $l.blocks -or
       $f.trials -lt $f.blocks -or $f.trials -gt ($l.trials-$l.excluded) -or
       !$f.excluded -or $f.excluded -gt $f.trials -or $f.rejected -gt $f.excluded -or
       $f.misses -gt $l.wins -or $f.misses -gt $f.excluded -or $f.misses -gt $f.blocks -or
       $null -eq $f.worker_ms -or $f.worker_ms -lt 0 -or ![double]::IsFinite($f.worker_ms) -or
       (!$audit -and ($f.misses -or $f.rejected -or $f.worker_ms))){throw 'Invalid base angular coverage'}
}

function Assert-Av2IntraGate($Profile,[ValidateRange(0,6)][int]$Mode){
    $g=$Profile.intra_gate
    if(!$Mode){
        if($null -ne $g){throw 'Unexpected intra gate'}
        return
    }
    $audit=$Mode%2 -eq 0
    foreach($field in 'mode','frames','tiles','checked','errors'){
        if("$($g.$field)" -notmatch '^\d+$'){throw 'Missing or invalid intra gate counter'}
    }
    if($Profile.mode -ne 71 -or $Profile.stop_gpu.mode -ne 13 -or
       $null -eq $Profile.stop_gpu.cache_override -or $Profile.stop_gpu.cache_override -ne 0 -or
       $g.mode -ne $Mode -or $g.frames -le 0 -or $g.frames -ne $Profile.tip_moments.frames -or
       $g.tiles -le 0 -or $g.tiles -ne $Profile.tip_moments.tiles -or $g.tiles -ne $Profile.tip_gpu.blocks -or
       $g.checked -ne [int]$audit*$g.tiles -or $g.errors -ne 0 -or
       $g.grades.Count -ne 4 -or $g.bins.Count -ne 3){throw 'Invalid intra gate coverage'}
    $sum=0L
    foreach($n in $g.grades){
        if("$n" -notmatch '^\d+$'){throw 'Invalid intra grade'}
        $sum+=[long]$n
    }
    if($sum -ne $g.tiles){throw 'Inconsistent intra grades'}
    $minimum=if($Mode -le 2){3}elseif($Mode -le 4){2}else{1}
    for($i=0;$i -lt 3;$i++){
        $b=$g.bins[$i]
        foreach($k in 'blocks','candidates','intra_winners'){
            if("$($b.$k)" -notmatch '^\d+$'){throw 'Invalid intra counter'}
        }
        if($b.candidates -lt $b.blocks -or $b.intra_winners -gt $b.blocks -or
           $null -eq $b.worker_ms -or $b.worker_ms -lt 0 -or ![double]::IsFinite([double]$b.worker_ms) -or
           (!$b.blocks -and ($b.candidates -or $b.worker_ms)) -or
           (!$audit -and ($b.intra_winners -or $b.worker_ms)) -or
           ($i+1 -lt $minimum -and $b.blocks)){throw 'Invalid intra gate decisions'}
    }
}

function Assert-Av2WarpCache($s,[int]$Mode,[ValidateRange(-1,4)][int]$Cache){
    $policy=0
    if($Cache -ge 0){
        if($Mode -notin 9,11,13 -or ($s.cache_override -isnot [int] -and $s.cache_override -isnot [long]) -or
            $s.cache_override -ne $Cache){throw 'Bad warp cache selection'}
        $policy=$Cache
    }elseif($null -ne $s.cache_override){throw 'Unlabelled warp cache'}
    elseif($Mode -ge 11){$policy=2-$Mode%2}
    if($policy){
        Assert-Av2WarpCounts $s.reuse ($policy%2 -eq 0)
        if($policy -ge 3){
            Assert-Av2WarpCounts $s.extra $false -Extra
            $delta=@{}
            foreach($key in 'queries','matches','rejected','pixels'){
                $delta[$key]=[long]$s.reuse.$key-$s.extra.$key
            }
            Assert-Av2WarpCounts $delta $false -Extra
        }elseif($null -ne $s.extra){throw 'Unexpected extra warp families'}
    }elseif($null -ne $s.reuse -or $null -ne $s.extra){throw 'Unexpected warp reuse'}
}
function Assert-Av2Stop($Profile,[ValidateRange(0,14)][int]$Mode,[ValidateRange(-1,4)][int]$Cache=-1){
    Assert-Av2WarpCache $Profile.stop_gpu $Mode $Cache
    $s=$Profile.stop_gpu
    if(!$Mode){
        if($null -ne $s){throw 'Unexpected shortlist stop profile'}
        return
    }
    foreach($n in 'mode','frames','quadrants','errors','checked'){
        if(($s.$n -isnot [int] -and $s.$n -isnot [long]) -or $s.$n -lt 0){throw "Invalid stop counter $n"}
    }
    if($s.mode -ne $Mode -or $Profile.rank_gpu.mode -ne 17 -or $Profile.tx_gpu.mode -or $Profile.early_gpu -or
       $Profile.contest_gpu.mode -ne 5 -or !$s.frames -or $s.frames -ne $Profile.open_me.frames -or
       $s.frames -ne $Profile.contest_gpu.frames -or !$s.quadrants -or $s.quadrants -ne 4*$Profile.contest_gpu.tiles -or
       $s.quadrants -ne 4*$Profile.rank_gpu.tiles -or $s.errors -or
       $s.checked -ne [int]($Mode%2 -eq 0)*$s.quadrants -or $s.classes.Count -ne 3){
        throw 'Incomplete stop coverage'
    }
    $total=0
    foreach($l in $s.classes){
        foreach($n in 'blocks','trials','excluded','rejected','better','missed'){
            if(($l.$n -isnot [long] -and $l.$n -isnot [int]) -or $l.$n -lt 0){throw "Invalid stop count $n"}
        }
        $ms=$l.excluded_worker_ms
        if($ms -isnot [ValueType] -or $ms -is [bool] -or ![double]::IsFinite($ms) -or $ms -lt 0 -or
           $l.blocks -gt $l.trials -or $l.trials -gt 512L*$l.blocks -or $l.excluded -gt $l.trials -or
           $l.rejected+$l.better -gt $l.excluded -or $l.missed -gt $l.blocks -or
           $l.missed+$l.rejected -gt $l.excluded -or (!$l.excluded -and $ms) -or
           ($Mode%2 -and ($ms -or $l.rejected -or $l.better -or $l.missed))){throw 'Invalid stop outcome'}
        $total+=$l.excluded
    }
    if($Mode -ge 5 -and ($s.classes[0].trials -or $Profile.seed_gpu)){
        throw 'Affine policy mixed with intra or seed'
    }

    if(!$total){throw 'No shortlist stop opportunities'}
}
function Assert-Av2Direct($Profile,[ValidateRange(0,2)][int]$Mode,[switch]$ExpectFallback){
    $pool=$Profile.dlf_pool
    if($Mode -eq 2){
        foreach($key in 'created','reused','allocated_bytes','reused_bytes'){
            $v=$pool.$key
            if(($v -isnot [int] -and $v -isnot [long]) -or $v -le 0){throw "Invalid DLF pool $key"}
        }
        $planes=$Profile.planes_saved.dlf
        if($pool.created+$pool.reused -ne $planes.pairs -or
           $pool.allocated_bytes+$pool.reused_bytes -ne $planes.allocation_bytes/2 -or
           $pool.allocated_bytes%2 -or $pool.reused_bytes%2){
            throw 'Inconsistent DLF backup buffer accounting'
        }
    }elseif($null -ne $pool){throw 'Unexpected DLF pool'}
    $view=$Profile.cdef_view
    if(!$Mode){
        if($null -ne $view){throw 'Unexpected CDEF view'}
        return
    }
    $calls=[long]$Profile.cdef_gpu.compute.calls
    $blocks=[long]$Profile.cdef_gpu.blocks
    if(!$calls -or !$blocks -or $blocks%$calls -or !$view -or !$Profile.cdef_gpu.streamed){
        throw 'Missing fixed-resolution CDEF stream'
    }
    foreach($key in 'frames','fallback','applied','host_copy_bytes_saved'){
        if($null -eq $view.$key -or [long]$view.$key -lt 0){throw "Invalid CDEF view field $key"}
    }
    if($ExpectFallback){
        if(!$view.fallback -or $view.fallback -gt $calls -or $view.frames -or $view.applied -or $view.host_copy_bytes_saved){
            throw 'Expected CDEF fallback only'
        }
        return
    }
    if(!$view.frames -or $view.frames+$view.fallback -gt $calls -or $view.applied -gt $view.frames -or
       [long]$view.host_copy_bytes_saved -ne (2*[long]$view.frames+$view.applied)*3*64*($blocks/$calls)){
        throw 'Inconsistent CDEF host copy accounting'
    }
}

function Assert-Av2TemporalProfile($Profile,[ValidateRange(0,4)][int]$Mode,[switch]$Live){
    $f=$Profile.tf_gpu
    if([int]$f.profile -ne $Mode -or [bool]$f.verify_live -ne [bool]$Live -or $f.differences){
        throw 'Unexpected temporal filtering policy'
    }
    if(!$Mode -and !$Live){return}
    foreach($key in 'calls','profile','checked','pixels','references','differences','chroma_frames'){
        if(($f.$key -isnot [long] -and $f.$key -isnot [int]) -or $f.$key -lt 0){throw "Invalid temporal counter $key"}
    }
    if($Profile.mode -ne 71 -or !$f.calls -or !$f.pixels -or $f.references -lt $f.calls -or
       $f.references -gt 4*$f.calls -or $f.chroma_frames -gt $f.calls -or
       $f.verify_live -isnot [bool] -or [bool]$f.checked -ne [bool]$Live){
        throw 'Incomplete temporal filtering coverage'
    }
}
function Assert-Av2TipPack($Profile,[switch]$Audit){
    $a=$Profile.tip_pack
    if(!$a){if($Audit){throw 'Missing TIP reduction audit'};return}
    foreach($key in 'mode','frames','cells','groups','checked','errors'){
        $v=$a.$key
        if(($v -isnot [int] -and $v -isnot [long]) -or $v -lt 0){throw "Invalid TIP reduction counter $key"}
    }
    if($a.mode -ne (1+[int][bool]$Audit) -or $a.errors -or $a.checked -ne ([int][bool]$Audit*$a.cells)){
        throw 'Invalid TIP reduction mode or comparison'
    }
    if(!$a.frames){
        if($Audit -or $a.cells -or $a.groups){throw 'Empty TIP reduction'}
        return
    }
    $r=$Profile.recon_gpu
    $t=$Profile.tip_gpu
    if($r.mode -notin 1,3,5,7 -or $t.mode -notin 1,3 -or $Profile.intra_gate -or
       $a.frames -ne $r.frames -or $a.frames -ne $t.compute.calls -or
       $a.cells -le 0 -or $a.cells%$a.frames -or 4L*$a.cells -ne $t.blocks -or
       $a.groups -ne $a.frames*[math]::Ceiling($a.cells/$a.frames/128)){
        throw 'Inconsistent TIP coverage'
    }
}
function Assert-Av2LayerBudget($Profile,[int]$Mode){
    $votes=$Profile.reference_votes
    if($Mode -lt 13 -and $votes){throw 'Unexpected reference votes'}
    $b=$Profile.budget_gpu
    $t=$Profile.rate_trace
    if($Mode -lt 7){
        if($t.allocation){throw 'Unexpected adaptive picture budgets'}
        return
    }
    if($Mode -notin 7,8,9,11,13,14,15,17,19,21,23,25,27,29 -or $b.mode -ne $Mode -or !$b.maps -or $b.maps -ne $b.checked -or
       $b.maps -ne $Profile.open_me.frames -or $b.differences -or !$b.changed -or !$b.eligible){
        throw 'Incomplete picture budget map'
    }
    if(!$t -or $t.invalid -or $t.truncated -or $t.count -ne $t.pictures.Count -or $t.allocation.Count -ne $b.maps){
        throw 'Incomplete picture budget trace'
    }
    $pictures=@{}
    foreach($item in $t.pictures){
        $id=[string]$item.poc
        if($pictures.ContainsKey($id)){throw 'Duplicate coded picture'}
        $pictures[$id]=$item
    }
    if($Mode -ge 13){
        foreach($key in 'frames','cells','boost','checked'){
            if(($votes.$key -isnot [long] -and $votes.$key -isnot [int]) -or $votes.$key -lt 0){
                throw 'Malformed reference statistics'
            }
        }
        if($votes.frames -ne $b.maps -or !$votes.cells -or $votes.cells -ne $Profile.local_gpu.inter -or
           $votes.checked -ne 7L*$b.maps*[int]($Mode -eq 14)){throw 'Inconsistent vote coverage'}
    }
    $totalBoost=$usage=$eligible=$changed=$sum=0
    foreach($a in $t.allocation){
        foreach($key in 'poc','word','layer','reference','room','delta'){
            if(($a.$key -isnot [long] -and $a.$key -isnot [int]) -or $a.$key -lt 0){throw 'Malformed picture budget'}
        }
        $id=[string]$a.poc
        $item=$pictures[$id]
        if(!$item -or $a.layer -gt 7 -or $a.reference -gt 1 -or $a.reference -ne $item.reference -or
           $a.layer -ne $item.layer -or !$a.room -or $a.room -gt 1024 -or $a.word -gt 0xffffffffL -or
           ($a.word -shr 26) -ne 42){throw 'Inconsistent picture budget'}
        $pictures.Remove($id)
        $confidence=($a.word -shr 12) -band 127
        $busy=($a.word -shr 19) -band 127
        if($busy -gt 100 -or $confidence -gt 100){throw 'Invalid motion statistics'}
        $tier=[int]($confidence -ge 25)+[int]($confidence -ge 50)+[int]($confidence -ge 77)
        if($Mode -in 8,14){$q=@(0,[Math]::Max(0,$tier-1),$tier,(2*$tier))}
        else{
            $pressure=if($Mode -eq 11){2*$tier}else{[Math]::Min(7,[int]((($busy+1) -shr 1)+[Math]::Floor((100-$confidence)/14)))}
            $mid=[Math]::Min(7,$pressure+1+[int]($Mode -in 9,13,15,17,19,21,23,25,27,29))
            $q=@((($pressure -shr 1)+2*[int]($Mode -in 9,13,15,17,19,21,23,25,27,29)),$mid,[Math]::Min(7,$mid+1),(2+($pressure -shr 1)))
        }
        if($Mode -in 21,23,25,27,29){
            if($pressure -lt 3){$q[3]=[int]($Mode -eq 21)}
            else{$q=@(($q[0]+2),7,7,($q[3]+2))}
            if($Mode -ge 25){
                if(!$pressure){$q[1]=4-[int]($Mode -eq 25)}
                elseif($pressure -le 2){$q[3]=2}
                elseif($Mode -eq 29){$q[3]-=2}
            }
        }
        foreach($i in 0..3){if((($a.word -shr (3*$i)) -band 7) -ne $q[$i]){throw 'Wrong Vulkan layer offset'}}
        $delta=0
        if($a.layer -and ($Mode -notin 8,14 -or $a.layer -ge 3)){
            $eligible++
            $k=if(!$a.reference){3}elseif($a.layer -lt 3){0}elseif($a.layer -eq 3){1}else{2}
            $delta=[Math]::Min([long]$a.room,[long]$q[$k])
        }
        if($a.delta -ne $delta){throw 'Incorrect layer rate adjustment'}
        if($Mode -ge 13){
            foreach($key in 'demand','boost','headroom'){
                if(($a.$key -isnot [long] -and $a.$key -isnot [int]) -or $a.$key -lt 0){
                    throw 'Malformed reference adjustment'
                }
            }
            if($a.headroom -gt 1024 -or $a.demand -gt 256L*$b.maps -or (!$a.reference -and $a.demand)){
                throw 'Invalid reference extent'
            }
            $rank=[int]($a.demand -ge 128)+[int]($a.demand -ge 384)+[int]($a.demand -ge 1024)
            $boost=switch($Mode){
                13 {2*$rank}
                14 {0}
                15 {3*$rank}
                17 {3*$rank+[int]($a.demand -ge 64)}
                19 {if($pressure -le 2){3*$rank}else{0}}
                21 {if($pressure -le 2){3*$rank+[int]($a.demand -ge 64)}else{0}}
                23 {if($pressure -le 2){3*$rank+3*[int]($a.demand -ge 64)}else{0}}
                {$_ -in 25,27,29} {
                    if(!$pressure){3*$rank+3*[int]($a.demand -ge 64)}
                    elseif($pressure -le 2){(1+[int]($Mode -eq 25))*$rank}
                    else{0}
                }
            }
            if(!$a.layer -and $Mode -ne 17){$boost=$boost -shr 1}
            $boost=[Math]::Min([long]$boost,[long]$a.headroom+$delta)
            if($a.boost -ne $boost){throw 'Reference adjustment mismatch'}
            $totalBoost+=$boost
            $usage+=$a.demand
        }elseif($a.demand -or $a.boost){throw 'Unexpected reference adjustment'}
        if($delta){$changed++;$sum+=$delta}
    }
    if($Mode -ge 13 -and (!$usage -or $totalBoost -ne $votes.boost -or
       ($Mode -ne 14 -and !$totalBoost))){throw 'Inconsistent reference totals'}
    if($sum -ne $b.qindex_delta -or $eligible -ne $b.eligible -or $changed -ne $b.changed){
        throw 'Inconsistent budget totals'
    }
}
function Assert-Av2Seed($Profile,[ValidateRange(0,36)][int]$Mode,[switch]$Spatial){
    if(!$Spatial -and $Mode -gt 6){throw 'Invalid seed policy'}
    $s=if($Spatial){$Profile.root_gpu}else{$Profile.seed_gpu}
    if($Spatial -and $Mode -and ($Profile.stop_gpu.mode -ne 13 -or $Profile.margin_gpu.mode -ne 7 -or
       $Profile.fan_gpu.mode -ne 5 -or $Profile.seed_gpu -or $Profile.origin_gpu -or $Profile.ray_gpu -or
       $Profile.scout_gpu -or !$s.layers[0].tried)){throw 'Missing spatial PD0 coverage'}
    if(!$Mode){
        if($null -ne $s){throw 'Unexpected partition tree profile'}
        return
    }
    foreach($n in 'mode','frames','roots','errors','checked'){
        if(($s.$n -isnot [int] -and $s.$n -isnot [long]) -or $s.$n -lt 0){throw "Invalid tree count $n"}
    }
    if($s.mode -ne $Mode -or $Profile.rank_gpu.mode -ne 17 -or $Profile.tx_gpu.mode -or
       $Profile.early_gpu -or (!$Spatial -and $Profile.stop_gpu) -or $Profile.review.mode -or $Profile.mosaic_gpu.mode -or
       $Profile.contest_gpu.mode -ne 5 -or !$s.frames -or $s.frames -ne $Profile.open_me.frames -or
       $s.frames -ne $Profile.contest_gpu.frames -or !$s.roots -or $s.roots%$s.frames -or
       $s.roots -gt $Profile.contest_gpu.tiles -or 4*$s.roots -lt $Profile.contest_gpu.tiles -or
       $s.checked -ne [int]($Mode%2 -eq 0)*$s.roots -or $s.errors -or $s.layers.Count -ne 8){
        throw 'Incomplete partition tree coverage'
    }
    $total=$used=$tried=$layer=$up=$down=$rects=0
    foreach($l in $s.layers){
        $pairs=0L
        if($Mode -ge 19){
            foreach($name in 'leaves64x32','leaves32x64'){
                $n=$l.$name
                if(($n -isnot [long] -and $n -isnot [int]) -or $n -lt 0 -or $n%2 -or $n -gt $l.cells/8){
                    throw 'Invalid rectangular leaf pair'
                }
                $pairs+=$n
            }
            if(($Mode -ge 25 -and $l.leaves32x64) -or ($Mode -ge 27 -and !$layer -and $pairs)){
                throw 'Unexpected shape for this temporal layer'
            }
            $rects+=$pairs
        }elseif($null -ne $l.leaves64x32 -or $null -ne $l.leaves32x64){throw 'Unexpected rectangular proposal'}
        if($Mode -ge 13 -and $Mode -le 18){
            foreach($name in 'expand64','shrink64'){
                $n=$l.$name
                if(($n -isnot [long] -and $n -isnot [int]) -or $n -lt 0 -or
                   4L*$n -gt $l.leaves32){throw 'Invalid GPU refinement coverage'}
            }
            $up+=$l.expand64
            $down+=$l.shrink64
        }elseif($null -ne $l.expand64 -or $null -ne $l.shrink64){throw 'Unexpected GPU refinement'}
        foreach($n in 'tried','accepted','used','leaves32','leaves64','leaves128','cells','matches'){
            if(($l.$n -isnot [long] -and $l.$n -isnot [int]) -or $l.$n -lt 0){throw "Invalid partition count $n"}
        }
        $ms=$l.pd0_worker_ms
        if($ms -isnot [ValueType] -or $ms -is [bool] -or ![double]::IsFinite($ms) -or $ms -lt 0 -or
           (!$Spatial -and $layer -lt (1+[int]($Mode -le 2)) -and $l.tried) -or $l.accepted -gt $l.tried -or
           $l.used -ne ($Mode%2)*$l.accepted -or $l.cells -lt 64L*$l.accepted -or $l.cells -gt 256L*$l.accepted -or
           ($l.cells-64L*$l.accepted)%192 -or $l.cells -ne 4L*$l.leaves32+16L*$l.leaves64+64L*$l.leaves128+8L*$pairs -or
           $l.leaves32%4 -or $l.matches -gt $l.cells -or (!$l.accepted -and $ms) -or
           ($Mode%2 -and ($ms -or $l.matches))){throw 'Invalid partition outcome'}
        $total+=$l.accepted
        $used+=$l.used
        $tried+=$l.tried
        ++$layer
    }
    if($Mode -ge 19 -and !$rects){throw 'No rectangular pairs'}
    if($Mode -ge 13 -and $Mode -le 18 -and (([bool]$up -ne ($Mode -notin 15,16)) -or
        ([bool]$down -ne ($Mode -ge 15)))){throw 'Missing or unexpected refinement direction'}
    if(!$total -or $used -gt $Profile.field.pd0_replaced -or $tried-$used -gt $Profile.pd0.calls){
        throw 'No consistent PD0 opportunities'
    }
}
function Assert-Av2Early($Profile,[ValidateRange(0,4)][int]$Mode){
    $e=$Profile.early_gpu
    if(!$Mode){
        if($null -ne $e){throw 'Unexpected early reference policy'}
        return
    }
    foreach($n in 'mode','frames','tiles','errors','checked'){
        if(($e.$n -isnot [int] -and $e.$n -isnot [long]) -or $e.$n -lt 0){throw "Invalid early reference counter $n"}
    }
    if($e.mode -ne $Mode -or $Profile.rank_gpu.mode -ne 17 -or $Profile.tx_gpu.mode -or
       !$e.frames -or $e.frames -ne $Profile.open_me.frames -or $e.frames -ne $Profile.contest_gpu.frames -or
       !$e.tiles -or $e.tiles -ne $Profile.contest_gpu.tiles -or $e.tiles -ne $Profile.rank_gpu.tiles -or
       $e.errors -or $e.checked -ne [int]($Mode%2 -eq 0)*$e.tiles -or $e.layers.Count -ne 8){
        throw 'Incomplete early reference coverage'
    }
    $total=0
    foreach($l in $e.layers){
        foreach($n in 'blocks','proposed','protected','filtered','groups','winners','hits'){
            if(($l.$n -isnot [long] -and $l.$n -isnot [int]) -or $l.$n -lt 0){throw "Invalid reference count $n"}
        }
        if($l.blocks -gt $l.proposed -or $l.proposed -gt (5L+[int]($Mode -ge 3))*$l.blocks -or
           $l.protected+$l.filtered -gt $l.proposed -or $l.filtered -gt $l.groups -or
           [bool]$l.groups -ne [bool]$l.filtered -or $l.winners -gt $l.blocks -or $l.hits -gt $l.winners -or
           $l.hits -gt $l.filtered){throw 'Invalid early reference outcome'}
        $total+=$l.filtered
    }
    if(!$total){throw 'No reference filter opportunities'}
}
function Assert-Av2KeyAngle($Profile,[ValidateRange(0,4)][int]$Mode){
    $r=$Profile.key_angle_gpu
    if(!$Mode){
        if($null -ne $r){throw 'Unexpected key angle work'}
        return
    }
    $audit=($Mode%2 -eq 0)
    foreach($n in 'mode','frames','quadrants','errors','checked','upload_bytes','readback_bytes',
                 'blocks','trials','excluded','rejected','wins','misses'){
        $v=$r.$n
        if(($v -isnot [int] -and $v -isnot [long]) -or $v -lt 0){throw "Invalid key angle counter $n"}
    }
    if($Profile.queue_timing -and $Profile.queue_timing.open_me.samples -ne ([int]$Profile.open_me.frames+$r.frames)){
        throw 'Missing intra or inter search timestamps'
    }
    if($Profile.angle_gpu.mode -ne 1 -or $r.mode -ne $Mode -or !$r.frames -or
       $r.errors -or !$r.quadrants -or $r.quadrants%(4*$r.frames) -or
       $r.readback_bytes -ne $r.quadrants -or $r.upload_bytes -gt 1024L*$r.quadrants -or
       $r.upload_bytes -le 512L*$r.quadrants -or $r.checked -ne [int]$audit*$r.quadrants){
        throw 'Invalid key angle coverage'
    }
    if(!$r.excluded -or $r.trials -lt $r.blocks -or $r.trials -gt 512L*$r.blocks -or
       $r.wins -gt $r.blocks -or $r.excluded -gt $r.trials -or $r.misses -gt $r.wins -or
       $r.misses+$r.rejected -gt $r.excluded -or $null -eq $r.host_ms -or
       ![double]::IsFinite($r.host_ms) -or $r.host_ms -le 0 -or $null -eq $r.excluded_worker_ms -or
       ![double]::IsFinite($r.excluded_worker_ms) -or $r.excluded_worker_ms -lt 0 -or
       (!$audit -and ($r.rejected -or $r.misses -or $r.excluded_worker_ms))){
        throw 'Invalid key angle outcome'
    }
}
function Assert-Av2Dip($Profile,[int]$Mode){
    $d=$Profile.dip_gpu
    if([int]$d.mode -ne $Mode -or $Mode -notin 0..8){throw 'DIP mode mismatch'}
    if(!$Mode){return}
    $audit=$Mode%2 -eq 0
    if(!$d.frames -or $d.frames -ne $Profile.open_me.frames -or !$d.blocks -or
       $d.errors -ne 0 -or $d.matrix_bytes -ne 8448 -or $d.map_bytes -ne 4*$d.blocks -or
       ($audit -and $d.checked -ne $d.blocks) -or (!$audit -and $d.checked) -or
       $d.layers.Count -ne 8){throw 'Incomplete DIP map'}
    $total=0
    foreach($l in $d.layers){
        foreach($name in 'blocks','trials','excluded','wins','misses','rejected','excluded_worker_ms'){
            if($null -eq $l.$name -or ![double]::IsFinite([double]$l.$name) -or $l.$name -lt 0){throw 'Invalid DIP count'}
        }
        if($l.trials -lt $l.blocks -or $l.trials -gt 12*$l.blocks -or
           $l.excluded -gt $l.trials -or $l.excluded -lt 0 -or $l.wins -gt $l.blocks -or
           $l.misses -gt $l.wins -or $l.misses -lt 0 -or $l.rejected -lt 0 -or
           $l.misses+$l.rejected -gt $l.excluded -or $l.excluded_worker_ms -lt 0 -or
           (!$audit -and ($l.misses -or $l.rejected -or $l.excluded_worker_ms))){
            throw 'Inconsistent DIP decision trace'
        }
        $total+=$l.excluded
    }
    if(!$total){throw 'No DIP predictions evaluated by the shortcut'}
}
function Assert-Av2Tx($Profile,[int]$Mode){
    $t=$Profile.tx_gpu
    if([int]$t.mode -ne $Mode -or $Mode -notin 0..8){throw 'GPU transform policy mismatch'}
    if(!$Mode){return}
    $audit=($Mode%2 -eq 0)
    if(!$t.frames -or $t.frames -ne $Profile.open_me.frames -or $t.errors -ne 0 -or
       $t.audit -ne $audit -or $t.checked -lt $t.eligible_cells -or $t.eligible_cells -lt $t.strict_cells -or
       ($audit -and (!$t.checked -or !$t.eligible_cells)) -or (!$audit -and $t.checked)){
        throw 'Invalid GPU transform map'
    }
    foreach($name in 'intra','other_inter','matched','strict'){
        $b=$t.$name
        if($null -eq $b.calls -or $b.calls -lt 0 -or $b.pixels -lt $b.calls -or
           $b.empty_luma -gt $b.calls -or $b.txt_enabled -gt $b.calls -or $b.txs_enabled -gt $b.calls -or
           ($audit -and $b.calls -and $b.worker_ms -le 0) -or (!$audit -and $b.worker_ms)){
            throw "Invalid transform counters $name"
        }
    }
    if(!$audit -and ($t.intra.calls -or $t.other_inter.calls -or ($Mode -eq 1 -and $t.matched.calls))){
        throw 'Unexpected shortcut outside the transform policy'
    }
    if(!$t.strict.calls -and !$t.matched.calls){throw 'No GPU transform recommendations consumed'}
}
function Assert-Av2Contest($Profile,[int]$Mode){
    $r=$Profile.contest_gpu
    if([int]$r.mode -ne $Mode -or $Mode -lt 0 -or $Mode -gt 10){throw 'Contest policy mismatch'}
    if(!$Mode){return}
    foreach($key in 'mode','frames','tiles','checked','errors'){
        if($null -eq $r.$key -or $r.$key -lt 0 -or $r.$key -ne [long]$r.$key){throw 'Invalid contest counters'}
    }
    $audit=!($Mode%2)
    if(!$r.frames -or $r.frames -ne $Profile.open_me.frames -or $r.errors -or $r.tiles -lt $r.frames -or
       $r.checked -ne 4*[int]$audit*$r.tiles -or $r.bins.Count -ne 3){throw 'Spatial map coverage or audit mismatch'}
    $blocks=0
    for($i=0;$i -lt 3;$i++){
        $b=$r.bins[$i]
        foreach($key in 'blocks','generated','intra'){
            if($null -eq $b.$key -or $b.$key -lt 0 -or $b.$key -ne [long]$b.$key){throw 'Invalid contest bin'}
        }
        if($null -eq $b.ms -or ![double]::IsFinite($b.ms) -or $b.ms -lt 0 -or $b.blocks -gt $b.generated -or
           $b.intra -gt $b.blocks -or (!$b.blocks -and ($b.ms -or $b.generated)) -or
           (!$audit -and ($b.ms -or $b.intra -or ($b.blocks -and $i -lt (5-$Mode)/2)))){throw 'Inconsistent spatial decisions'}
        $blocks+=$b.blocks
    }
    if(!$blocks){throw 'Missing spatial decisions'}
    if($Mode -lt 7){
        if($r.search){throw 'Unexpected motion grades'}
        return
    }
    if($r.search.Count -ne 3){throw 'Missing motion grades'}
    $total=0
    for($i=0;$i -lt 3;$i++){
        $s=$r.search[$i]
        foreach($name in 'blocks','pme','subpel','highest'){
            if(($s.$name -isnot [long] -and $s.$name -isnot [int]) -or
               $s.$name -lt 0 -or $s.$name -gt $s.blocks){throw 'Invalid motion counters'}
        }
        if(($i -eq 0 -and ($s.highest -ne $s.blocks -or $s.subpel)) -or
           ($i -eq 1 -and $s.subpel -gt $s.highest)){throw 'Invalid motion protection'}
        if($Mode -ge 9 -and ($s.highest -ne $s.blocks -or ($i -lt 2 -and $s.subpel))){
            throw 'Invalid reference or fractional protection'
        }
        $total+=$s.blocks
    }
    if(!$total){throw 'Missing motion coverage'}
}
function Assert-Av2Tip8($Profile,[int]$Mode){
    $r=$Profile.tip8_gpu
    if([int]$r.mode -ne $Mode -or $Mode -notin 0,1,2){throw 'TIP8 mode mismatch'}
    if(!$Mode){return}
    foreach($key in 'mode','frames','tiles','queries','eligible','errors','changed','edges','early','moving','fractional','avoided'){
        if($null -eq $r.$key -or $r.$key -lt 0 -or $r.$key -ne [long]$r.$key){throw 'Invalid TIP8 counters'}
    }
    if(!$r.frames -or $r.frames -gt $Profile.tip_moments.frames -or !$Profile.tip_rows.workers -or
       !$r.eligible -or $r.errors -or $r.queries -gt $r.tiles -or $r.queries -ne $r.eligible+$r.edges+$r.changed -or
       $r.early+$r.moving -gt $r.eligible -or $r.fractional -gt $r.eligible -or
       $r.avoided -ne (($Mode%2)*$r.eligible)){throw 'TIP8 coverage or predictor mismatch'}
}
function Assert-Av2Rmv($Profile,[int]$Mode){
    $r=$Profile.refinemv_gpu
    if([int]$r.mode -ne $Mode -or $Mode -notin 0,1,2,3,4){throw 'Refinement mode mismatch'}
    if(!$Mode){return}
    foreach($key in 'mode','frames','tiles','errors','queries','aligned','pairs','matches','reversed','avoided'){
        if($null -eq $r.$key -or $r.$key -lt 0 -or $r.$key -ne [long]$r.$key){
            throw 'Invalid refinement counters'
        }
    }
    if($r.frames -le 0 -or $r.frames -ne $Profile.tip_moments.frames -or $r.tiles -lt $r.frames -or
       $r.errors -ne 0 -or ($Mode -lt 3 -and !$r.matches) -or $r.matches -gt $r.pairs -or
       $r.pairs -gt $r.aligned -or $r.aligned -gt $r.queries -or $r.reversed -lt 0 -or
       $r.reversed -gt $r.matches -or $r.avoided -ne (($Mode%2)*$r.matches)){
        throw 'Refinement coverage or SAD mismatch'
    }
    if($Mode -ge 3){
        foreach($key in 'early_tiles','probes','centres','forced','windows_avoided'){
            if($null -eq $r.$key -or $r.$key -lt 0 -or $r.$key -ne [long]$r.$key){
                throw 'Invalid central SAD counters'
            }
        }
        if(!$r.early_tiles -or $r.early_tiles -gt $r.tiles -or !$r.centres -or
           $r.centres+$r.forced -gt $r.probes -or
           $r.windows_avoided -ne (2*($Mode%2)*$r.centres)){
            throw 'Central SAD coverage mismatch'
        }
    }elseif($r.early_tiles -or $r.probes -or $r.centres -or $r.forced -or $r.windows_avoided){
        throw 'Unexpected central SAD decisions'
    }
}
function Assert-Av2Rank($Profile,[int]$Mode){
    $r=$Profile.rank_gpu
    if([int]$r.mode -ne $Mode -or $Mode -notin 0..18){throw 'Rank mode mismatch'}
    if(!$Mode){return}
    $audit=($Mode%2 -eq 0)
    foreach($v in $r.frames,$r.tiles,$r.errors,$r.checked){
        if($v -isnot [int] -and $v -isnot [long]){throw 'Invalid GPU rank counter'}
    }
    if($r.frames -le 0 -or $r.frames -ne $Profile.open_me.frames -or $r.errors -ne 0 -or
        $r.tiles -le 0 -or $r.layers.Count -ne 8 -or $r.checked -ne ([int]$audit*$r.tiles)){
        throw 'Invalid GPU rank coverage'
    }
    $total=0
    foreach($layer in $r.layers){
        if(($layer.blocks -isnot [int] -and $layer.blocks -isnot [long]) -or
           ($layer.unknown -isnot [int] -and $layer.unknown -isnot [long]) -or
           $layer.unknown -ne 0 -or $layer.blocks -lt 0 -or
           $layer.trials.Count -ne 4 -or $layer.rejected.Count -ne 4 -or $layer.winners.Count -ne 4){
            throw 'Unresolved rank identity'
        }
        $wins=0
        foreach($i in 0..3){
            $n=$layer.trials[$i];$bad=$layer.rejected[$i];$won=$layer.winners[$i]
            foreach($v in $n,$bad,$won){
                if($v -isnot [int] -and $v -isnot [long]){throw 'Invalid rank outcome'}
            }
            if($n -lt 0 -or $bad -lt 0 -or $won -lt 0 -or
               $bad+$won -gt $n -or (!$audit -and ($bad -or $won)) -or ($Mode -in 5..8 -and $i -eq 2 -and $n) -or
               ($Mode -in 9,10 -and $i -in 1,3 -and $n) -or
               ($Mode -in 13,14 -and $i -ge 2 -and $n) -or
               (!$layer.blocks -and $n)){throw 'Inconsistent rank candidates'}
            $total+=$n;$wins+=$won
        }
        if($wins -gt $layer.blocks){throw 'Multiple winners per ranked block'}
    }
    if(!$total){throw 'GPU ranking unused'}
}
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
