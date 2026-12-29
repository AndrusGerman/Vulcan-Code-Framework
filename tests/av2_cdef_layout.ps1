#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-review.ps1"
function New-ScoreLayout([bool]$compact,[bool]$staged){
    # Three pictures of 16 blocks. Direction only, luma with 3 trials,
    # then luma with 4 trials and chroma with 2 strengths in each plane.
    $m=@{
        compact=$compact; compute=@{calls=3};blocks=48;dense_bytes=2752
        columns_y=if($compact){4}else{10}
        columns_uv=if($compact){2}else{10}
        luma_trials=112;chroma_trials=64
        copied_bytes=if($compact){896}else{2752}
        staged=$staged;uploads=3*[int]$staged;upload_capacity=6144*[int]$staged
        uploaded_bytes=12288*[int]$staged
        fused_batch=4;bands=15;submits=6;dispatches=15;copies=3
    }
    @{cdef_gpu=$m}
}
$checked=0
foreach($format in 0,1){
    foreach($staged in 0,1){
        Assert-Av2CdefBatch (New-ScoreLayout $format $staged) 4 $staged $format
        foreach($field in 'compact','dense','bytes','unpaired','y','uv','short','policy','blocks','upload','partial'){
            $p=New-ScoreLayout $format $staged
            $m=$p.cdef_gpu
            switch($field){
                compact {$m.compact=!$m.compact}
                dense {$m.dense_bytes+=40}
                bytes {$m.copied_bytes+=4}
                unpaired {$m.chroma_trials++}
                y {$m.columns_y=0}
                uv {$m.columns_uv=11}
                short {$m.copied_bytes=$null}
                policy {$m.fused_batch=0}
                blocks {$m.blocks--}
                upload {$m.uploaded_bytes+=128}
                partial {$m.luma_trials++;if($format){$m.copied_bytes+=4}}
            }
            $rejected=$false
            try {Assert-Av2CdefBatch $p 4 $staged $format}catch{$rejected=$true}
            if(!$rejected){throw "Invalid layout accepted in $format/$staged for $field"}
            ++$checked
        }
    }
}
foreach($mode in 1,2){
    $p=New-ScoreLayout $true $true
    $m=$p.cdef_gpu
    $m.streamed=($mode -eq 2)
    $m.upload_commands=$m.readback_commands=3*$mode
    $m.peak_upload_bytes=6144/$mode -as [int]
    $m.peak_readback_bytes=576/$mode -as [int]
    Assert-Av2CdefBatch $p 4 $mode 1
    foreach($field in 'uplink','downlink','overflow','tiny','align','policy','count','null'){
        $copy=$m.Clone()
        switch($field){
            uplink {$copy.upload_commands++}
            downlink {$copy.readback_commands--}
            overflow {$copy.peak_upload_bytes=8192}
            tiny {$copy.peak_readback_bytes=4}
            align {$copy.peak_upload_bytes--}
            policy {$copy.streamed=!$m.streamed}
            count {$copy.upload_commands=1}
            null {$copy.peak_readback_bytes=$null}
        }
        $rejected=$false
        try{Assert-Av2CdefBatch @{cdef_gpu=$copy} 4 $mode 1}catch{$rejected=$true}
        if(!$rejected){throw "Invalid stream accepted for $mode/$field"}
        ++$checked
    }
}
# 3840x2160, one three-plane map in 24-block-row batches. The last
# submission starts at row 264 and consumes the two prefetched lines.
function New-BandGeometry {
    $m=@{streamed=$true;compute=@{calls=1};blocks=129600;band_rows=6;fused_batch=4
         uploaded_bytes=49766400;dense_bytes=16070400;peak_upload_bytes=4454400;peak_readback_bytes=1428480}
    $first=@{map=1;first_row=0;rows=24;planes=3;upload_bytes=4454400;readback_bytes=1428480}
    $mid=@{map=1;first_row=24;rows=24;planes=3;upload_bytes=4423680;readback_bytes=1428480}
    $last=@{map=1;first_row=264;rows=6;planes=3;upload_bytes=1075200;readback_bytes=357120}
    @{cdef_gpu=$m;device_trace=@{recent=@($first,$mid,$last)}}
}
Assert-Av2BandGeometry (New-BandGeometry) 3840 2160
foreach($field in 'first','middle','end','rows','cols','peak','stride','order','short','overlap'){
    $p=New-BandGeometry
    $m=$p.cdef_gpu
    $q=$p.device_trace.recent
    switch($field){
        first {$q[0].upload_bytes-=30720}
        middle {$q[1].upload_bytes+=30720}
        end {$q[2].upload_bytes+=30720}
        rows {$q[2].rows++}
        cols {$m.blocks++}
        peak {$m.peak_upload_bytes+=4}
        stride {$m.peak_readback_bytes-=4}
        order {$q[1].first_row++}
        short {$q[0].readback_bytes-=4}
        overlap {$q[2].first_row=288}
    }
    $rejected=$false
    try{Assert-Av2BandGeometry $p 3840 2160}catch{$rejected=$true}
    if(!$rejected){throw "Invalid CDEF slice accepted for $field"}
    ++$checked
}
"Rejected $checked inconsistent CDEF layouts"
