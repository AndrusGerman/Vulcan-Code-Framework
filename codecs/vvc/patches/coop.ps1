$pool='src/source/Lib/Utilities/NoMallocThreadPool.h'
$code='#include "coop.hpp"'+"`n"+(Get-Content $pool -Raw)
$code=$code.Insert($code.IndexOf('  void signalProgress()'),(Get-Content assist.inc -Raw)+"`n")
[IO.File]::WriteAllText((Resolve-Path $pool),$code)
$impl='src/source/Lib/Utilities/NoMallocThreadPool.cpp'
$s=Get-Content $impl -Raw
$j=$s.IndexOf('  const bool success = task.func(')
$s=$s.Insert($j,"  ::coop::filterPhase=false;`n")
$j=$s.IndexOf('    task.state = WAITING;', $j)
$s=$s.Insert($j,"    if((::coop::adaptive||::coop::sync15) && ::coop::filterPhase)publishFilter(task,!task.readyCheck||task.readyCheck(threadId,task.param));`n")
[IO.File]::WriteAllText((Resolve-Path $impl),$s)
$path='src/source/Lib/EncoderLib/EncSlice.cpp'
$code=Get-Content $path -Raw
foreach($state in 'LF_VER','LF_HOR'){
 $needle="processStates[ ctuRsAddr ] = $state;"
 $code=$code.Replace($needle,"$needle ::coop::filterPhase=true;")
}
$code=$code.Insert($code.IndexOf('encCu.encodeCtu( pic,'),(Get-Content assist-ctu.inc -Raw)+"`n")
[IO.File]::WriteAllText((Resolve-Path $path),$code)
