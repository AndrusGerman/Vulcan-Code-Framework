#requires -Version 7.0
# Use reports from the same build on the same input. Compare memory only.
param([Parameter(Mandatory)][string]$Control,[Parameter(Mandatory)][string]$Packed,[switch]$MiLayout,[switch]$WorkerStorage)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/av2-review.ps1"
$a=Get-Content -LiteralPath "$Control.json" -Raw|ConvertFrom-Json
$b=Get-Content -LiteralPath "$Packed.json" -Raw|ConvertFrom-Json
if($WorkerStorage -and $MiLayout){throw 'Change only one memory policy per comparison'}
Assert-Av2FrameStorage $a ([int]($MiLayout -or $WorkerStorage))
Assert-Av2FrameStorage $b 1
Assert-Av2WorkerStorage $a 0
Assert-Av2WorkerStorage $b ([int][bool]$WorkerStorage)
$workerBytes=0L
if($WorkerStorage){
    Assert-Av2MiLayout $a ([int]$a.mi_layout.mode)
    Assert-Av2MiLayout $b ([int]$a.mi_layout.mode)
    foreach($k in 'rate_costs','macroblock','mode_cache','candidates'){
        $workerBytes+=$b.worker_storage.$k.bytes
    }
    if($b.storage.assigned-$a.storage.assigned -ne $workerBytes -or
       $b.storage.allocations-$a.storage.allocations -ne 4*$b.pools.ready.count){
        throw 'Unexpected change to worker allocations'
    }
}else{
    Assert-Av2MiLayout $a ([int][bool]$MiLayout)
    Assert-Av2MiLayout $b (2*[int][bool]$MiLayout)
}
if($MiLayout){
    foreach($key in 'assigned','alignment','reserved'){
        if($a.storage.$key -ne $b.storage.$key){throw "Different mapped $key"}
    }
    for($i=0;$i -lt $a.mi_layout.slots.Count;$i++){
        foreach($key in 'stride','rows','bytes'){
            if($a.mi_layout.slots[$i].$key -ne $b.mi_layout.slots[$i].$key){throw "MI slot $i differs in $key"}
        }
    }
}
foreach($p in $a,$b){
    Assert-Av2Storage $p 1
    if(!$p.storage.peak_commit -or !$p.pools.ready.resident -or !$p.pools.ready.commit -or
       $p.failures -or $p.mismatches -or $p.device_trace.device_lost -or $p.open_me.pending -or
       $p.device_trace.batch -ne $p.device_trace.completed){throw 'Incomplete frame storage run'}
}
if((!$MiLayout -and !$WorkerStorage -and $a.storage.alignment -ne 65536) -or $a.mode -ne $b.mode -or $a.gpu -ne $b.gpu -or
   $a.pools.policy -ne $b.pools.policy -or $a.stop_gpu.mode -ne $b.stop_gpu.mode -or
   [bool]$a.cdef_view -ne [bool]$b.cdef_view -or
   $a.host_timing.frame_api -ne $b.host_timing.frame_api -or
   $a.host_timing.borrowed_frames -ne $b.host_timing.borrowed_frames){
    throw 'Incompatible profiles'
}
foreach($k in 'parents','workers','children','ready','motion','encdec','references','inputs'){
    if(!$a.pools.$k.count -or $a.pools.$k.count -ne $b.pools.$k.count){throw "SVT pool changed in $k"}
}
$hash=(Get-FileHash -LiteralPath "$Control.ivf").Hash
if((Get-Item -LiteralPath "$Control.ivf").Length -le 44 -or
    $hash -ne (Get-FileHash -LiteralPath "$Packed.ivf").Hash){throw 'Frame storage changed the encoded stream'}
[pscustomobject]@{
    sha256=$hash
    workerMappedMiB=$workerBytes/1MB
    initialCommitSavedMiB=($a.pools.ready.commit-$b.pools.ready.commit)/1MB
    peakCommitBeforeMiB=$a.storage.peak_commit/1MB
    peakCommitAfterMiB=$b.storage.peak_commit/1MB
    peakCommitSavedMiB=($a.storage.peak_commit-$b.storage.peak_commit)/1MB
    peakCommitSavedPercent=100*($a.storage.peak_commit-$b.storage.peak_commit)/$a.storage.peak_commit
    residentBeforeMiB=$a.storage.peak_working_set/1MB
    residentAfterMiB=$b.storage.peak_working_set/1MB
    extraReservedMiB=($b.storage.reserved-$a.storage.reserved)/1MB
    residentPeakSavedMiB=($a.storage.peak_working_set-$b.storage.peak_working_set)/1MB
    miBeforeMiB=if($MiLayout){$a.mi_layout.resident*$a.mi_layout.page_size/1MB}
    miAfterMiB=if($MiLayout){$b.mi_layout.resident*$b.mi_layout.page_size/1MB}
    removedCdefMiB=($b.frame_storage.omitted_cdef.bytes-$a.frame_storage.omitted_cdef.bytes)/1MB
    mappedFinalMiB=$b.frame_storage.final_blocks.bytes/1MB
}
