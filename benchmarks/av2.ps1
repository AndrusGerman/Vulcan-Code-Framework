#requires -Version 7.0
param([Parameter(Mandatory)][string]$Directorio,[string]$Avmdec,
      [ValidateRange(1,10)][int]$Repeticiones=3)
$ErrorActionPreference='Stop'
$bin=if(Test-Path "$PSScriptRoot/vkcf.exe"){$PSScriptRoot}else{Join-Path $PSScriptRoot '../bin'}
$ff=if(Test-Path "$bin/ffmpeg.exe"){"$bin/ffmpeg.exe"}else{"$PSScriptRoot/../ffmpeg/bin/ffmpeg.exe"}
if($Avmdec){$Avmdec=(Resolve-Path -LiteralPath $Avmdec).Path}
$dir=(New-Item -ItemType Directory -Path $Directorio).FullName
Push-Location -LiteralPath $dir
try{
    & $ff -v error -f lavfi -i testsrc2=size=640x360:rate=24:duration=2 -pix_fmt yuv420p10le -f yuv4mpegpipe -strict -1 patron.y4m
    if($LASTEXITCODE){throw 'Y4M'}
    $rows=@()
    $hash=$null
    for($i=0;$i -lt $Repeticiones;$i++){
        $modes=@('cpu','auto','vulkan')
        if($i%2){[array]::Reverse($modes)}
        if(!$i){$modes+='auditar'}
        foreach($mode in $modes){
            $n="$mode-$i"
            $t=[Diagnostics.Stopwatch]::StartNew()
            & "$bin/vkcf.exe" --codec av2 patron.y4m "$n.ivf" --segundos 2 --preset 5 --crf 100 --lp 2 --modo $mode --perfil *> "$n.log"
            $t.Stop()
            if($LASTEXITCODE){throw "AV2 $n"}
            $p=Get-Content "$n.json" -Raw|ConvertFrom-Json
            $current=(Get-FileHash "$n.ivf").Hash
            if(!$hash){$hash=$current}
            if($hash -ne $current -or $p.failures -or $p.mismatches){throw "Parity $n"}
            if($mode -eq 'auditar' -and (!$p.audited -or $p.audited -ne $p.eligible)){throw 'Missing audit'}
            if($mode -eq 'vulkan' -and (!$p.gpu_consumed -or $p.gpu_consumed -ne $p.eligible)){throw 'Missing GPU work'}
            if(!$i -and $Avmdec){
                $log=& $Avmdec --summary --noblit "$n.ivf" 2>&1
                if($LASTEXITCODE -or "$log" -notmatch '48 showed frames'){throw "Decode $n"}
            }
            $rows+=[pscustomobject]@{
                run=$i;mode=$mode;seconds=$t.Elapsed.TotalSeconds;fps=48/$t.Elapsed.TotalSeconds
                bytes=(Get-Item "$n.ivf").Length;sha256=$current;gpu=$p.gpu
                evaluated=$p.gpu_regions;consumed=$p.gpu_consumed;audited=$p.audited
                mismatches=$p.mismatches;submits=$p.submit.calls;setup_ms=$p.setup_ms
                worker_wait_ms=$p.worker_wait.ms;simd_ms=$p.simd.ms
            }
        }
    }
    $rows|Export-Csv -NoTypeInformation -Encoding utf8 -Path resultados.csv
    $rows|Group-Object mode|ForEach-Object {
        $seconds=($_.Group|Measure-Object seconds -Sum).Sum
        [pscustomobject]@{mode=$_.Name;passes=$_.Count;fps=48*$_.Count/$seconds}
    }
}finally{Pop-Location}
