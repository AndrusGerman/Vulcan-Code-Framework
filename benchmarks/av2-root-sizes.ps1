#requires -Version 7.0
param([Parameter(Mandatory)][string]$Profile,
      [ValidateSet('layer','confidence','texture','all')][string]$Group='layer')
$ErrorActionPreference='Stop'
. "$PSScriptRoot/av2-review.ps1"
$p=Get-Content -Raw -LiteralPath $Profile |ConvertFrom-Json
$s=$p.root_gpu
if($s.mode -notin 2,4,6,8,10,12,14,16,18){throw 'An audited Vulkan tree profile is required'}
Assert-Av2Seed $p $s.mode -Spatial
$rows=@{}
foreach($layer in 0..7){
    $l=$s.layers[$layer]
    if($l.sizes.Count -ne 48){throw 'Missing partition histograms'}
    $expected=@((4L*$l.leaves32),(16L*$l.leaves64),(64L*$l.leaves128))
    $equalSizes=0L
    foreach($bin in 0..47){
        $v=$l.sizes[$bin]
        if($v.Count -ne 9){throw 'Malformed partition counts'}
        foreach($n in $v){
            if(($n -isnot [long] -and $n -isnot [int]) -or $n -lt 0 -or $n -gt $l.cells){throw 'Invalid count'}
        }
        $size=$bin -shr 4
        $total=0L
        foreach($j in 0..5){$total+=$v[$j]}
        if($v[6] -or $v[7] -gt $total -or $v[8] -gt $total){throw 'Invalid PD0 samples'}
        $expected[$size]-=$total
        $equalSizes+=$v[1+$size]
        if(!$total){continue}
        $key=switch($Group){
            layer {$layer}
            confidence {($bin -shr 2) -band 3}
            texture {$bin -band 3}
            all {0}
        }
        $idx=$key*3+$size
        if(!$rows.ContainsKey($idx)){$rows[$idx]=[long[]]::new(9)}
        foreach($j in 0..8){$rows[$idx][$j]+=$v[$j]}
    }
    if($equalSizes -ne $l.matches -or ($expected -ne 0)){throw 'Histogram does not match SVT and GPU decisions'}
}
foreach($idx in $rows.Keys|Sort-Object){
    $v=$rows[$idx]
    [pscustomobject]@{group=[int][math]::Floor($idx/3);gpu=32 -shl ($idx%3);small=$v[0];s32=$v[1];s64=$v[2];
        s128=$v[3];s256=$v[4];rect=$v[5];up=$v[7];down=$v[8]}
}
