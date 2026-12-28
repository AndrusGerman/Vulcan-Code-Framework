#requires -Version 7.0
# Measure the same independent GOP boundaries with 1..4 encoders.
param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$OutputDir,
    [Parameter(Mandatory)][string]$Decoder,
    [string]$FFmpeg="$PSScriptRoot/../ffmpeg/bin/ffmpeg.exe",
    [string]$Encoder="$PSScriptRoot/../bin/vkcf.exe",
    [ValidateRange(16,1000000)][int]$Chunk=48,
    [ValidateRange(1,4)][int[]]$Workers=@(1,2),
    [ValidateRange(1,10)][int]$Rounds=2,
    [ValidateRange(0,6)][int]$Lp=0,
    [ValidateRange(0,255)][int]$Crf=130,
    [ValidateRange(0,255)][int]$CandidateCrf=$Crf,
    [ValidateSet('anclas','anclas-flujo','flujo-yuv','precision-yuv','ranking','ranking-flujo')]
    [string]$Mode='anclas',
    [switch]$PQ,
    [switch]$Nvidia
)
$ErrorActionPreference='Stop'
if('1' -notin $Workers -or @($Workers | Sort-Object -Unique).Count -ne $Workers.Count){throw 'Include one serial control and distinct worker counts'}
if($env:VKCF_AV2_DETAIL -eq '1'){throw 'Disable detailed instrumentation before timing'}
$Source=(Resolve-Path -LiteralPath $Source).Path
$Decoder=(Resolve-Path -LiteralPath $Decoder).Path
$FFmpeg=(Resolve-Path -LiteralPath $FFmpeg).Path
$Encoder=(Resolve-Path -LiteralPath $Encoder).Path
$bin=Split-Path $Encoder
$dir=(New-Item -ItemType Directory -Path $OutputDir).FullName
$inputs=@($Encoder,"$bin/vkcf.dll","$bin/vkcf-ffmpeg.exe",$Source)
$hashes=Get-FileHash -LiteralPath $inputs
$hashes|Select-Object Hash,Path|ConvertTo-Json|Set-Content "$dir/inputs.json"
if($Nvidia){$smi=(Get-Command nvidia-smi.exe -ErrorAction Stop).Source}
$order=@()
foreach($n in $Workers){
    $modes=if($order.Count%4){@($Mode,'cpu')}else{@('cpu',$Mode)}
    foreach($m in $modes){$order+=[pscustomobject]@{workers=$n;mode=$m}}
}
$rows=@()
$digests=@{}
$structure=''
for($i=0;$i -lt $Rounds;$i++){
    if($i){[array]::Reverse($order)}
    foreach($case in $order){
        $n=$case.workers
        $m=$case.mode
        $q=if($m -eq 'cpu'){$Crf}else{$CandidateCrf}
        $prefix=Join-Path $dir "$i-$m-$n"
        $sensor=$null
        $avg=$null
        $mem=$null
        $valid=$null
        $lost=$null
        try{
            if($Nvidia){
                $sensor=Start-Process -WindowStyle Hidden -FilePath $smi -ArgumentList @(
                    '--query-gpu=utilization.gpu,memory.used,temperature.gpu,power.draw',
                    '--format=csv,noheader,nounits','-i','0','-lms','500') -RedirectStandardOutput "$prefix.gpu.csv" -RedirectStandardError "$prefix.gpu.err" -PassThru
            }
            $timer=[Diagnostics.Stopwatch]::StartNew()
            & $Encoder --codec av2 $Source "$prefix.ivf" --segundos 0 --modo $m --lp $Lp --preset 5 --crf $q --perfil --lote $Chunk --sesiones $n *> "$prefix.log"
            $timer.Stop()
            if($LASTEXITCODE){throw "Failed segment encode $prefix"}
        }finally{
            if($sensor){
                if(!$sensor.HasExited){$sensor.Kill()}
                $sensor.WaitForExit()
                $sensor.Dispose()
            }
        }
        if($Nvidia){
            $data=@(Import-Csv "$prefix.gpu.csv" -Header 'gpu','memory','temp','watts')
            $usable=@($data|Where-Object {$_.gpu -match '^\s*\d+$' -and $_.memory -match '^\s*\d+$'})
            $valid=$usable.Count
            $lost=$data.Count-$valid
            if($valid){
                $avg=($usable|Measure-Object gpu -Average).Average
                $mem=($usable|Measure-Object memory -Maximum).Maximum
            }
        }
        $j=Get-Content "$prefix.json" -Raw|ConvertFrom-Json
        if($j.schema -ne 3 -or $j.workers -ne $n -or $j.chunk -ne $Chunk -or $j.segments.Count -lt 2 -or
           $j.peak_pending -gt $n -or $j.segments.Count -lt $n){throw "Insufficient segments or bad summary $prefix"}
        $first=0
        $packets=0
        $gpuFrames=0
        $rank=0
        $peak=0
        $shape=$j.segments.frames -join '+'
        if($structure -and $structure -ne $shape){throw 'Segment boundaries changed'}
        $structure=$shape
        foreach($part in $j.segments){
            $p=$part.metrics
            if($part.first -ne $first -or $part.frames -lt 16 -or !$part.packets -or $part.span_ms -le 0 -or
               $p.failures -or $p.mismatches -or $p.mode -ne $j.mode){throw "Invalid child $prefix"}
            if($m -eq 'cpu'){
                if($p.mode -ne 0 -or $p.gpu){throw "Expected SIMD $prefix"}
            }elseif(!$p.gpu -or !$p.open_me.accepted -or $p.open_me.pending -or $p.open_me.anchor_errors -or
                     !$p.cdef_gpu.chroma_scores -or $p.cdef_gpu.errors -or !$p.gdf.units -or
                     ($m -like 'anclas*' -and !$p.open_me.anchors)){throw "Missing GPU evidence $prefix"}
            $active=@($j.segments|Where-Object {$_.started_ms -le $part.started_ms -and ($_.started_ms+$_.span_ms) -gt $part.started_ms})
            $peak=[math]::Max($peak,$active.Count)
            $first+=$part.frames
            $packets+=$part.packets
            $gpuFrames+=[long]$p.open_me.frames
            $rank+=[long]$p.open_me.rank_far
        }
        if($first -ne $j.frames -or $packets -ne $j.packets -or $peak -ne $n){throw "Incomplete segment overlap $prefix"}
        $digest=(Get-FileHash "$prefix.ivf").Hash
        if($digests.ContainsKey($m) -and $digests[$m] -ne $digest){throw "Output differs across worker counts $prefix"}
        $digests[$m]=$digest
        $rows+=[pscustomobject]@{mode=$m;round=$i;workers=$n;chunk=$Chunk;lp=$Lp;crf=$q;frames=$first;packets=$packets;
            seconds=$timer.Elapsed.TotalSeconds;fps=$first/$timer.Elapsed.TotalSeconds;bytes=(Get-Item "$prefix.ivf").Length;
            peak=$peak;cores=$j.host_timing.child_cores;wait_ms=$j.host_timing.wait_ms;throttles=$j.memory_throttles;
            gpu_frames=$gpuFrames;rank_far=$rank;deviceGpuAvg=$avg;deviceMiBPeak=$mem;deviceSamples=$valid;deviceMissing=$lost;
            sha256=$digest;video="$prefix.ivf"}
        $rows|Export-Csv "$dir/times.csv"
    }
}
if(((Get-FileHash -LiteralPath $inputs).Hash -join '/') -ne ($hashes.Hash -join '/')){throw 'Input or encoder changed'}
$quality=@{}
foreach($m in 'cpu',$Mode){
    $video="$dir/0-$m-1.ivf"
    & "$PSScriptRoot/av2-quality.ps1" -Decoder $Decoder -FFmpeg $FFmpeg -Source $Source -Video $video -Frames $rows[0].frames -PQ:$PQ|Out-Null
    $quality[$m]=Get-Content "$dir/0-$m-1.quality.json" -Raw|ConvertFrom-Json
}
$summary=foreach($n in $Workers){
    $base=($rows|Where-Object {$_.workers -eq $n -and $_.mode -eq 'cpu'}|Measure-Object seconds -Sum).Sum
    foreach($m in 'cpu',$Mode){
        $total=($rows|Where-Object {$_.workers -eq $n -and $_.mode -eq $m}|Measure-Object seconds -Sum).Sum
        $serial=($rows|Where-Object {$_.workers -eq 1 -and $_.mode -eq $m}|Measure-Object seconds -Sum).Sum
        [pscustomobject]@{workers=$n;mode=$m;rounds=$Rounds;fps=$Rounds*$rows[0].frames/$total;speedupVsSameWorkers=$base/$total;
            speedupVsOwnSerial=$serial/$total;sizeRatio=$quality[$m].bytes/$quality.cpu.bytes;deltaVmaf=$quality[$m].vmaf-$quality.cpu.vmaf}
    }
}
$summary|Export-Csv "$dir/summary.csv"
$summary
