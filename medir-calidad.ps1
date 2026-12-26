function Get-QualityMetrics([string]$Name,[string]$File,[int]$Count,[string]$modelo='vmaf_4k_v0.6.1'){
    # Relative statistics files avoid drive letter escaping in filter graphs.
    $align="trim=end_frame=$Count,settb=1/24,setpts=N,format=yuv420p10le,split=3"
    $graph="[0:v:0]${align}[a][b][c];[1:v:0]${align}[x][y][z];[x][a]psnr=shortest=1:stats_file=$Name.psnr[p];[y][b]ssim=shortest=1:stats_file=$Name.ssim[s];[z][c]libvmaf=shortest=1:n_threads=${Hilos}:model=version=${modelo}:log_fmt=json:log_path=$Name.vmaf.json[v]"
    $ErrorActionPreference='Continue'
    $log=& $ff -hide_banner -nostdin -nostats -ss $Inicio -i $src -i $File -filter_complex $graph -map '[p]' -map '[s]' -map '[v]' -an -f null NUL 2>&1
    $rc=$LASTEXITCODE
    $ErrorActionPreference='Stop'
    $log|ForEach-Object {$_.ToString()}|Set-Content "$Name.ffmpeg.log" -Encoding UTF8
    if($rc){throw "FFmpeg fallo en $Name. Ver $Name.ffmpeg.log"}
    $stats=Get-Content "$Name.vmaf.json" -Raw|ConvertFrom-Json
    if($stats.frames.Count -ne $Count -or (Get-Content "$Name.psnr").Count -ne $Count -or (Get-Content "$Name.ssim").Count -ne $Count){throw "Cuenta distinta en $Name"}
    $text=Get-Content "$Name.ffmpeg.log" -Raw
    if($text -notmatch 'SSIM [^\r\n]*All:([\d.]+)'){throw 'Falta SSIM'}
    $ssim=[double]$Matches[1]
    if($text -notmatch 'PSNR [^\r\n]*average:([\d.]+|inf)'){throw 'Falta PSNR'}
    $psnr=if($Matches[1] -eq 'inf'){'inf'}else{[double]$Matches[1]}
    [pscustomobject]@{VMAF=$stats.pooled_metrics.vmaf.mean;PSNR=$psnr;SSIM=$ssim}
}
