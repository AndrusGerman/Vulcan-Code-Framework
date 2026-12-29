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
"Rejected $checked inconsistent CDEF layouts"
