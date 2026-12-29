# Compare displayed pictures. AVM may write 30:1 in the Y4M header for any input.
param([Parameter(Mandatory)][string]$Decoder,[Parameter(Mandatory)][string]$FFmpeg,
      [Parameter(Mandatory)][string]$Source,[Parameter(Mandatory)][string]$Video,
      [Parameter(Mandatory)][int]$Frames,[switch]$PQ)
$ErrorActionPreference='Stop'
$Decoder=(Resolve-Path -LiteralPath $Decoder).Path
$FFmpeg=(Resolve-Path -LiteralPath $FFmpeg).Path
$Source=(Resolve-Path -LiteralPath $Source).Path
$Video=(Resolve-Path -LiteralPath $Video).Path
$result=[IO.Path]::ChangeExtension($Video,'quality.json')
if(Test-Path -LiteralPath $result){throw 'Existing metrics'}
$temp=New-Item -ItemType Directory -Path (Join-Path (Split-Path $Video) ([guid]::NewGuid().ToString('N')))
Push-Location -LiteralPath $temp.FullName
try{
    & $Decoder --summary -t 4 --output-bit-depth=10 -o frames.y4m $Video *> decode.log
    if($LASTEXITCODE -or !(Select-String decode.log -Pattern "(?<!\d)$Frames showed frames")){throw 'AV2 decode count'}
    $common='settb=1/24,setpts=N,format=yuv420p10le,setparams=range=tv'
    $display='null'
    if($PQ){
        $common+=':color_primaries=bt2020:color_trc=smpte2084:colorspace=bt2020nc'
        $display='zscale=w=1920:h=1080:t=linear:npl=100,format=gbrpf32le,zscale=p=bt709,tonemap=tonemap=mobius:desat=0,zscale=t=bt709:m=bt709:r=tv,format=yuv420p10le'
    }
    $graph="[0:v:0]$common,split=2[a][b];[1:v:0]$common,split=2[x][y];[x][a]psnr=shortest=1:stats_file=psnr.txt[p];[y]$display[d];[b]$display[r];[d][r]libvmaf=shortest=1:n_threads=3:model=version=vmaf_v0.6.1:log_fmt=json:log_path=vmaf.json[v]"
    & $FFmpeg -nostdin -nostats -threads 3 -i $Source -i frames.y4m -filter_complex_threads 3 -filter_complex $graph -map '[p]' -map '[v]' -f null NUL *> metrics.log
    if($LASTEXITCODE){throw 'Quality evaluation'}
    $scores=Get-Content vmaf.json -Raw|ConvertFrom-Json
    $psnr=Select-String metrics.log -Pattern 'average:([0-9.]+)'
    if($scores.frames.Count -ne $Frames -or (Get-Content psnr.txt).Count -ne $Frames -or !$psnr){throw 'Incomplete metrics'}
    $data=[ordered]@{frames=$Frames;bytes=(Get-Item $Video).Length;psnr=[double]$psnr.Matches[0].Groups[1].Value;
        detail=$temp.Name;detailHash=(Get-FileHash -LiteralPath 'vmaf.json').Hash;
        vmaf=$scores.pooled_metrics.vmaf.mean;tonemapped1080p=[bool]$PQ;source=$Source;video=$Video}
    $data|ConvertTo-Json |Tee-Object -FilePath $result
    Remove-Item -LiteralPath 'frames.y4m'
}finally{Pop-Location}
