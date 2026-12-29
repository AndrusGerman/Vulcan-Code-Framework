#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
function New-DeviceProfile {
    $map=@{batch=1;engine=4;recorded_mask=930;complete=$true;timed=$true
        map=1;first_row=0;rows=2;planes=3;joint_pairs=0;joint_blocks=0
        upload_bytes=1536;readback_bytes=272;gpu_ms=1.0;submit_to_fence_ms=2.5;gap_ms=0.0}
    $joint=@{batch=2;engine=4;recorded_mask=194;complete=$true;timed=$true
        map=0;first_row=0;rows=0;planes=0;joint_pairs=4;joint_blocks=1
        upload_bytes=0;readback_bytes=0;gpu_ms=0.2;submit_to_fence_ms=1.0;gap_ms=9.0}
    @{device_trace=@{batch=2;completed=2;submitted=2;device_lost=$false;host='idle'
        recent=@($map,$joint);slowest_fence=$map.Clone();longest_gap=$joint.Clone()}}
}
Assert-Av2History (New-DeviceProfile)
$count=0
foreach($mutation in 'id','lost','host','gpu','timed','gap','maps','rows','planes','upload','copy','joint','bounds','mixed','mask','count','late'){
    $p=New-DeviceProfile
    $t=$p.device_trace
    $m=$t.recent[0]
    $j=$t.recent[1]
    switch($mutation){
        id {$m.batch=2}
        lost {$t.device_lost=$true}
        host {$t.host='wait'}
        gpu {$m.gpu_ms=[double]::NaN}
        timed {$m.timed=$false}
        gap {$t.longest_gap.gap_ms=0}
        maps {$m.map=0}
        rows {$m.rows=0}
        planes {$m.planes=4}
        upload {$m.first_row=1}
        copy {$m.readback_bytes=0}
        joint {$j.joint_pairs=0}
        bounds {$j.joint_blocks=4097}
        mixed {$m.joint_pairs=2}
        mask {$j.recorded_mask=64}
        count {$t.submitted=3}
        late {$t.slowest_fence.submit_to_fence_ms=1.5}
    }
    $caught=$false
    try{Assert-Av2History $p}catch{$caught=$true}
    if(!$caught){throw "Accepted invalid trace for $mutation"}
    ++$count
}
$example='{"device_trace":{"longest_gap":{"gap_ms":9}},"activity":{"dropped":0,"intervals":6,"longest_queue_gap":{"ms":9,"overlap_ms":2,"uncovered_ms":1,"areas":{"mode_decision":{"alone_ms":5,"wall_ms":7,"worker_ms":13},"cdef":{"alone_ms":1,"wall_ms":3,"worker_ms":3},"lock_wait":{"wall_ms":1,"worker_ms":1}}}}}'
Assert-Av2Gap ($example|ConvertFrom-Json)
foreach($mutation in 'total','drop','alone','worker','overlap','uncovered','missing','shared'){
    $p=$example|ConvertFrom-Json
    $gap=$p.activity.longest_queue_gap
    switch($mutation){
        total {$p.device_trace.longest_gap.gap_ms=10}
        drop {$p.activity.dropped=1}
        alone {$gap.areas.mode_decision.alone_ms=4}
        worker {$gap.areas.cdef.worker_ms=1}
        overlap {$gap.overlap_ms=-1}
        uncovered {$gap.uncovered_ms=[double]::NaN}
        missing {$gap.areas.cdef.psobject.Properties.Remove('alone_ms')}
        shared {$gap.areas.cdef.wall_ms=2}
    }
    $caught=$false
    try{Assert-Av2Gap $p}catch{$caught=$true}
    if(!$caught){throw "Accepted invalid gap for $mutation"}
    ++$count
}
"Rejected $count inconsistent Vulkan histories"
