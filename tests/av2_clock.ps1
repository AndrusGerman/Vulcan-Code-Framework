#requires -Version 7.0
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../benchmarks/av2-clock.ps1"
$dir=New-Item -ItemType Directory -Path ([IO.Path]::Combine([IO.Path]::GetTempPath(),[guid]::NewGuid().ToString()))
try {
    $valid='1,True,270,0'
    $header='powerLine,timingValid,watchdogGapMs,suspendedMs'
    foreach($case in $valid,'1,False,270,0','1,True,5000,0','1,True,250,1000','0,True,270,0','1,True,,','1,True,NaN,0'){
        $header,$valid,$case | Set-Content "$dir/times.csv"
        $ok=$true
        try {Assert-Av2Timing $dir} catch {$ok=$false}
        if($ok -ne ($case -eq $valid)){throw "Clock check $case"}
    }
    $header,$valid | Set-Content "$dir/times.csv"
    '{}' | Set-Content "$dir/timing-invalid.json"
    $ok=$true
    try {Assert-Av2Timing $dir} catch {$ok=$false}
    if($ok){throw 'Manual invalidation ignored'}
    'Clock tests passed'
} finally {
    Remove-Item -LiteralPath "$dir/times.csv","$dir/timing-invalid.json" -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $dir
}
