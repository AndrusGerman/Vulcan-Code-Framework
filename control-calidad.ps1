function Select-QualityRoute([string]$Base,[string]$Candidate,[double]$Limit=0.5,[double]$WindowLimit=1.5){
    $a=(Get-Content -LiteralPath "$Base.vmaf.json" -Raw|ConvertFrom-Json).frames
    $b=(Get-Content -LiteralPath "$Candidate.vmaf.json" -Raw|ConvertFrom-Json).frames
    if(!$a.Count -or $a.Count -ne $b.Count){throw 'VMAF incompatible'}
    $sum=0.0;$window=0.0;$worst=[double]::NegativeInfinity;$loss=New-Object 'double[]' $a.Count
    $windows=New-Object 'System.Collections.Generic.List[double]'
    $span=[math]::Min(24,$a.Count)
    for($k=0;$k -lt $a.Count;$k++){
        if($null -eq $a[$k].metrics.vmaf -or $null -eq $b[$k].metrics.vmaf -or
           $a[$k].frameNum -ne $k -or $b[$k].frameNum -ne $k){throw "VMAF incompleto en $k"}
        $diff=[double]$a[$k].metrics.vmaf-[double]$b[$k].metrics.vmaf
        if([double]::IsNaN($diff) -or [double]::IsInfinity($diff)){throw 'VMAF invalido'}
        $sum+=$diff;$window+=$diff;$loss[$k]=$diff
        if($k -ge $span){$window-=$loss[$k-$span]}
        if($k+1 -ge $span){$windows.Add($window/$span);$worst=[math]::Max($worst,$window/$span)}
    }
    $mean=$sum/$a.Count
    $ok=$mean -le $Limit -and $worst -le $WindowLimit
    [pscustomobject]@{Ventanas=$windows.ToArray();Aceptado=$ok;PerdidaMedia=$mean;PeorVentana=$worst;Limite=$Limit;LimiteVentana=$WindowLimit;Elegido=if($ok){"$Candidate.mkv"}else{"$Base.mkv"}}
}
