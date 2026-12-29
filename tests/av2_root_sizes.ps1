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
        if($rows.Count -ne 3 -or $rows[2].rect -ne 12 -or $rows[2].gpu -ne 128 -or
           $rows[0].s32 -ne 16 -or $rows[1].up -ne 15){throw 'Incorrect PD0 summary'}
    }
    "PD0 size test rejected $bad altered histograms"
}finally{Remove-Item -LiteralPath $path}
