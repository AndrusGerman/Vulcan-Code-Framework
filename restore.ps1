param([string]$Package)
$ErrorActionPreference='Stop'
$expected='f9e42d2432040ad050c1eb565795d9cba1d263a0a523c2ab7e1b394cd6ed102a'
$uri='https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/autobuild-2026-12-25-12-42/ffmpeg-N-130772-g8f210b5753-win64-lgpl-shared.zip'
$destination=Join-Path $PSScriptRoot 'ffmpeg'
if(Test-Path -LiteralPath $destination){throw "Ya existe $destination"}
if(!$Package){
    $Package=Join-Path $PSScriptRoot 'ffmpeg-pinned.zip'
    if(!(Test-Path -LiteralPath $Package)){Invoke-WebRequest $uri -OutFile $Package}
}
if((Get-FileHash -LiteralPath $Package -Algorithm SHA256).Hash -ne $expected){throw 'SHA-256 incorrecto'}
New-Item -ItemType Directory -Path $destination | Out-Null
tar -xf $Package --strip-components 1 -C $destination
if($LASTEXITCODE -or !(Test-Path "$destination/lib/avformat.lib")){throw 'FFmpeg incompleto'}

