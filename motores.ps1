# Run in a second terminal during a conversion. No administrator rights required
# on machines where the current user can read performance counters.
[CmdletBinding()]
param([int]$ProcessId=0,[ValidateRange(2,3600)][int]$Seconds=30,[string]$Csv='')
$ErrorActionPreference='Stop'
if(!$ProcessId){
    $list=@(Get-Process -Name vulkanvvc -ErrorAction SilentlyContinue)
    if($list.Count -ne 1){throw 'Inicia una conversion o especifica -ProcessId con el PID de vulkanvvc.'}
    $ProcessId=$list[0].Id
}
$p=Get-Process -Id $ProcessId
if($p.ProcessName -ne 'vulkanvvc'){throw 'El proceso debe ser vulkanvvc.'}
if($Csv -and (Test-Path -LiteralPath $Csv)){throw 'Usa un CSV nuevo.'}
$path="\GPU Engine(*)\Utilization Percentage"
$timer=[Diagnostics.Stopwatch]::StartNew()
$data=[Collections.Generic.List[object]]::new()
while(!$p.HasExited -and $timer.Elapsed.TotalSeconds -lt $Seconds){
    $start=$timer.Elapsed.TotalSeconds
    $sample=Get-Counter -Counter $path -ErrorAction SilentlyContinue
    foreach($c in $sample.CounterSamples){
        if($c.InstanceName -notlike "pid_${ProcessId}_*" -or $c.Status -gt 1){continue}
        $row=[pscustomobject]@{hora=$sample.Timestamp.ToString('HH:mm:ss');motor=$c.InstanceName;porcentaje=[math]::Round($c.CookedValue,3)}
        $data.Add($row)
        if($row.porcentaje -gt 0){Write-Output $row}
    }
    if($timer.Elapsed.TotalSeconds-$start -lt 0.5){Start-Sleep -Milliseconds 500}
}
if(!$data.Count){throw 'No hubo muestras. Comprueba los permisos, la duracion y los nombres de contadores GPU de Windows.'}
if($Csv){
    $file=[IO.File]::Open($Csv,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write)
    try{
        $lines=$data|ConvertTo-Csv -NoTypeInformation
        $bytes=[Text.Encoding]::UTF8.GetBytes(($lines -join [Environment]::NewLine))
        $file.Write($bytes,0,$bytes.Length)
    }finally{$file.Dispose()}
}
