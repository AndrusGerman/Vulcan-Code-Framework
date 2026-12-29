#requires -Version 7.0
$ErrorActionPreference='Stop'
$tool="$PSScriptRoot/../benchmarks/av2-md-frames.ps1"
$file=[IO.Path]::GetTempFileName()
$bad=0
try{
    foreach($case in 'ok','overlap','units','fraction','dropped','query','layer','collision','order','peak','nan','multi','truncated','null','worker','missing'){
        $x=@{poc=7;layer=2;tasks=3;peak_workers=2;worker_ms=13;wall_ms=10;unique_ms=8;alone_ms=7;alone_without_fence_ms=6}
        $y=@{poc=8;layer=8;tasks=1;peak_workers=1;worker_ms=4;wall_ms=4;unique_ms=2;alone_ms=2;alone_without_fence_ms=2}
        $m=@{frames=2;peak_frames=2;invalid=0;multi_ms=2;multi_alone_ms=2;pictures=@($x,$y)}
        $b=@{count=4;worker_ms=17;wall_ms=12;alone_ms=11;peak=2}
        $a=@{dropped=0;md_frames=$m;areas=@{mode_decision=$b}}
        $n=2
        switch($case){
            overlap {$m.multi_ms=1}
            units {$x.worker_ms=13000}
            fraction {$x.layer=1.7}
            dropped {$a.dropped=1}
            query {$n=4}
            layer {$x.layer=9}
            collision {$y.poc=7}
            order {$x.alone_without_fence_ms=8}
            peak {$y.peak_workers=2}
            nan {$y.worker_ms='NaN'}
            multi {$m.multi_alone_ms=3;$b.alone_ms=12}
            truncated {$m.pictures=@($y)}
            null {$m.multi_ms=$null}
            worker {$b.worker_ms=16}
            missing {$m.Remove('invalid')}
        }
        @{activity=$a}|ConvertTo-Json -Depth 8|Set-Content -LiteralPath $file
        try{$r=& $tool -Profile $file -Frames $n}catch{
            if($case -eq 'ok'){throw}
            $bad++
            continue
        }
        if($case -ne 'ok'){throw "Accepted $case"}
        if($r.layers.Count -ne 2 -or $r.longest[0].poc -ne 7 -or $r.layers[1].layer -ne 'intra' -or
           $r.layers[0].aloneWithoutFenceMs -ne 6){throw 'Bad result'}
    }
    "MD picture report rejected $bad altered profiles"
}finally{Remove-Item -LiteralPath $file}
