#requires -Version 7.0
# Isolated digital filter comparison. No encoder throughput is inferred here.
param([Parameter(Mandatory)][string]$OutputDir,
      [string]$Test="$PSScriptRoot/../bin/av2_gdf_test.exe")
$ErrorActionPreference='Stop'
. "$PSScriptRoot/av2-clock.ps1"
$exe=(Resolve-Path -LiteralPath $Test).Path
$dir=(New-Item -ItemType Directory -Path $OutputDir).FullName
$settings=@{
    VK_LOADER_LAYERS_DISABLE='~implicit~'
    VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
    VK_LAYER_VALIDATE_SYNC='1'
    VK_LAYER_SYNCVAL_FULL_VALIDATION='1'
    VK_LOADER_DEBUG='layer'
}
$old=@{}
$since=Get-Date
Assert-Av2Driver ($since.AddMinutes(-10)) $dir 'preflight'
try{
    foreach($k in $settings.Keys){
        $old[$k]=[Environment]::GetEnvironmentVariable($k)
        [Environment]::SetEnvironmentVariable($k,$settings[$k])
    }
    $watch=[VkcfBench.ClockGuard]::new()
    try{
        if($watch.InitialCommitFree -lt 1350MB -or $watch.InitialFree -lt 1250MB){throw 'Insufficient memory'}
        & $exe --4k > "$dir/test.csv" 2> "$dir/validate.log"
        $exit=$LASTEXITCODE
    }finally{
        $watch.Dispose()
        $watch|ConvertTo-Json|Set-Content "$dir/clock.json"
        Start-Sleep -Seconds 2
        Assert-Av2Driver $since $dir 'GDF'
    }
    if($exit -or !$watch.Valid -or
       (Select-String "$dir/validate.log","$dir/test.csv" -Pattern 'VUID|SYNC-HAZARD|Validation Error') -or
       !(Select-String "$dir/validate.log" -SimpleMatch -Pattern 'Inserted device layer "VK_LAYER_KHRONOS_validation"') -or
       !(Select-String "$dir/validate.log" -SimpleMatch -Pattern 'Using "NVIDIA')){
        throw 'Invalid GDF test, device or clock'
    }
    $rows=@(Import-Csv "$dir/test.csv")
    if($rows.Count -ne 20){throw 'Incomplete GDF comparison'}
    for($i=0;$i -lt 20;$i++){
        $r=$rows[$i]
        if($r.distinct -ne [string](($i -shr 1) -band 1) -or $r.order -ne [string]($i%2) -or
            $r.planes -ne [string]((($i -shr 2) -band 1) -bxor ($i%2))){throw 'Unexpected GDF pairing'}
        foreach($key in 'pack_ms','score_ms','apply_ms','total_ms'){
            if(![double]::IsFinite([double]$r.$key) -or [double]$r.$key -le 0){throw "Invalid $key"}
        }
        if([Math]::Abs([double]$r.pack_ms+[double]$r.score_ms+[double]$r.apply_ms-[double]$r.total_ms) -gt 0.001){
            throw 'Inconsistent GDF durations'
        }
    }
    $result=foreach($path in '0','1'){
        $group=@($rows|Where-Object planes -eq $path)
        $data=[ordered]@{planes=[int]$path;samples=$group.Count}
        foreach($key in 'pack_ms','score_ms','apply_ms','total_ms'){
            $v=@($group|ForEach-Object {[double]$_.$key}|Sort-Object)
            $data["median_$key"]=($v[4]+$v[5])/2
        }
        [pscustomobject]$data
    }
    $result|ConvertTo-Json|Set-Content "$dir/medians.json"
    $result
}finally{
    foreach($k in $old.Keys){[Environment]::SetEnvironmentVariable($k,$old[$k])}
}
