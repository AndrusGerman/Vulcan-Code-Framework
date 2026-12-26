$pool='src/source/Lib/Utilities/NoMallocThreadPool.h'
$code=Get-Content $pool -Raw
$code=$code.Insert($code.IndexOf('  void signalProgress()'),(Get-Content assist.inc -Raw)+"`n")
[IO.File]::WriteAllText((Resolve-Path $pool),$code)
$path='src/source/Lib/EncoderLib/EncSlice.cpp'
$code=Get-Content $path -Raw
$code=$code.Insert($code.IndexOf('encCu.encodeCtu( pic,'),(Get-Content assist-ctu.inc -Raw)+"`n")
[IO.File]::WriteAllText((Resolve-Path $path),$code)
