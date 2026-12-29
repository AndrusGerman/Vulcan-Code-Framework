#requires -Version 7.0
# Compare actual SVT winners to the earlier Vulkan estimate. A miss is
# a block-level decision, not necessarily a leaf in the final coding tree.
param([Parameter(Mandatory)][string]$Directory,
      [Parameter(Mandatory)][ValidatePattern('^dual[a-z0-9-]*$')][string]$Baseline,
      [ValidateSet(2,4,6,8)][int]$Audit=6)
$ErrorActionPreference='Stop'
$dir=(Resolve-Path -LiteralPath $Directory).Path
$test="$Baseline-dip$Audit"
$rows=Import-Csv -LiteralPath "$dir/times.csv"
foreach($label in $Baseline,$test){
    $result=& "$PSScriptRoot/av2-compare.ps1" -Directories $dir -Mode $label
    if($result.scenes.Count -ne 1){throw 'Missing comparison'}
}
foreach($row in $rows|Where-Object mode -eq $test){
    $control=@($rows|Where-Object {$_.mode -eq $Baseline -and $_.round -eq $row.round})
    if($control.Count -ne 1 -or $row.sha256 -ne $control[0].sha256 -or
       $row.cdefRows -ne $control[0].cdefRows -or $row.cdefSubmits -ne $control[0].cdefSubmits){
        throw 'DIP audit changed bitstream or filter configuration'
    }
    $p=Get-Content -LiteralPath "$dir/$($row.round)-$test.json" -Raw|ConvertFrom-Json
    $d=$p.dip_gpu
    $n=[long]($d.layers|Measure-Object trials -Sum).Sum
    $removed=[long]($d.layers|Measure-Object excluded -Sum).Sum
    $wins=[long]($d.layers|Measure-Object wins -Sum).Sum
    $misses=[long]($d.layers|Measure-Object misses -Sum).Sum
    [pscustomobject]@{
        round=$row.round;cells=$d.checked;errors=$d.errors;trials=$n;excluded=$removed
        excludedShare=$removed/$n;wins=$wins;misses=$misses
        missShare=if($wins){$misses/$wins}else{$null}
        excludedWorkerMs=($d.layers|Measure-Object excluded_worker_ms -Sum).Sum
        sha256=$row.sha256
    }
}
