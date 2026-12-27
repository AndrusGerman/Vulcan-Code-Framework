param([Parameter(Mandatory)][string]$AV2)
$ErrorActionPreference='Stop'
# Keep git apply rooted in the extracted tarball, including under a parent checkout.
if(!(Test-Path ./libavcodec/codec_id.h) -or (Test-Path ./libavcodec/libsvtav2.c)){throw 'Use pristine FFmpeg 9.0 sources'}
git init --quiet .
if($LASTEXITCODE){throw 'FFmpeg patch workspace'}
foreach($p in Get-ChildItem "$AV2/ffmpeg_plugin/n9.0/*.patch"|Sort-Object Name){
    $tmp=Join-Path (Get-Location) $p.Name
    [IO.File]::WriteAllText($tmp,([IO.File]::ReadAllText($p.FullName).Replace("`r`n","`n")))
    git -c core.autocrlf=false apply --whitespace=nowarn --ignore-space-change $tmp
    if($LASTEXITCODE){throw $p.Name}
}
if(!(Test-Path libavcodec/libsvtav2.c)){throw 'SVT-AV2 patch was skipped'}
$c=Get-Content configure -Raw
$c=$c.Replace('^Microsoft','Microsoft').Replace('require_pkg_config libsvtav2 "svtav2 >= 0.1.0" svt_av2_enc.h svt_av2_enc_init_handle','libsvtav2_extralibs=svtav2.lib').Replace('libvvenc_encoder_deps="libvvenc"','libvkcf_vvc_encoder_extralibs=vkcf.lib'+"`n"+'libvvenc_encoder_deps="libvvenc"')
[IO.File]::WriteAllText((Resolve-Path configure),$c)
foreach($file in 'libavcodec/Makefile','libavcodec/allcodecs.c'){
$t=Get-Content $file -Raw
$line=@($t -split "`n"|Where-Object {$_ -match 'CONFIG_LIBVVENC_ENCODER|ff_libvvenc_encoder;'})[0]
if(!$line){throw $file}
$t=$t.Replace($line,$line.Replace('libvvenc','libvkcf_vvc').Replace('LIBVVENC','LIBVKCF_VVC')+"`n"+$line)
[IO.File]::WriteAllText((Resolve-Path $file),$t)
}
