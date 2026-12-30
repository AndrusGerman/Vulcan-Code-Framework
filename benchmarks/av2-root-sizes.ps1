#requires -Version 7.0
param([Parameter(Mandatory)][string]$Profile,
      [ValidateSet('layer','confidence','texture','all')][string]$Group='layer',
      [switch]$Rectangles)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/av2-review.ps1"
$p=Get-Content -Raw -LiteralPath $Profile |ConvertFrom-Json
$s=$p.root_gpu
if($s.mode -notin 2,4,6,8,10,12,14,16,18,20,22,24,26,28,30,32,34,36){throw 'An audited Vulkan tree profile is required'}
Assert-Av2Seed $p $s.mode -Spatial
$rows=@{}
$shapes=if($s.mode -ge 19){5}else{3}
$columns=if($shapes -eq 5){11}else{9}
foreach($layer in 0..7){
    $l=$s.layers[$layer]
    if($l.sizes.Count -ne 16*$shapes){throw 'Missing partition histograms'}
    $expected=@((4L*$l.leaves32),(16L*$l.leaves64),(64L*$l.leaves128))
    if($shapes -eq 5){$expected+=@((8L*$l.leaves64x32),(8L*$l.leaves32x64))}
    $equalSizes=0L
    foreach($bin in 0..(16*$shapes-1)){
        $v=$l.sizes[$bin]
        if($v.Count -ne $columns){throw 'Malformed partition counts'}
        foreach($n in $v){
            if(($n -isnot [long] -and $n -isnot [int]) -or $n -lt 0 -or $n -gt $l.cells){throw 'Invalid count'}
        }
        $size=$bin -shr 4
        $total=0L
        foreach($j in 0..5){$total+=$v[$j]}
        if($v[6] -or $v[7] -gt $total -or $v[8] -gt $total){throw 'Invalid PD0 samples'}
        $expected[$size]-=$total
        if($shapes -eq 5 -and $v[9]+$v[10] -gt $v[5]){throw 'Invalid rectangle counts'}
        $equalSizes+=$v[@(1,2,3,9,10)[$size]]
        if(!$total){continue}
        $key=switch($Group){
            layer {$layer}
            confidence {($bin -shr 2) -band 3}
            texture {$bin -band 3}
            all {0}
        }
        $idx=$key*$shapes+$size
        if(!$rows.ContainsKey($idx)){$rows[$idx]=[long[]]::new(11)}
        foreach($j in 0..($columns-1)){$rows[$idx][$j]+=$v[$j]}
    }
    if($equalSizes -ne $l.matches -or ($expected -ne 0)){throw 'Histogram does not match SVT and GPU decisions'}
}
if($Rectangles -and $shapes -ne 5){throw 'A rectangular audit is required'}
foreach($idx in $rows.Keys|Sort-Object){
    $v=$rows[$idx]
    if($Rectangles){
        # Compare only cells where the GPU replaced four 32x32 leaves.
        # These are shape matches on the native trace, not rate predictions.
        $shape=$idx%5
        if($shape -lt 3){continue}
        $cells=$v[0]+$v[1]+$v[2]+$v[3]+$v[4]+$v[5]
        $same=$v[$shape+6]
        [pscustomobject]@{
            group=[int][math]::Floor($idx/5)
            gpu=if($shape -eq 3){'64x32'}else{'32x64'}
            cells=$cells
            same=$same
            square32=$v[1]
            square64=$v[2]
            flipped=$v[13-$shape]
            gainVs32=$same-$v[1]
            gainVs64=$same-$v[2]
            samePercent=[math]::Round(100.0*$same/$cells,2)
        }
        continue
    }
    [pscustomobject]@{group=[int][math]::Floor($idx/$shapes);gpu=@(32,64,128,'64x32','32x64')[$idx%$shapes];small=$v[0];s32=$v[1];s64=$v[2];
        s128=$v[3];s256=$v[4];rect=$v[5];up=$v[7];down=$v[8];wide=if($shapes -eq 5){$v[9]};tall=if($shapes -eq 5){$v[10]}}
}
