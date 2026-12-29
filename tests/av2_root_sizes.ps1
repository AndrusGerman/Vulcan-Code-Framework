#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/av2_seed.ps1"
$tool="$PSScriptRoot/../benchmarks/av2-root-sizes.ps1"
$path=[IO.Path]::GetTempFileName()
$bad=0
try{
    foreach($case in 'ok','shape','width','negative','decimal','invalid','up','down','cells','matches','missing','mode'){
        $p=New-SeedTrace 6
        $s=$p.root_gpu=$p.seed_gpu
        $p.Remove('seed_gpu')
        $p.stop_gpu=@{mode=13}
        $p.fan_gpu=@{mode=5}
        $p.margin_gpu=@{mode=7}
        $s.layers[0],$s.layers[2]=$s.layers[2],$s.layers[0]
        foreach($layer in $s.layers){$layer.sizes=@(foreach($i in 0..47){,([long[]]::new(9))})}
        $l=$s.layers[0]
        $l.sizes[0]=@(0,16,0,0,0,0,0,0,0)
        $l.sizes[20]=@(0,0,48,0,0,0,0,15,1)
        $l.sizes[47]=@(12,40,32,32,128,12,0,3,4)
        switch($case){
            shape {$l.sizes=$l.sizes[0..46]}
            width {$l.sizes[2]=@(1,2,3)}
            negative {$l.sizes[0][0]=-1}
            decimal {$l.sizes[0][1]=16.3}
            invalid {$l.sizes[0][6]=1}
            up {$l.sizes[0][7]=17}
            down {$l.sizes[0][8]=17}
            cells {$l.sizes[47][0]++}
            matches {$l.matches++}
            missing {$l.Remove('sizes')}
            mode {$s.mode=1}
        }
        $p|ConvertTo-Json -Depth 10 -Compress|Set-Content -LiteralPath $path
        try{$rows=@(& $tool -Profile $path -Group all)}catch{
            if($case -eq 'ok'){throw}
            $bad++
            continue
        }
        if($case -ne 'ok'){throw "Accepted $case"}
        try{& $tool -Profile $path -Rectangles|Out-Null;throw 'Accepted a square-only histogram'}catch{
            if($_.Exception.Message -ne 'A rectangular audit is required'){throw}
        }
        if($rows.Count -ne 3 -or $rows[2].rect -ne 12 -or $rows[2].gpu -ne 128 -or
           $rows[0].s32 -ne 16 -or $rows[1].up -ne 15){throw 'Incorrect PD0 summary'}
    }
    $p=New-SeedTrace 24
    $s=$p.root_gpu=$p.seed_gpu
    $p.Remove('seed_gpu')
    $p.stop_gpu=@{mode=13}
    $p.fan_gpu=@{mode=5}
    $p.margin_gpu=@{mode=7}
    $s.layers[0],$s.layers[2]=$s.layers[2],$s.layers[0]
    foreach($layer in $s.layers){
        $layer.sizes=@(foreach($i in 0..79){,([long[]]::new(11))})
        $layer.leaves64x32=$layer.leaves32x64=0
    }
    $l=$s.layers[0]
    $l.leaves64=1
    $l.leaves64x32=$l.leaves32x64=2
    $l.sizes[0][0]=16
    $l.sizes[16][2]=16
    $l.sizes[32][3]=64
    $l.sizes[32][4]=192
    $l.sizes[48][5]=16
    $l.sizes[48][9]=12
    $l.sizes[48][10]=1
    $l.sizes[79][5]=16
    $l.sizes[79][10]=8
    $l.sizes[79][9]=3
    $l.matches=100
    foreach($case in 'ok','overlap','axis','tally','absent'){
        $copy=$p|ConvertTo-Json -Depth 10 -Compress|ConvertFrom-Json
        $a=$copy.root_gpu.layers[0]
        switch($case){
            overlap {$a.sizes[48][10]=5}
            axis {$a.sizes[79][10]=0;$a.sizes[79][9]=8}
            tally {$a.sizes[48][5]=13}
            absent {$a.sizes[48]=@(0,0,0,0,0,16,0,0,0)}
        }
        $copy|ConvertTo-Json -Depth 10 -Compress|Set-Content -LiteralPath $path
        try{$rows=@(& $tool -Profile $path -Group all)}catch{
            if($case -eq 'ok'){throw}
            $bad++
            continue
        }
        if($case -ne 'ok'){throw "Accepted rectangle $case"}
        if($rows.Count -ne 5 -or $rows[3].gpu -ne '64x32' -or $rows[3].wide -ne 12 -or
           $rows[4].gpu -ne '32x64' -or $rows[4].tall -ne 8){throw 'Incorrect orientation counts'}
        $cmp=@(& $tool -Profile $path -Group texture -Rectangles)
        if($cmp.Count -ne 2 -or $cmp[0].group -ne 0 -or $cmp[1].group -ne 3 -or
           $cmp[0].cells -ne 16 -or $cmp[1].gainVs32 -ne 8 -or $cmp[0].samePercent -ne 75 -or
           $cmp[0].flipped -ne 1 -or $cmp[1].flipped -ne 3){throw 'Incorrect rectangle alternatives'}
    }
    "PD0 size test rejected $bad altered histograms"
}finally{Remove-Item -LiteralPath $path}
