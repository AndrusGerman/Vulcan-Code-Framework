#requires -Version 7.0
# Compare an audit with an unmodified hybrid in the same benchmark loop.
param([Parameter(Mandatory)][string]$Directory,
      [Parameter(Mandatory)][ValidatePattern('^dual[a-z0-9-]*$')][string]$Baseline,
      [ValidateSet(2,4,6,8)][int]$Audit=8)
$ErrorActionPreference='Stop'
$dir=(Resolve-Path -LiteralPath $Directory).Path
$test="$Baseline-tx$Audit"
$rows=Import-Csv -LiteralPath "$dir/times.csv"
foreach($label in $Baseline,$test){
    # Verifies IVF, matching metrics, unchanged profiles and clock evidence.
    $report=& "$PSScriptRoot/av2-compare.ps1" -Directories $dir -Mode $label
    if($report.scenes.Count -ne 1){throw 'Missing comparison'}
}
foreach($row in $rows|Where-Object mode -eq $test){
    $control=@($rows|Where-Object {$_.mode -eq $Baseline -and $_.round -eq $row.round})
    if($control.Count -ne 1 -or $row.sha256 -ne $control[0].sha256 -or
       $row.cdefRows -ne $control[0].cdefRows -or $row.cdefSubmits -ne $control[0].cdefSubmits){
        throw 'Transform audit altered bitstream or filter configuration'
    }
    $file=Join-Path $dir "$($row.round)-$test.json"
    $p=Get-Content -LiteralPath $file -Raw|ConvertFrom-Json
    $t=$p.tx_gpu
    $size=$report.scenes[0].geometry.Split('x')
    $tiles=[Math]::Ceiling([int]$size[0]/64)*[Math]::Ceiling([int]$size[1]/64)
    if($t.checked -ne 16*$tiles*$t.frames){throw 'Incomplete transform coverage'}
    $match=$t.strict.worker_ms+$t.matched.worker_ms
    $all=$match+$t.other_inter.worker_ms+$t.intra.worker_ms
    if($all -le 0){throw 'No RD timing available'}
    [pscustomobject]@{round=$row.round;frames=$t.frames;cells=$t.checked;errors=$t.errors;
        matchMs=$match;stageMs=$all;matchShare=$match/$all;
        matchedCalls=$t.strict.calls+$t.matched.calls;sha256=$row.sha256}
}
