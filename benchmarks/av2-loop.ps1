#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$OutputDir,
    [Parameter(Mandatory)][string]$Decoder,
    [string]$FFmpeg="$PSScriptRoot/../ffmpeg/bin/ffmpeg.exe",
    [string]$Encoder="$PSScriptRoot/../bin/vkcf.exe",
    [ValidateRange(0,255)][int]$Crf=130,
    [ValidateRange(0,6)][int]$Lp=0,
    [switch]$FrameApi,
    [switch]$MiniGop16,
    [ValidateRange(1,10)][int]$Rounds=3,
    [string[]]$Modes=@('gdf','fusion','ritmo','turbo'),
    [ValidateRange(0,1048576)][int]$MinFreeCommitMiB=0,
    [ValidateRange(0,1048576)][int]$MinFreeRamMiB=0,
    [switch]$Nvidia,
    [switch]$PQ,
    [ValidateRange(-1,255)][int]$ReferenceCrf=-1,
    [ValidateRange(0,3600)][int]$MemoryWaitSeconds=0
)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/av2-clock.ps1"
. "$PSScriptRoot/av2-review.ps1"
if($env:VKCF_AV2_WORKER_STORAGE -and ($env:VKCF_AV2_WORKER_STORAGE -notmatch '^[01]\z' -or
    ($env:VKCF_AV2_WORKER_STORAGE -eq '1' -and ($env:VKCF_AV2_FRAME_STORAGE -ne '1' -or $env:VKCF_AV2_MAPPED -ne '1')))){
    throw 'Worker storage requires mapped frame tables'
}
Assert-Av2LoopInputs $Modes $env:VKCF_AV2_MI_LAYOUT $env:VKCF_AV2_FRAME_STORAGE $env:VKCF_AV2_MAPPED
if($env:VKCF_AV2_CDEF_ISOLATE -and $env:VKCF_AV2_CDEF_ISOLATE -ne '0'){throw 'CDEF isolation is diagnostic only'}
if($env:VKCF_AV2_DIAGNOSTIC -eq '1'){throw 'Device tracing is diagnostic only'}
if($env:VKCF_AV2_CDEF_FUSED -and $env:VKCF_AV2_CDEF_FUSED -notmatch '^[0-8]\z'){throw 'Expected CDEF batch 0 to 8'}
if($env:VKCF_AV2_CDEF_COMPACT -and $env:VKCF_AV2_CDEF_COMPACT -notmatch '^[01]\z'){throw 'Expected CDEF compact 0 or 1'}
if([int]$env:VKCF_AV2_CDEF_COMPACT -and ![int]$env:VKCF_AV2_CDEF_FUSED){throw 'Compact CDEF requires a fused batch'}
if($env:VKCF_AV2_CDEF_STAGE -and $env:VKCF_AV2_CDEF_STAGE -notmatch '^[012]\z'){throw 'CDEF staging must be 0, 1 or 2'}
if($env:VKCF_AV2_CDEF_STAGE -eq '2' -and ![int]$env:VKCF_AV2_CDEF_FUSED){throw 'Streaming requires fused CDEF'}
$initialPowerLine=$null
$initialScheme=$null
$invalid=@()
$Source=(Resolve-Path -LiteralPath $Source).Path
$Decoder=(Resolve-Path -LiteralPath $Decoder).Path
$FFmpeg=(Resolve-Path -LiteralPath $FFmpeg).Path
$Encoder=(Resolve-Path -LiteralPath $Encoder).Path
$dir=(New-Item -ItemType Directory -Path $OutputDir).FullName
if('cpu-reference' -in $Modes){throw 'Use -ReferenceCrf to add the extra CPU control'}
$test=@('cpu')+$Modes
$extraCpu=$ReferenceCrf -ge 0 -and $ReferenceCrf -ne $Crf
if($extraCpu){$test+='cpu-reference'}
$referenceDigest=$null
if(($test|Sort-Object -Unique).Count -ne $test.Count){throw 'Repeated mode'}
$rows=@()
$metrics=@{}
$cpuDigest=$null
$precisionDigest=$null
$anchorDigest=$null
$flowDigest=$null
if($Nvidia){$smi=(Get-Command nvidia-smi.exe -ErrorAction Stop).Source}
$transport=if($FrameApi){'vkcf-av2-frames.dll'}else{'vkcf-ffmpeg.exe'}
$frameArgs=@(if($FrameApi){'--av2-frames'})
Get-FileHash -LiteralPath $Encoder,(Join-Path (Split-Path $Encoder) 'vkcf.dll'),(Join-Path (Split-Path $Encoder) $transport),$Source |
    Select-Object Hash,Path|ConvertTo-Json|Set-Content "$dir/inputs.json"
for($round=0;$round -lt $Rounds;$round++){
    if($round){[array]::Reverse($test)}
    foreach($label in $test){
        $mode=$label
        $priorDirect=$env:VKCF_AV2_CDEF_DIRECT
        $direct=0
        if($mode -match '^(.+(?:-rank17-contest5-angle1-key[13](?:-stop(?:[57]|9-final[1357]|(?:9|1[13])(?:-warp[013])?))?|-rank17-contest5-angle1-key3-stop13-warp0-(?:margin[1357]|fan[135])))-direct([12])$'){
            $mode=$Matches[1]
            $direct=[int]$Matches[2]
        }
        $priorIntraGate=$env:VKCF_AV2_INTRA_GATE
        $priorFan=$env:VKCF_AV2_FAN
        $priorPhase=$env:VKCF_AV2_PHASE
        $priorMargin=$env:VKCF_AV2_MARGIN
        $priorScout=$env:VKCF_AV2_SCOUT
        $priorTF=$env:VKCF_AV2_TF_PROFILE
        $priorRoot=$env:VKCF_AV2_ROOT
        $priorRay=$env:VKCF_AV2_RAY
        $priorOrigin=$env:VKCF_AV2_ORIGIN
        $priorQuota=$env:VKCF_AV2_QUOTA
        $branch=Get-Av2BranchMode $mode
        $mode=$branch.base
        $intraGate=$branch.intra
        $fan=$branch.fan
        $quota=$branch.quota
        $margin=$branch.margin
        $scout=$branch.scout
        $origin=$branch.origin
        $ray=$branch.ray
        $rootMode=$branch.root
        $phase=$branch.phase
        $priorCache=$env:VKCF_AV2_WARP_CACHE
        $warpCache=-1
        if($mode -match '^(.+-rank17-contest5-angle1-key[13]-stop(?:9|1[13]))-warp([0-4])$'){
            $mode=$Matches[1]
            $warpCache=[int]$Matches[2]
        }
        $priorFinal=$env:VKCF_AV2_FINAL
        $finalMode=0
        if($mode -match '^(.+-rank17-contest5-angle1-key3-stop9)-final([1-8])$'){
            $mode=$Matches[1]
            $finalMode=[int]$Matches[2]
        }
        $priorStop=$env:VKCF_AV2_STOP
        $stopMode=0
        if($mode -match '^(.+-rank17-contest5-angle1-key[13])-stop([1-9]|1[0-4])$'){
            $mode=$Matches[1]
            $stopMode=[int]$Matches[2]
        }
        $priorSeed=$env:VKCF_AV2_SEED
        $seedMode=0
        if($mode -match '^(.+-rank17-contest5-angle1-key[13])-seed([1-6])$'){
            $mode=$Matches[1]
            $seedMode=[int]$Matches[2]
        }
        $priorEarly=$env:VKCF_AV2_EARLY_REF
        $earlyMode=0
        if($mode -match '^(.+-rank17-contest[13579]-angle1-key[13])-early([1-4])$'){
            $mode=$Matches[1]
            $earlyMode=[int]$Matches[2]
        }
        $priorKeyAngle=$env:VKCF_AV2_KEY_ANGLE
        $keyAngleMode=0
        if($mode -match '^(.+-contest[13579]-angle1)-key([1-4])$'){
            $mode=$Matches[1]
            $keyAngleMode=[int]$Matches[2]
        }
        $priorAngle=$env:VKCF_AV2_ANGLE
        $angleMode=0
        if($mode -match '^(.+-contest[13579])-angle([1-4])$'){
            $mode=$Matches[1]
            $angleMode=[int]$Matches[2]
        }
        $priorContest=$env:VKCF_AV2_CONTEST
        $contestMode=0
        if($mode -match '^(dual(?:-flujo)?(?:-[a-z0-9]+)*)-contest([1-9]|10)$'){
            $mode=$Matches[1]
            $contestMode=[int]$Matches[2]
        }
        $priorTip8=$env:VKCF_AV2_TIP8
        $tip8Mode=0
        if($mode -match '^(dual(?:-flujo)?(?:-[a-z0-9]+)*)-tip8x([12])$'){
            $mode=$Matches[1]
            $tip8Mode=[int]$Matches[2]
        }
        $priorRmv=$env:VKCF_AV2_RMV
        $rmvMode=0
        if($mode -match '^(dual(?:-flujo)?(?:-[a-z0-9]+)*)-rmv([1-4])$'){
            $mode=$Matches[1]
            $rmvMode=[int]$Matches[2]
        }
        $priorDip=$env:VKCF_AV2_DIP
        $dipMode=0
        if($mode -match '^(dual(?:-flujo)?(?:-[a-z0-9]+)*)-dip([1-8])$'){
            $mode=$Matches[1]
            $dipMode=[int]$Matches[2]
        }
        $priorTx=$env:VKCF_AV2_TX
        $txMode=0
        if($mode -match '^(dual(?:-flujo)?(?:-[a-z0-9]+)*)-tx([1-8])$'){
            $mode=$Matches[1]
            $txMode=[int]$Matches[2]
        }
        $priorRank=$env:VKCF_AV2_RANK
        $rankMode=0
        if($mode -match '^(dual(?:-flujo)?(?:-[a-z0-9]+)*)-rank([1-9]|1[0-8])$'){
            $mode=$Matches[1]
            $rankMode=[int]$Matches[2]
        }
        $priorReview=$env:VKCF_AV2_REVIEW
        $reviewMode=0
        if($mode -match '^(dual(?:-flujo)?(?:-[a-z0-9]+)*)-review([1-6])$'){
            $mode=$Matches[1]
            $reviewMode=[int]$Matches[2]
        }
        $priorCoherence=$env:VKCF_AV2_COHERENCE
        $coherenceMode=0
        if($mode -match '^(dual(?:-flujo)?(?:-[a-z0-9]+)*)-cohere([1-3])$'){
            $mode=$Matches[1]
            $coherenceMode=[int]$Matches[2]
        }
        $priorRestore=$env:VKCF_AV2_RESTORE
        $restoreMode=0
        if($mode -match '^(dual(?:-flujo)?(?:-[a-z0-9]+)*)-restore([1-4])$'){
            $mode=$Matches[1]
            $restoreMode=[int]$Matches[2]
        }
        $priorGate=$env:VKCF_AV2_GATE
        $gateMode=0
        if($mode -match '^(dual(?:-flujo)?-local[13](?:-[a-z0-9]+)*)-gate([1-4])$'){
            $mode=$Matches[1]
            $gateMode=[int]$Matches[2]
        }
        $priorTpl=$env:VKCF_AV2_TPL
        $tplMode=0
        if($mode -match '^(dual(?:-flujo)?(?:-[a-z0-9]+)*)-tpl([1-8])$'){
            $mode=$Matches[1]
            $tplMode=[int]$Matches[2]
        }
        $priorSplit=$env:VKCF_AV2_SPLIT
        $splitMode=0
        if($mode -match '^(dual(?:-flujo)?-local[13](?:-[a-z0-9]+)*)-split([1-4])$'){
            $mode=$Matches[1]
            $splitMode=[int]$Matches[2]
        }
        $priorPlan=$env:VKCF_AV2_PLAN
        $planMode=0
        if($mode -match '^(dual(?:-flujo)?-local[13](?:-[a-z0-9]+)*)-plan([1-4])$'){
            $mode=$Matches[1]
            $planMode=[int]$Matches[2]
        }
        $priorRd=$env:VKCF_AV2_RD
        $rdMode=0
        if($mode -match '^(dual(?:-flujo)?(?:-[a-z0-9]+)*)-rd([12])$'){
            $mode=$Matches[1]
            $rdMode=[int]$Matches[2]
        }
        $priorFit=$env:VKCF_AV2_FIT
        $fitMode=0
        if($mode -match '^(dual(?:-flujo)?(?:-[a-z0-9]+)*)-fit([1-4])$'){
            $mode=$Matches[1]
            $fitMode=[int]$Matches[2]
        }
        $priorMoments=$env:VKCF_AV2_MOMENTS
        $momentsMode=0
        if($mode -match '^(dual(?:-flujo)?(?:-local[13])?-tip[13]-recon[1357](?:-[a-z0-9]+)*)-moments([12])$'){
            $mode=$Matches[1]
            $momentsMode=[int]$Matches[2]
        }
        $priorMosaic=$env:VKCF_AV2_MOSAIC
        $mosaicMode=0
        if($mode -match '^(dual(?:-flujo)?-local[13](?:-[a-z0-9]+)*)-mosaic([1-4])$'){
            $mode=$Matches[1]
            $mosaicMode=[int]$Matches[2]
        }
        $priorLr=$env:VKCF_AV2_LR
        $lrMode=0
        if($mode -match '^(dual(?:-flujo)?(?:-local[13])?(?:-tip[13](?:-recon[1357])?)?(?:-budget(?:[13579]|1[13579]|2[13579]))?(?:-rows[2-8])?)-lr([1-4])$'){
            $mode=$Matches[1]
            $lrMode=[int]$Matches[2]
        }
        $priorRows=$env:VKCF_AV2_ROWS
        $priorRowsAudit=$env:VKCF_AV2_ROWS_AUDIT
        $workers=0
        if($mode -match '^(dual(?:-flujo)?(?:-local[13])?(?:-tip[13](?:-recon[1357])?)?(?:-budget(?:[13579]|1[13579]|2[13579]))?)-rows([2-8])$'){
            $mode=$Matches[1]
            $workers=[int]$Matches[2]
        }
        $priorBudget=$env:VKCF_AV2_BUDGET
        $budgetMode=0
        if($mode -match '^(dual(?:-flujo)?-local[13](?:-tip[13](?:-recon[1357])?)?)-budget([1-7]|9|1[13579]|2[13579])$'){
            $mode=$Matches[1]
            $budgetMode=[int]$Matches[2]
        }
        $priorRecon=$env:VKCF_AV2_RECON
        $reconMode=0
        if($mode -match '^(dual(?:-flujo)?(?:-local[1-4])?-tip[13])-recon([1-8])$'){
            $mode=$Matches[1]
            $reconMode=[int]$Matches[2]
        }
        $priorTip=$env:VKCF_AV2_TIP
        $tipMode=0
        if($mode -match '^(dual(?:-flujo)?(?:-local[1-4])?)-tip([1234])$'){
            $mode=$Matches[1]
            $tipMode=[int]$Matches[2]
        }elseif($mode -in 'dual','dual-flujo' -or $mode -match '^dual(?:-flujo)?-local'){
            $tipMode=[int]$priorTip
        }
        $priorLocal=$env:VKCF_AV2_LOCAL
        $localMode=[int]$priorLocal
        if($mode -match '^(dual(?:-flujo)?)-local([1-4])$'){
            $mode=$Matches[1]
            $localMode=[int]$Matches[2]
        }
        if($mode -notmatch '^[a-z0-9-]+$'){throw 'Invalid mode'}
        $runMode=if($mode -eq 'cpu-reference'){'cpu'}else{$mode}
        $runCrf=if($mode -eq 'cpu-reference'){$ReferenceCrf}else{$Crf}
        $prefix=Join-Path $dir "$round-$label"
        $admissionMs=0
        $admission=if($MemoryWaitSeconds -and ($MinFreeCommitMiB -or $MinFreeRamMiB)){[Diagnostics.Stopwatch]::StartNew()}
        $driverSince=$null
        $sensor=$null
        $clockGuard=$null
        $validSamples=$null
        $invalidSamples=$null
        $avg=$null
        $peak=$null
        $mem=$null
        try {
            $env:VKCF_AV2_FINAL="$finalMode"
            $env:VKCF_AV2_PHASE="$phase"
            $env:VKCF_AV2_MARGIN="$margin"
            $env:VKCF_AV2_SCOUT="$scout"
            $env:VKCF_AV2_ORIGIN="$origin"
            $env:VKCF_AV2_RAY="$ray"
            $env:VKCF_AV2_TF_PROFILE="$($branch.filter)"
            $env:VKCF_AV2_ROOT="$rootMode"
            $env:VKCF_AV2_QUOTA="$quota"
            $env:VKCF_AV2_FAN="$fan"
            $env:VKCF_AV2_INTRA_GATE="$intraGate"
            $env:VKCF_AV2_WARP_CACHE=if($warpCache -ge 0){"$warpCache"}else{$null}
            $env:VKCF_AV2_STOP="$stopMode"
            $env:VKCF_AV2_CDEF_DIRECT="$direct"
            $env:VKCF_AV2_SEED="$seedMode"
            $env:VKCF_AV2_EARLY_REF="$earlyMode"
            $env:VKCF_AV2_KEY_ANGLE="$keyAngleMode"
            $env:VKCF_AV2_ANGLE="$angleMode"
            $env:VKCF_AV2_CONTEST="$contestMode"
            $env:VKCF_AV2_TIP8="$tip8Mode"
            $env:VKCF_AV2_RMV="$rmvMode"
            $env:VKCF_AV2_DIP="$dipMode"
            $env:VKCF_AV2_TX="$txMode"
            $env:VKCF_AV2_RANK="$rankMode"
            $env:VKCF_AV2_REVIEW="$reviewMode"
            $env:VKCF_AV2_COHERENCE="$coherenceMode"
            $env:VKCF_AV2_RESTORE="$restoreMode"
            $env:VKCF_AV2_GATE="$gateMode"
            $env:VKCF_AV2_TPL="$tplMode"
            $env:VKCF_AV2_SPLIT="$splitMode"
            $env:VKCF_AV2_PLAN="$planMode"
            $env:VKCF_AV2_RD="$rdMode"
            $env:VKCF_AV2_FIT="$fitMode"
            $env:VKCF_AV2_MOMENTS="$momentsMode"
            $env:VKCF_AV2_MOSAIC="$mosaicMode"
            $env:VKCF_AV2_LR="$lrMode"
            $env:VKCF_AV2_ROWS="$workers"
            $env:VKCF_AV2_ROWS_AUDIT='0'
            $env:VKCF_AV2_BUDGET="$budgetMode"
            $env:VKCF_AV2_RECON="$reconMode"
            $env:VKCF_AV2_TIP="$tipMode"
            $env:VKCF_AV2_LOCAL="$localMode"
            # Memory can dip between the probe and the actual launch. Reuse
            # only the unused admission budget. Restart telemetry so samples
            # from the wait do not enter the measured interval.
            do{
                if($admission){
                    do{
                        $probe=[VkcfBench.ClockGuard]::new()
                        try{
                            $ready=$probe.InitialCommitFree -ge 1MB*[long]$MinFreeCommitMiB -and
                                   $probe.InitialFree -ge 1MB*[long]$MinFreeRamMiB
                        }finally{$probe.Dispose()}
                        $left=1000*$MemoryWaitSeconds-$admission.ElapsedMilliseconds
                        if($ready -or $left -le 0){break}
                        Start-Sleep -Milliseconds ([int][math]::Min([long]1000,$left))
                    }while($true)
                    $admissionMs=$admission.ElapsedMilliseconds
                }
                if($Nvidia){
                    $sensor=Start-Process -WindowStyle Hidden -FilePath $smi -ArgumentList @(
                        '--query-gpu=utilization.gpu,memory.used,temperature.gpu,power.draw',
                        '--format=csv,noheader,nounits','-i','0','-lms','500') -RedirectStandardOutput "$prefix.gpu.csv" -RedirectStandardError "$prefix.gpu.err" -PassThru
                    if(!$driverSince){$driverSince=Get-Date}
                }
                $clockGuard=[VkcfBench.ClockGuard]::new()
                if(!$admission -or ($clockGuard.InitialCommitFree -ge 1MB*[long]$MinFreeCommitMiB -and
                    $clockGuard.InitialFree -ge 1MB*[long]$MinFreeRamMiB)){break}
                $left=1000*$MemoryWaitSeconds-$admission.ElapsedMilliseconds
                if($left -le 0){break}
                $clockGuard.Dispose()
                $clockGuard=$null
                if($sensor){
                    if(!$sensor.HasExited){$sensor.Kill()}
                    $sensor.WaitForExit()
                    $sensor.Dispose()
                    $sensor=$null
                }
                Start-Sleep -Milliseconds ([int][Math]::Min([long]1500,$left))
                $admissionMs=$admission.ElapsedMilliseconds
            }while($true)
            if($clockGuard.InitialCommitFree -lt 1MB*[long]$MinFreeCommitMiB -or
               $clockGuard.InitialFree -lt 1MB*[long]$MinFreeRamMiB){
                $state=[pscustomobject]@{mode=$label;round=$round;admissionMs=$admissionMs;
                    freeCommitMiB=$clockGuard.InitialCommitFree/1MB;freeRamMiB=$clockGuard.InitialFree/1MB;
                    requiredCommitMiB=$MinFreeCommitMiB;requiredRamMiB=$MinFreeRamMiB}
                $state|ConvertTo-Json|Set-Content -LiteralPath "$dir/memory-incomplete.json"
                throw "Memoria insuficiente antes de $prefix. Se conserva la serie incompleta."
            }
            $watch=[Diagnostics.Stopwatch]::StartNew()
            $gopArgs=if($MiniGop16){@('--mini-gop','16')}else{@()}
            & $Encoder --codec av2 $Source "$prefix.ivf" --segundos 0 --modo $runMode --lp $Lp --crf $runCrf --preset 5 --perfil @gopArgs @frameArgs *> "$prefix.log"
            $watch.Stop()
            if($LASTEXITCODE){
                $rc=$LASTEXITCODE
                $clockGuard.Dispose()
                [pscustomobject]@{mode=$label;round=$round;exitCode=$rc;hex=('0x{0:X8}' -f $rc)
                    elapsedMs=$watch.ElapsedMilliseconds;clock=$clockGuard} |
                    ConvertTo-Json -Depth 4 | Set-Content -LiteralPath "$prefix.failed.json"
                $clockGuard=$null
                throw "Encode $prefix ($rc)"
            }
        }finally{
            $env:VKCF_AV2_FINAL=$priorFinal
            $env:VKCF_AV2_PHASE=$priorPhase
            $env:VKCF_AV2_MARGIN=$priorMargin
            $env:VKCF_AV2_SCOUT=$priorScout
            $env:VKCF_AV2_ORIGIN=$priorOrigin
            $env:VKCF_AV2_RAY=$priorRay
            $env:VKCF_AV2_TF_PROFILE=$priorTF
            $env:VKCF_AV2_ROOT=$priorRoot
            $env:VKCF_AV2_QUOTA=$priorQuota
            $env:VKCF_AV2_FAN=$priorFan
            $env:VKCF_AV2_INTRA_GATE=$priorIntraGate
            $env:VKCF_AV2_WARP_CACHE=$priorCache
            $env:VKCF_AV2_STOP=$priorStop
            $env:VKCF_AV2_CDEF_DIRECT=$priorDirect
            $env:VKCF_AV2_SEED=$priorSeed
            $env:VKCF_AV2_EARLY_REF=$priorEarly
            $env:VKCF_AV2_KEY_ANGLE=$priorKeyAngle
            $env:VKCF_AV2_ANGLE=$priorAngle
            $env:VKCF_AV2_CONTEST=$priorContest
            $env:VKCF_AV2_TIP8=$priorTip8
            $env:VKCF_AV2_RMV=$priorRmv
            $env:VKCF_AV2_DIP=$priorDip
            $env:VKCF_AV2_TX=$priorTx
            $env:VKCF_AV2_RANK=$priorRank
            $env:VKCF_AV2_REVIEW=$priorReview
            $env:VKCF_AV2_COHERENCE=$priorCoherence
            $env:VKCF_AV2_RESTORE=$priorRestore
            $env:VKCF_AV2_GATE=$priorGate
            $env:VKCF_AV2_TPL=$priorTpl
            $env:VKCF_AV2_SPLIT=$priorSplit
            $env:VKCF_AV2_PLAN=$priorPlan
            $env:VKCF_AV2_RD=$priorRd
            $env:VKCF_AV2_FIT=$priorFit
            $env:VKCF_AV2_MOMENTS=$priorMoments
            $env:VKCF_AV2_MOSAIC=$priorMosaic
            $env:VKCF_AV2_LR=$priorLr
            $env:VKCF_AV2_ROWS=$priorRows
            $env:VKCF_AV2_ROWS_AUDIT=$priorRowsAudit
            $env:VKCF_AV2_BUDGET=$priorBudget
            $env:VKCF_AV2_RECON=$priorRecon
            $env:VKCF_AV2_TIP=$priorTip
            $env:VKCF_AV2_LOCAL=$priorLocal
            if($clockGuard){$clockGuard.Dispose()}
            if($sensor){
                if(!$sensor.HasExited){$sensor.Kill()}
                $sensor.WaitForExit()
                $sensor.Dispose()
            }
            if($null -ne $driverSince){Assert-Av2Driver $driverSince $dir $label}
        }
        if($null -eq $initialPowerLine){$initialPowerLine=$clockGuard.PowerLine}
        if($null -eq $initialScheme){$initialScheme=$clockGuard.Scheme}
        $timingValid=$clockGuard.Valid -and $initialPowerLine -eq $clockGuard.PowerLine -and $initialScheme -eq $clockGuard.Scheme
        if(!$timingValid){
            $invalid+=[pscustomobject]@{mode=$label;round=$round;initialLine=$initialPowerLine;initialScheme=$initialScheme;clock=$clockGuard}
            $invalid|ConvertTo-Json -Depth 4|Set-Content "$dir/timing-invalid.json"
        }
        if($Nvidia){
            $deviceRows=@(Import-Csv "$prefix.gpu.csv" -Header 'gpu','memory','temp','watts')
            $samples=@($deviceRows|Where-Object {$_.gpu -match '^\s*\d+$' -and $_.memory -match '^\s*\d+$'})
            $validSamples=$samples.Count
            $invalidSamples=$deviceRows.Count-$validSamples
            if($samples.Count){
                $g=$samples|Measure-Object gpu -Average -Maximum
                $avg=$g.Average
                $peak=$g.Maximum
                $mem=($samples|Measure-Object memory -Maximum).Maximum
            }
        }
        $p=Get-Content "$prefix.json" -Raw|ConvertFrom-Json
        # SVT schedules no extra mini-GOP at LP 1..3. Policy 2 still
        # defers reconstructions, validated separately below. Keep LP 0 strict.
        $nativeSmallPool=$Lp -in 1,2,3 -and $env:VKCF_AV2_POOLS -eq '2' -and
            $p.pools.policy -eq 2 -and $p.pools.removed.count -eq 0 -and
            (Select-String -LiteralPath "$prefix.log" -Pattern "Level of Parallelism:\s+$Lp\s*$" -Quiet)
        if($env:VKCF_AV2_POOLS -in '1','2','3' -and !$nativeSmallPool -and ![int]$p.pools.removed.count){
            throw "Requested pool reduction was not active for $prefix"
        }
        if($MiniGop16 -and ($p.host_timing.requested_mini_gop -ne 16 -or
            !(Select-String -LiteralPath "$prefix.log" -Pattern 'mini-gop size.*:\s*\d+\s*/\s*16\s*/'))){
            throw "Compact mini-GOP not confirmed for $prefix"
        }
        Assert-Av2Storage $p ([int]($env:VKCF_AV2_MAPPED -eq '1'))
        Assert-Av2FrameStorage $p ([int]($env:VKCF_AV2_FRAME_STORAGE -eq '1'))
        Assert-Av2WorkerStorage $p ([int]$env:VKCF_AV2_WORKER_STORAGE)
        Assert-Av2MiLayout $p ([int]$env:VKCF_AV2_MI_LAYOUT)
        Assert-Av2CdefBatch $p ([int]$env:VKCF_AV2_CDEF_FUSED) ([int]$env:VKCF_AV2_CDEF_STAGE) ([int]$env:VKCF_AV2_CDEF_COMPACT)
        $cdefSubmits=[int]($p.cdef_gpu.submits ?? $p.cdef_gpu.compute.calls)
        if($p.cdef_gpu -and ($p.cdef_gpu.incomplete_rows -or
            [int]($p.cdef_gpu.requested_rows ?? $p.cdef_gpu.band_rows) -ne [int]$env:VKCF_AV2_CDEF_ROWS -or
            ($p.cdef_gpu.device_bytes -and ($p.cdef_gpu.copies -ne $p.cdef_gpu.compute.calls -or
             $p.cdef_gpu.phase -ne 'complete' -or $p.cdef_gpu.copied_bytes -le 0)) -or
            $cdefSubmits -lt [int]$p.cdef_gpu.compute.calls)){throw "Incomplete CDEF bands $prefix"}
        $physical=$p.pools.recon
        if($env:VKCF_AV2_POOLS -eq '3' -and ($p.pools.children.count -ne 2 -or $p.pools.encdec.count -ne 2)){
            throw "Two-picture diagnostic not applied for $prefix"
        }
        if($env:VKCF_AV2_POOLS -in '2','3' -and
           ($p.pools.policy -ne [int]$env:VKCF_AV2_POOLS -or !$physical.deferred -or $physical.failed -or
            $physical.deferred -ne $p.pools.references.count -or !$physical.allocated -or
            $physical.allocated -gt $physical.deferred)){
            throw "Invalid deferred references for $prefix"
        }
        if($env:VKCF_AV2_TIMELINE -eq '1' -and $p.field){
            $t=$p.queue_timing
            if(!$t -or $t.gpu_ms -le 0 -or $t.submit_to_fence_ms -le 0 -or
               $t.adjacent.samples -ne [int]$p.submit.calls -or $t.gdf.samples -ne ([int]$p.gdf.compute.calls+[int]$p.gdf_reuse.compute.calls) -or
               $t.open_me.samples -ne ([int]$p.open_me.frames+[int]$p.key_angle_gpu.frames) -or $t.temporal.samples -ne [int]$p.tf_gpu.calls -or
               $t.cdef.samples -ne ([int]$cdefSubmits+[int]$p.joint_gpu.compute.calls) -or $t.center.samples -ne [int]$p.center_gpu.compute.calls -or
               $t.tip.samples -ne [int]$p.tip_gpu.compute.calls -or
               [int]$t.tpl.samples -ne [int]$p.tpl_gpu.submits -or
               [int]$t.restoration.samples -ne [int]$p.lr_gpu.compute.calls){
                throw "Incomplete Vulkan timestamps $prefix"
            }
        }
        $line=Select-String -LiteralPath "$prefix.log" -Pattern 'SVT-AV2 \| (\d+) frames'
        if(!$line -or $p.failures -or $p.mismatches){throw "Profile $prefix"}
        $frames=[int]$line.Matches[0].Groups[1].Value
        Assert-Av2Frames $p $FrameApi.IsPresent $frames
        $planeMode=if($mode -in 'cpu','cpu-reference'){0}else{[int]$env:VKCF_AV2_GDF_PLANES}
        Assert-Av2GdfPlanes $p $planeMode
        $reused=$p.gdf_reuse
        if($mode -in 'dual','dual-flujo' -and $env:VKCF_AV2_GDF_REUSE -in '1','2'){
            if(!$reused -or $reused.mode -ne [int]$env:VKCF_AV2_GDF_REUSE -or $reused.differences -or
               $reused.compute.calls -ne $reused.publish.calls -or $reused.compute.calls -gt $p.gdf.compute.calls -or
               $reused.pixels -gt $p.gdf.pixels -or $reused.units -gt $p.gdf.units -or
               ($reused.mode -eq 2 -and $reused.checked -ne $reused.pixels) -or
               ($reused.mode -eq 1 -and $reused.checked)){
                throw "Inconsistent GDF reconstruction $prefix"
            }
        }
        Assert-Av2Angle $p $angleMode
        Assert-Av2KeyAngle $p $keyAngleMode
        Assert-Av2Final $p $finalMode
        Assert-Av2Stop $p $stopMode $warpCache
        Assert-Av2Quota $p $quota
        Assert-Av2Margin $p $margin
        Assert-Av2Scout $p $scout
        Assert-Av2Origin $p $origin
        Assert-Av2Ray $p $ray
        Assert-Av2TemporalProfile $p $branch.filter
        Assert-Av2Seed $p $rootMode -Spatial
        Assert-Av2Phase $p $phase
        Assert-Av2Fan $p $fan
        Assert-Av2IntraGate $p $intraGate
        Assert-Av2Direct $p $direct
        Assert-Av2Seed $p $seedMode
        Assert-Av2Early $p $earlyMode
        Assert-Av2Contest $p $contestMode
        Assert-Av2Tip8 $p $tip8Mode
        Assert-Av2Rmv $p $rmvMode
        Assert-Av2Dip $p $dipMode
        Assert-Av2Tx $p $txMode
        Assert-Av2Rank $p $rankMode
        Assert-Av2Review $p $reviewMode
        Assert-Av2Coherence $p $coherenceMode
        $restore=$p.restore_filters
        if([int]$restore.mode -ne $restoreMode -or ($restoreMode -and
           (!$restore.highest -or $restore.highest -gt $restore.pictures -or
            ($restoreMode -ne 4 -and $restore.highest -ne $restore.pictures)))){
            throw "Invalid filter policy $prefix"
        }
        $gate=$p.gate_gpu
        if([int]$gate.mode -ne $gateMode -or ($gateMode -and
          (!$gate.classes -or !$gate.pixels -or !($gate.warp+$gate.pairs) -or
           $gate.rejected+$gate.better -gt $gate.warp+$gate.pairs -or
           (($gateMode%2) -and ($gate.rejected -or $gate.better))))){throw "Candidate gate mismatch $prefix"}
        $tpl=$p.tpl_gpu
        if([int]$tpl.mode -ne $tplMode -or ($tplMode -and (
           !$tpl.consumed -or !$tpl.compute.calls -or !$tpl.uploaded_bytes -or
           $tpl.compute.calls -gt $tpl.submits -or $tpl.submits -gt $tpl.references -or
           $tpl.differences -or ($tplMode -in 2,4,6,8 -and $tpl.checked -ne $tpl.consumed) -or
           ($tplMode -in 1,3,5,7 -and $tpl.checked) -or $tpl.sad_errors -or
           ($tplMode -ge 7 -and (!$tpl.wide -or !$tpl.wide_sad -or $tpl.wide_sad -gt $tpl.wide -or
            $tpl.wide -gt $tpl.consumed -or $tpl.wide_sad -gt $tpl.sad)) -or
           ($tplMode -ge 5 -and (!$tpl.sad -or $tpl.sad -gt $tpl.consumed -or $tpl.winners -gt $tpl.sad)) -or
           ($tplMode -ge 3 -and (!$tpl.slots -or !$tpl.cache_bytes -or !$tpl.plane_uploads))))){
            throw "Invalid Vulkan TPL search $label"
        }
        $split=$p.split_gpu
        if([int]$split.mode -ne $splitMode -or ($splitMode -and (
           !$split.tiles -or !$split.probes -or $split.accepted -gt $split.probes -or
           $split.residual -gt $split.accepted -or $split.differences -or
           [long]$split.pixels -lt 256L*$split.accepted -or [long]$split.pixels -gt 16384L*$split.accepted -or
           ($splitMode -in 2,4 -and $split.checked -ne $split.tiles) -or
           ($splitMode -in 1,3 -and $split.checked)))){
            throw "Invalid Vulkan partition map $label"
        }
        $plan=$p.plan_gpu
        $planBlocks=[long]$plan.guided+[long]$plan.limited+[long]$plan.strict
        if([int]$plan.mode -ne $planMode -or ($planMode -and (
           !$plan.tiles -or !$planBlocks -or !$plan.pixels -or $plan.differences -or
           ($planMode -in 2,4 -and $plan.checked -ne $plan.tiles) -or
           ($planMode -in 1,3 -and $plan.checked)))){
            throw "Invalid Vulkan effort plan $label"
        }
        $rd=$p.rd_distortion
        if([int]$rd.mode -ne $rdMode -or ($rdMode -and (
           !$rd.empty_residuals -or $rd.differences -or ($rd.gpu_predictions -and !$p.tip_moments.frames) -or
           ($rdMode -eq 2 -and ($rd.checked -ne $rd.gpu_predictions+$rd.empty_residuals -or $rd.skipped_luma_pixels)) -or
           ($rdMode -eq 1 -and ($rd.checked -or !$rd.skipped_luma_pixels))))){
            throw "Invalid reuse of RD distortion $prefix"
        }
        $fit=$p.fit_gpu
        $extraWarp=[long]$fit.stack+[long]$fit.refined+[long]$fit.compound
        if([int]$fit.mode -ne $fitMode -or ($fitMode -and (
           !$fit.regions -or $fit.regions -ne $p.open_me.anchors -or $fit.differences -or
           $fit.votes -gt $fit.regions -or $extraWarp -gt $p.warp.ref_skipped -or
           ($fitMode -in 2,4 -and ($fit.checked -ne $fit.regions -or $extraWarp)) -or
           ($fitMode -in 1,3 -and $fit.checked)))){
            throw "Invalid Vulkan affine fit $prefix"
        }
        $mom=$p.tip_moments
        $screen=$p.screen
        if([int]$mom.mode -ne $momentsMode -or ($momentsMode -and (
           !$mom.frames -or $mom.frames -ne $p.recon_gpu.frames -or $mom.tiles -ne $p.tip_gpu.blocks -or
           $mom.bytes -ne 16*$mom.tiles -or !$screen.queries -or $screen.rejected -gt $screen.queries -or
           $screen.pixels -lt 64*$screen.queries -or $screen.skipped_pixels -gt $screen.pixels -or $screen.errors -or
           ($momentsMode -eq 2 -and ($screen.checked -ne $screen.queries -or $screen.skipped_pixels)) -or
           ($momentsMode -eq 1 -and ($screen.checked -or $screen.skipped_pixels -lt 64*$screen.rejected))))){
            throw "Invalid temporal variance $prefix"
        }
        $mx=$p.mosaic_gpu
        if($mosaicMode -ne [int]$mx.mode -or ($mosaicMode -and (!$mx.checked -or $mx.differences -or
           $mx.proposed -gt $mx.considered -or $mx.low_layer -gt $mx.proposed -or
           $mx.weak_regions -gt 16*$mx.proposed -or $mx.used -gt $p.field.pd0_replaced -or
           ($mosaicMode -in 2,4 -and $mx.used) -or ($mosaicMode -in 1,3 -and $mx.used -ne $mx.proposed)))){
            throw "Invalid Vulkan partition map $prefix"
        }
        $lr=$p.lr_gpu
        if($lrMode -ne [int]$lr.mode -or ($lrMode -and (!$lr.tiles -or $lr.differences -or
           $lr.compute.calls -ne $lr.skipped+$lr.full -or $lr.compute.calls -gt $p.filters.lr_search.calls -or
           $lr.selected -gt $lr.full -or $lr.disagree -gt $lr.selected -or $lr.proposed -gt $lr.compute.calls -or
           $lr.gain -gt $lr.local_gain -or $lr.local_gain -gt $lr.sse -or
           ($lrMode -in 2,4 -and ($lr.checked -ne $lr.tiles -or $lr.skipped)) -or
           ($lrMode -in 1,3 -and ($lr.checked -or $lr.skipped -ne $lr.proposed))))){
            throw "Invalid Vulkan restoration costs $prefix"
        }
        $stripes=$p.tip_rows
        if($workers -ne [int]$stripes.workers -or $stripes.audit -or $stripes.samples -or $stripes.differences -or
           ($workers -and ($stripes.time.calls -gt $p.mode_config.tip_bidir.calls+$p.mode_config.tip_single_side.calls -or
            ($stripes.time.calls -and !$stripes.rows)))){
            throw "Invalid TIP workers $prefix"
        }
        $budget=$p.budget_gpu
        Assert-Av2LayerBudget $p $budgetMode
        if([int]$budget.mode -ne $budgetMode -or ($budgetMode -and (!$budget.maps -or
            $budget.checked -ne $budget.maps -or $budget.differences -or
            $budget.changed -gt $budget.eligible -or $budget.eligible -gt $budget.maps -or
            $budget.qindex_delta -gt 8*$budget.changed -or $budget.qindex_delta -lt $budget.changed -or
            ($budgetMode -in 2,4,6 -and $budget.eligible) -or
            ($budgetMode -in 1,3,5,7,9,11,13,15,17,19,21,23,25,27,29 -and !$budget.changed)))){throw "Invalid GPU rate budget $prefix"}
        Assert-Av2TipPack $p
        $tip=$p.tip_gpu
        $recon=$p.recon_gpu
        $auditRecon=$reconMode -in 2,4,6,8
        if($reconMode -ne [int]$recon.mode -or ($reconMode -and
           (!$recon.frames -or $recon.frames -ne $tip.compute.calls -or $recon.votes -gt $tip.blocks -or
            $recon.clean -gt $recon.votes -or $recon.motion -gt $recon.blocks -or $recon.refine -gt $recon.blocks -or
            ($auditRecon -and ($recon.blocks -or $tip.checked -ne $tip.blocks)) -or
            (!$auditRecon -and !$recon.blocks)))){throw "Invalid reconstruction map $prefix"}
        $saved=$p.planes_saved
        $usesPlanes=$mode -in 'dual','dual-flujo' -and $env:VKCF_AV2_PLANES -eq '1'
        if($usesPlanes -ne [bool]$saved -or ($saved -and
           ($saved.lr.copy_bytes -gt $saved.lr.allocation_bytes -or $saved.dlf.copy_bytes -gt $saved.dlf.allocation_bytes))){
            throw "Invalid plane savings $prefix"
        }
        if(($reconMode -ge 5 -and ($recon.satd_blocks -ne $tip.blocks -or
              $recon.satd_votes -gt $tip.blocks -or $recon.satd_queries -gt $recon.blocks -or
              $recon.satd_shortcuts -gt $recon.satd_queries -or
              ($auditRecon -and $recon.satd_queries))) -or
           ($reconMode -lt 5 -and ($recon.satd_blocks -or $recon.satd_votes -or $recon.satd_queries -or $recon.satd_shortcuts))){
            throw "Invalid temporal SATD counts $prefix"
        }
        if($tipMode -eq 4){
            if($tip.mode -ne 4 -or !$tip.bypassed -or $tip.compute.calls -or $tip.checked -or $tip.skipped -or
               $p.mode_config.tip_bidir.calls -or $p.mode_config.tip_single_side.calls){throw "Invalid TIP bypass $prefix"}
        }elseif($tipMode -ne [int]$tip.mode -or $tip.differences -or $tip.bypassed -or
           ($tipMode -and (!$tip.compute.calls -or !$tip.blocks -or $tip.skipped -gt $tip.compute.calls -or
              ($tipMode -eq 2 -and ($tip.checked -ne $tip.blocks -or $tip.skipped)) -or
              ($tipMode -ne 2 -and ((!$auditRecon -and $tip.checked) -or $tip.skipped -ne $tip.proposed))))){
            throw "TIP probe failed $prefix"
        }
        $localGpu=$p.local_gpu
        if($mode -in 'dual','dual-flujo' -and $localMode){
            $auditLocal=$localMode -in 2,4
            if($localGpu.mode -ne $localMode -or !$localGpu.cells -or $localGpu.differences -or
               $localGpu.cells -ne $p.field.cells -or $localGpu.clear -gt $localGpu.inter -or
               $localGpu.inter -gt $localGpu.stable -or $localGpu.stable -gt $localGpu.cells -or
               ($auditLocal -and ($localGpu.checked -ne $localGpu.cells -or $localGpu.warp_skipped -or
                  $localGpu.intra_skipped -or $localGpu.refine_skipped -or $localGpu.compound_skipped)) -or
               (!$auditLocal -and $localGpu.checked)){
                throw "Invalid local GPU decisions $prefix"
            }
        }
        $joint=$p.joint_gpu
        if($mode -in 'dual','dual-flujo' -and $env:VKCF_AV2_JOINT -in '1','2'){
            if(!$joint.compute.calls -or $joint.differences -or $joint.mode -ne [int]$env:VKCF_AV2_JOINT -or
               $joint.wide.calls -gt $joint.compute.calls -or $joint.pairs -gt (1024*$joint.compute.calls) -or
               $joint.pairs -lt (129*$joint.wide.calls) -or
               ($joint.mode -eq 2 -and $joint.checked -ne 8*$joint.compute.calls)){
                throw "Missing joint CDEF decisions or audit mismatch $prefix"
            }
        }
        if($mode -in 'cdef','auditar-cdef','cdef-luma','auditar-luma','cdef-yuv','auditar-yuv','precision-cdef','precision-luma','precision-yuv','flujo-yuv','ranking','ranking-flujo','anclas','anclas-flujo','afin','afin-flujo','afin-rapido','auditar-afin','dual','auditar-dual','dual-flujo','criba','auditar-criba','criba-flujo','centro','auditar-centro','medio','auditar-medio' -and (!$p.cdef_gpu.used -or $p.cdef_gpu.errors)){
            throw "Missing CDEF directions $prefix"
        }
        if($mode -in 'cdef-luma','auditar-luma','cdef-yuv','auditar-yuv','precision-luma','precision-yuv','flujo-yuv','ranking','ranking-flujo','anclas','anclas-flujo','afin','afin-flujo','afin-rapido','auditar-afin','dual','auditar-dual','dual-flujo','criba','auditar-criba','criba-flujo','centro','auditar-centro','medio','auditar-medio' -and (!$p.cdef_gpu.luma_scores -or $p.cdef_gpu.luma_errors)){
            throw "Missing CDEF luma costs $prefix"
        }
        if($mode -eq 'auditar-luma' -and $p.audited -ne ($p.cdef_gpu.used+$p.cdef_gpu.luma_scores)){
            throw "Incomplete CDEF luma audit $prefix"
        }
        if($mode -in 'cdef-yuv','auditar-yuv','precision-yuv','flujo-yuv','ranking','ranking-flujo','anclas','anclas-flujo','afin','afin-flujo','afin-rapido','auditar-afin','dual','auditar-dual','dual-flujo','criba','auditar-criba','criba-flujo','centro','auditar-centro','medio','auditar-medio' -and (!$p.cdef_gpu.chroma_scores -or $p.cdef_gpu.chroma_errors)){
            throw "Missing CDEF chroma scores $prefix"
        }
        if($mode -eq 'auditar-yuv' -and $p.audited -ne ($p.cdef_gpu.used+$p.cdef_gpu.luma_scores+$p.cdef_gpu.chroma_scores)){
            throw "Incomplete CDEF chroma audit $prefix"
        }
        $unified=$mode -in 'unificado','unificado-rapido','guiado','guiado-rapido','equilibrio','equilibrio-rapido','precision','precision-rapida','hojas','hojas-rapido','precision-cdef','precision-luma','precision-yuv','flujo-yuv','ranking','ranking-flujo','anclas','anclas-flujo','afin','afin-flujo','afin-rapido','auditar-afin','dual','auditar-dual','dual-flujo','criba','auditar-criba','criba-flujo','centro','auditar-centro','medio','auditar-medio','auditar-precision','auditar-guia','flujo-rapido','auditar-flujo','pares','pares-rapido','auditar-pares','angulos','angulos-rapido','auditar-angulos'
        if($unified -and ($p.submit.calls -or !$p.field.cells -or $p.field.adaptive -ne $p.open_me.frames)){
            throw "Unexpected unified preanalysis $prefix"
        }
        if(($unified -or $mode -eq 'me') -and ($p.field.resident_bytes -or $p.submit.calls)){
            throw "Unnecessary adjacent field $prefix"
        }
        if(!$unified -and $mode -notin 'cpu','cpu-reference','gdf','auditar-gdf','cdef','auditar-cdef','cdef-luma','auditar-luma','cdef-yuv','auditar-yuv','me' -and (!$p.field.cells -or !$p.field.pairs -or !$p.submit.calls)){
            throw "Missing Vulkan work $prefix"
        }
        if(!$unified -and $p.field.cells -and ($p.field.pairs -ne ($frames-1) -or $p.submit.calls -ne $frames)){
            throw "Unexpected number of consecutive frame pairs in $prefix ($($p.field.pairs) for $frames frames)"
        }
        if($mode -in 'temporal','auditar-temporal','flujo','flujo-rapido','auditar-flujo','flujo-yuv','ranking-flujo','anclas-flujo','criba-flujo','afin-flujo','dual-flujo' -and (!$p.tf_gpu.calls -or !$p.tf_gpu.references -or !$p.tf_gpu.pixels)){
            throw "Missing Vulkan temporal filter $prefix"
        }
        if($unified -or $mode -in 'me','macro-me','flujo','auditar-me'){
            $me=$p.open_me
            if(!$me.frames -or !$me.regions -or $me.pending -or $me.differences -or
              $me.references -ne ($me.cache_hits+$me.uploads)){throw "Invalid full-frame ME $prefix"}
            if($mode -in 'pares','pares-rapido','auditar-pares'){
                if(!$me.pair_costs -or $me.pair_differences){throw "Invalid pair search $prefix"}
                if($mode -eq 'auditar-pares' -and (!$me.pairs_checked -or $me.guided_pair_blocks)){throw "Invalid pair audit $prefix"}
                if($mode -ne 'auditar-pares' -and !$me.guided_pair_blocks){throw "Missing pair decisions $prefix"}
            }
            if($mode -in 'precision','precision-rapida','hojas','hojas-rapido','precision-cdef','precision-luma','precision-yuv','flujo-yuv','ranking','ranking-flujo','anclas','anclas-flujo','afin','afin-flujo','afin-rapido','auditar-afin','dual','auditar-dual','dual-flujo','criba','auditar-criba','criba-flujo','centro','auditar-centro','medio','auditar-medio','auditar-precision'){
                if(!$me.probe_costs -or $me.probe_errors){throw "Invalid precision mask $prefix"}
                if($mode -in 'ranking','ranking-flujo','anclas','anclas-flujo','afin','afin-flujo','afin-rapido','auditar-afin','dual','auditar-dual','dual-flujo','criba','auditar-criba','criba-flujo','centro','auditar-centro','medio','auditar-medio'){
                    $removed=[long]$me.rank_weak+[long]$me.rank_stationary+[long]$me.rank_far
                    if($mode -like 'anclas*' -and (!$me.anchors -or $me.anchor_errors -or !$me.rank_far)){throw "Missing fractional vectors $prefix"}
                    if(!$me.rank_groups -or !$removed -or $me.rank_pixels -lt 256*$removed){
                        throw "No measurable early prediction savings $prefix"
                    }
                }elseif($me.rank_groups -or $me.rank_pixels){throw "Unexpected ranking decisions $prefix"}
                if($mode -eq 'auditar-precision' -and (!$me.probe_checked -or $me.refinements_saved)){throw "Invalid subpel audit $prefix"}
                if($mode -eq 'auditar-precision' -and $me.anchors -and
                   ($me.anchor_errors -or $me.anchors_checked -ne 7*$me.probe_checked)){throw "Invalid vector audit $prefix"}
            }
            if($mode -in 'angulos','angulos-rapido','auditar-angulos'){
                if(!$me.direction_costs -or $me.direction_errors){throw "Invalid direction search $prefix"}
                if($mode -eq 'auditar-angulos' -and (!$me.directions_checked -or $me.angular_blocks)){throw "Invalid direction audit $prefix"}
                if($mode -ne 'auditar-angulos' -and !$me.angular_blocks){throw "Missing direction decisions $prefix"}
            }
            # Every full tile has 85 (cost, vector) records per reference.
            # This benchmark uses a fixed picture size throughout a clip.
            if([long]$me.table_bytes*$me.frames -ne [long]$me.regions*$me.references*85*4){
                throw "Unexpected packed motion table size $prefix"
            }
            if($mode -in 'auditar-me','auditar-guia','auditar-flujo','auditar-pares','auditar-angulos','auditar-precision'){
                if(!$me.checked -or !$me.tree_checked -or $me.tree_differences -or $me.accepted){throw "Invalid ME audit $prefix"}
            }elseif(!$me.accepted -or !$me.segments -or $me.segments -gt ($me.accepted+$me.fallback)){
                throw "Invalid GPU segment accounting $prefix"
            }
        }
        if($mode -in 'gdf','auditar-gdf','fusion','ritmo','turbo','temporal','macro','macro-inter','vector','vector-rapido','me','macro-me','flujo','auditar-me','unificado','unificado-rapido','guiado','guiado-rapido','equilibrio','equilibrio-rapido','precision','precision-rapida','hojas','hojas-rapido','precision-cdef','precision-luma','precision-yuv','flujo-yuv','ranking','ranking-flujo','anclas','anclas-flujo','afin','afin-flujo','afin-rapido','auditar-afin','dual','auditar-dual','dual-flujo','criba','auditar-criba','criba-flujo','centro','auditar-centro','medio','auditar-medio','auditar-precision','auditar-guia','flujo-rapido','auditar-flujo','pares','pares-rapido','auditar-pares','angulos','angulos-rapido','auditar-angulos' -and (!$p.gdf.units -or !$p.gdf.compute.calls -or $p.gdf.differences)){
            throw "Missing or incorrect GDF $prefix"
        }
        if($runMode -eq 'cpu' -and ($p.mode -ne 0 -or $p.gpu -or $p.submit.calls)){throw 'Unexpected GPU on CPU control'}
        $hash=(Get-FileHash "$prefix.ivf").Hash
        if($mode -in 'precision','precision-cdef','precision-luma','precision-yuv'){
            if($precisionDigest -and $precisionDigest -ne $hash){throw "CDEF changed precision output $prefix"}
            $precisionDigest=$hash
        }
        if($mode -in 'afin','auditar-afin','afin-flujo','afin-rapido','dual','auditar-dual','dual-flujo'){
            $warp=$p.warp
            if(!$warp.tiles -or $warp.errors -or $warp.skipped -gt $warp.suggested -or
               $warp.pixels -lt $warp.skipped*256 -or !$p.open_me.anchors){throw "Invalid affine analysis $prefix"}
            if($mode -in 'dual','auditar-dual','dual-flujo'){
                if(!$warp.ref_tiles -or $warp.ref_tiles -ne $warp.tiles -or $warp.ref_errors -or
                   $warp.stack+$warp.refined+$warp.compound -ne $warp.ref_suggested -or
                   $warp.ref_pixels -lt 256*$warp.ref_skipped){throw "Warp reference accounting $prefix"}
                if($mode -eq 'auditar-dual'){
                    if($warp.ref_checked -ne $warp.ref_tiles -or $warp.ref_skipped -or $warp.ref_pixels){
                        throw "Warp reference audit $prefix"
                    }
                }elseif($warp.ref_checked -or $warp.ref_skipped -ne $warp.ref_suggested){
                    throw "Missing warp reference decisions $prefix"
                }
            }
            if($mode -in 'auditar-afin','auditar-dual'){
                if($warp.checked -ne $warp.tiles -or $warp.skipped -or $warp.pixels){throw "Affine audit $prefix"}
                if($anchorDigest -and $hash -ne $anchorDigest){throw "Affine audit changed output $prefix"}
                $anchorDigest=$hash
            }elseif($warp.checked -or !$warp.skipped -or $warp.suggested -ne $warp.skipped){throw "Affine decisions $prefix"}
        }
        if($mode -in 'criba','auditar-criba','criba-flujo'){
            $screen=$p.screen
            $cache=$p.recon_cache
            $center=$p.center_gpu
            if(!$screen.queries -or $screen.errors -or !$center.compute.calls -or !$cache.reserved_bytes -or
               $cache.uploads+$cache.hits -ne $center.references -or $center.tiles -ne $cache.potential -or
               $screen.rejected -gt $screen.queries -or $screen.pixels -lt 256*$screen.queries -or
               $screen.skipped_pixels -gt $screen.pixels){throw "MDS0 accounting $prefix"}
            if($mode -eq 'auditar-criba'){
                if($screen.checked -ne $screen.queries -or $screen.skipped_pixels){throw "MDS0 audit $prefix"}
            }elseif($screen.checked -or $screen.skipped_pixels -lt 256*$screen.rejected){throw "MDS0 savings $prefix"}
        }
        if($mode -in 'anclas-flujo','criba-flujo'){
            if($flowDigest -and $flowDigest -ne $hash){throw "Temporal screen parity $prefix"}
            $flowDigest=$hash
        }
        if($mode -in 'anclas','criba','auditar-criba','centro','auditar-centro','medio','auditar-medio'){
            if($anchorDigest -and $anchorDigest -ne $hash){throw "Reconstructed center parity $prefix"}
            $anchorDigest=$hash
            if($mode -notin 'anclas','criba','auditar-criba'){
                $center=$p.center_gpu
                if($mode -in 'medio','auditar-medio'){
                    $cache=$p.recon_cache
                    if(!$cache -or $cache.queries -lt $center.used -or $cache.potential -lt $center.tiles -or
                       $cache.hits+$cache.uploads -ne $center.references -or !$cache.reserved_bytes -or
                       $cache.dense -ne ($env:VKCF_AV2_DENSE -ceq '1') -or
                       ($cache.dense -and $cache.potential -ne $center.tiles)){
                        throw "Invalid reconstructed reference cache $prefix"
                    }
                    $half=[long]$center.half_four+[long]$center.half_eight
                    if(!$half -or !$center.half_diag -or $center.half_errors -or $center.half_pixels -lt 1024*$half){
                        throw "Missing half-pel coverage $prefix"
                    }
                }
                if(!$center.used -or !$center.compute.calls -or !$center.references -or !$center.tiles -or
                   $center.errors -or $center.audit -ne ($mode -like 'auditar-*') -or
                   $center.pixels -lt 1024*$center.used){throw "Bad reconstructed center accounting $prefix"}
            }
        }
        if($mode -eq 'auditar-cdef' -and (!$p.cdef_gpu.audit -or $p.audited -ne $p.cdef_gpu.used)){
            throw "CDEF audit missing directions $prefix"
        }
        if($mode -eq 'cpu'){
            if($cpuDigest -and $cpuDigest -ne $hash){throw 'CPU parity'}
            $cpuDigest=$hash
        }elseif($mode -eq 'cpu-reference'){
            if($referenceDigest -and $referenceDigest -ne $hash){throw 'Reference CPU parity'}
            $referenceDigest=$hash
        }
        if($mode -in 'cdef','auditar-cdef','cdef-luma','auditar-luma','cdef-yuv','auditar-yuv','gdf','auditar-gdf','auditar-campo','auditar-temporal','auditar-me','auditar-guia','auditar-flujo','auditar-pares','auditar-angulos','auditar-precision' -and $hash -ne $cpuDigest){throw "Parity $prefix"}
        $rows+=[pscustomobject]@{mode=$label;round=$round;frames=$frames;seconds=$watch.Elapsed.TotalSeconds;
            admissionMs=$admissionMs;initialFree=$clockGuard.InitialFree;minFree=$clockGuard.MinFree;
            initialCommitFree=$clockGuard.InitialCommitFree;minCommitFree=$clockGuard.MinCommitFree;
            timingValid=$timingValid;powerLine=$clockGuard.PowerLine;watchdogGapMs=$clockGuard.MaxGapMs;suspendedMs=$clockGuard.SuspendedMs;
            fps=$frames/$watch.Elapsed.TotalSeconds;lp=$Lp;crf=$runCrf;bytes=(Get-Item "$prefix.ivf").Length;
            submits=($p.submit.calls+$p.gdf.compute.calls+$p.gdf_reuse.compute.calls+$p.tf_gpu.calls+$p.open_me.frames+$cdefSubmits+$p.joint_gpu.compute.calls+$p.center_gpu.compute.calls+$p.tip_gpu.compute.calls+$p.lr_gpu.compute.calls+$p.tpl_gpu.submits);cells=$p.field.cells;pd0_gpu=$p.field.pd0_replaced;restored_trees=$p.field.restored_trees;
            chroma_trials=$p.cdef_gpu.chroma_trials;chroma_scores=$p.cdef_gpu.chroma_scores;
            cdef_trials=$p.cdef_gpu.luma_trials;cdef_scores=$p.cdef_gpu.luma_scores;
            half_four=$p.center_gpu.half_four;half_eight=$p.center_gpu.half_eight;
            half_diag=$p.center_gpu.half_diag;half_pixels=$p.center_gpu.half_pixels;
            center_used=$p.center_gpu.used;center_pixels=$p.center_gpu.pixels;center_refs=$p.center_gpu.references;
            center_ms=$p.center_gpu.compute.ms;center_pack_ms=$p.center_gpu.pack.ms;
            warp_stack=$p.warp.stack;warp_refined=$p.warp.refined;warp_compound=$p.warp.compound;
            warp_ref_skipped=$p.warp.ref_skipped;warp_ref_checked=$p.warp.ref_checked;warp_ref_pixels=$p.warp.ref_pixels;
            warp_tiles=$p.warp.tiles;warp_checked=$p.warp.checked;warp_suggested=$p.warp.suggested;
            warp_skipped=$p.warp.skipped;warp_pixels=$p.warp.pixels;
            screen_queries=$p.screen.queries;screen_pixels=$p.screen.pixels;screen_rejected=$p.screen.rejected;
            screen_saved=$p.screen.skipped_pixels;screen_checked=$p.screen.checked;
            center_tiles=$p.center_gpu.tiles;recon_potential=$p.recon_cache.potential;recon_dense=$p.recon_cache.dense;
            recon_hits=$p.recon_cache.hits;recon_uploads=$p.recon_cache.uploads;recon_queries=$p.recon_cache.queries;
            recon_reserved=$p.recon_cache.reserved_bytes;recon_empty=$p.recon_cache.empty;
            cdef_blocks=$p.cdef_gpu.blocks;cdef_used=$p.cdef_gpu.used;cdef_ms=$p.cdef_gpu.compute.ms;
            closed_nodes=$p.field.leaves;closed_pixels=$p.field.leaf_pixels;
            me_frames=$p.open_me.frames;me_refs=$p.open_me.references;me_regions=$p.open_me.regions;me_segments=$p.open_me.segments;
            me_accepted=$p.open_me.accepted;me_fallback=$p.open_me.fallback;me_cache_hits=$p.open_me.cache_hits;
            me_ms=$p.open_me.ms;me_verified=$p.open_me.checked;me_table_bytes=$p.open_me.table_bytes;
            probe_costs=$p.open_me.probe_costs;refinements_saved=$p.open_me.refinements_saved;
            anchors=$p.open_me.anchors;rank_far=$p.open_me.rank_far;rank_groups=$p.open_me.rank_groups;rank_weak=$p.open_me.rank_weak;rank_stationary=$p.open_me.rank_stationary;rank_pixels=$p.open_me.rank_pixels;
            direction_costs=$p.open_me.direction_costs;angular_blocks=$p.open_me.angular_blocks;angular_rejected=$p.open_me.angular_rejected;
            miniGop=[int]$p.host_timing.requested_mini_gop;
            storageMapped=[int][bool]$p.storage.mapped;storageBytes=[long]$p.storage.assigned;
            storagePeakWS=[long]$p.storage.peak_working_set;
            workerStorage=[int][bool]$p.worker_storage;
            miLayout=[int]$p.mi_layout.mode;miPages=[long]$p.mi_layout.pages;miResident=[long]$p.mi_layout.resident
            frameStorage=[int][bool]$p.frame_storage;storagePeakCommit=[long]$p.storage.peak_commit;
            poolChildren=[int]$p.pools.children.count;
            poolPolicy=[int]$p.pools.policy;poolLazy=[int]$physical.deferred;
            poolLive=[int]$physical.allocated;poolReuse=[int]$physical.reused;
            poolRemoved=[int]$p.pools.removed.count;poolParents=[int]$p.pools.parents.count;
            poolWorkers=[int]$p.pools.workers.count;poolReady=$p.pools.ready.commit;
            frameApi=[int]$FrameApi.IsPresent;processPeak=[long]$p.host_timing.process_peak_commit;
            processWorkingSet=[long]$p.host_timing.process_peak_working_set;
            childPeak=$p.host_timing.child_peak_commit;freeCommitMinFeed=$p.host_timing.free_commit_min_feed;
            child_cores=$p.host_timing.child_cores;child_cpu_ms=$p.host_timing.child_cpu_ms;decode_ms=$p.host_timing.decode_ms;
            feed_ms=$p.host_timing.feed_ms;drain_ms=$p.host_timing.drain_ms;span_ms=$p.host_timing.span_ms;
            gpu_ms=$p.queue_timing.gpu_ms;submit_to_fence_ms=$p.queue_timing.submit_to_fence_ms;
            pair_costs=$p.open_me.pair_costs;pair_blocks=$p.open_me.guided_pair_blocks;
            pairs_rejected=$p.open_me.pairs_rejected;singles_rejected=$p.open_me.singles_rejected;
            guided_blocks=$p.field.guided_blocks;refs_pruned=$p.field.refs_pruned;intra_skipped=$p.field.intra_skipped;
            me_tree_verified=$p.open_me.tree_checked;setup_ms=$p.setup_ms;gdf_calls=$p.gdf.compute.calls;
            planes=[int]$usesPlanes;dlfCopySaved=$saved.dlf.copy_bytes;lrCopySaved=$saved.lr.copy_bytes;
            tplMode=$tplMode;tplUsed=$tpl.consumed;tplFallback=$tpl.fallback;tplSubmits=$tpl.submits;tplUploads=$tpl.uploaded_bytes;
            coherenceMode=$coherenceMode;cells32=$p.coherence.cells32;cells64=$p.coherence.cells64;regions128=$p.field.regions128;
            cdefCompact=[int]$p.cdef_gpu.compact;cdefDenseBytes=[long]$p.cdef_gpu.dense_bytes;cdefCopiedBytes=[long]$p.cdef_gpu.copied_bytes
            cdefStaged=([int]$p.cdef_gpu.staged+[int]$p.cdef_gpu.streamed);cdefUploadBytes=[long]$p.cdef_gpu.uploaded_bytes
            cdefFused=[int]$p.cdef_gpu.fused_batch;cdefBands=[long]$p.cdef_gpu.bands;cdefDispatches=[long]$p.cdef_gpu.dispatches
            cdefRows=[int]$p.cdef_gpu.band_rows;cdefSubmits=$cdefSubmits;
            dipMode=$dipMode;dipBlocks=[long]$p.dip_gpu.blocks;
            finalMode=$finalMode;finalQuadrants=[long]$p.final_gpu.quadrants
            stopMode=$stopMode;warpCache=$warpCache;intraGate=$intraGate;fan=$fan;quota=$quota;margin=$margin;scout=$scout;origin=$origin;ray=$ray;rootMode=$rootMode;phase=$phase;stopQuadrants=[long]$p.stop_gpu.quadrants
            directMode=$direct;directBytes=[long]$p.cdef_view.host_copy_bytes_saved
            seedMode=$seedMode;seedRoots=[long]$p.seed_gpu.roots
            earlyMode=$earlyMode;earlyTiles=[long]$p.early_gpu.tiles
            keyAngleMode=$keyAngleMode;keyQuadrants=[long]$p.key_angle_gpu.quadrants
            angleMode=$angleMode;angleQuadrants=[long]$p.angle_gpu.quadrants
            contestMode=$contestMode;contestFrames=[long]$p.contest_gpu.frames;
            tip8Mode=$tip8Mode;tip8Eligible=[long]$p.tip8_gpu.eligible;tip8Frames=[long]$p.tip8_gpu.frames;
            rmvMode=$rmvMode;rmvMatches=[long]$p.refinemv_gpu.matches;
            rmvCentres=[long]$p.refinemv_gpu.centres;rmvEarly=[long]$p.refinemv_gpu.early_tiles;
            txMode=$txMode;txFrames=[long]$p.tx_gpu.frames;scheme=$clockGuard.Scheme;
            rankMode=$rankMode;rankTiles=[long]$p.rank_gpu.tiles;
            reviewMode=$reviewMode;reviewCalls=($p.review.calls -join ',');
            restoreMode=$restoreMode;restorePictures=[int]$restore.pictures;restoreHighest=[int]$restore.highest;
            gateMode=$gateMode;gateWarp=$gate.warp;gatePairs=$gate.pairs;gatePixels=$gate.pixels;
            gateRejected=$gate.rejected;gateBetter=$gate.better;
            tplWide=$tpl.wide;tplWideSad=$tpl.wide_sad;
            tplSad=$tpl.sad;tplWinners=$tpl.winners;
            tplHits=$tpl.cache_hits;tplSlots=$tpl.slots;tplReserved=$tpl.cache_bytes;
            splitMode=$splitMode;splitBlocks=$split.accepted;splitPixels=$split.pixels;
            planMode=$planMode;planBlocks=$planBlocks;planPixels=$plan.pixels;
            rdMode=$rdMode;rdGpu=$rd.gpu_predictions;rdEmpty=$rd.empty_residuals;rdSaved=$rd.skipped_luma_pixels;
            fitMode=$fitMode;fitRegions=$fit.regions;fitVotes=$fit.votes;fitExtra=$extraWarp;
            momentsMode=$momentsMode;momentsMaps=$mom.frames;momentsTiles=$mom.tiles;
            mosaicMode=$mosaicMode;mosaicUsed=$mx.used;mosaicChecked=$mx.checked;
            lrMode=$lrMode;lrProbes=$lr.compute.calls;lrTiles=$lr.tiles;lrSkipped=$lr.skipped;lrProbeMs=$lr.compute.ms;
            tipWorkers=$workers;tipBuilds=$stripes.time.calls;tipRows=$stripes.rows;tipBuildMs=$stripes.time.ms;
            budgetMode=$budgetMode;budgetMaps=$budget.maps;budgetChanged=$budget.changed;budgetDelta=$budget.qindex_delta;
            satdBlocks=$recon.satd_blocks;satdVotes=$recon.satd_votes;satdQueries=$recon.satd_queries;satdShortcuts=$recon.satd_shortcuts;
            reconMode=$reconMode;reconFrames=$recon.frames;reconVotes=$recon.votes;reconBlocks=$recon.blocks;reconMotion=$recon.motion;reconRefine=$recon.refine;
            tipPack=[int]$p.tip_pack.mode;tipPacked=[long]$p.tip_pack.cells
            tipBypassed=$tip.bypassed;tipMode=$tipMode;tipCalls=$tip.compute.calls;tipSkipped=$tip.skipped;tipBlocks=$tip.blocks;tipMs=$tip.compute.ms;
            localMode=[int]$localGpu.mode;localCells=$localGpu.cells;localStable=$localGpu.stable;localChecked=$localGpu.checked;
            localInter=$localGpu.inter;localClear=$localGpu.clear;localWarpSkip=$localGpu.warp_skipped;
            localIntraSkip=$localGpu.intra_skipped;localRdSkip=$localGpu.refine_skipped;localPairSkip=$localGpu.compound_skipped;
            jointRounds=[long]$joint.rounds;jointPairEvaluations=[long]$joint.pair_evaluations
            jointMode=[int]$joint.mode;jointCalls=[int]$joint.compute.calls;jointMs=$joint.compute.ms;jointPairs=$joint.pairs;jointBlocks=$joint.blocks;
            jointWide=$joint.wide.calls;jointWideMs=$joint.wide.ms;cdefFinishMs=$p.filters.cdef_finish.ms;
            pd0_ms=$p.pd0.ms;pd1_ms=$p.pd1.ms;motion_ms=$p.stages.motion.ms;temporal_ms=$p.stages.temporal_filter.ms;
            tf_profile=[int]$branch.filter;tf_frames=$p.tf_gpu.calls;tf_references=$p.tf_gpu.references;tf_ms=$p.tf_gpu.ms;tf_fractional=$p.tf_gpu.half_pel_vectors;
            gdf_units=$p.gdf.units;gdf_pixels=$p.gdf.pixels;
            gdfPlanes=$planeMode;gdfPlaneBytes=$p.gdf_planes.uploaded_bytes;gdfPlaneUnits=$p.gdf_planes.units
            gdfReuse=[int]$reused.mode;applyCalls=$reused.compute.calls;applyPixels=$reused.pixels;
            applyChecked=$reused.checked;applyMs=$reused.compute.ms;publishMs=$reused.publish.ms;
            deviceSamples=$validSamples;deviceMissing=$invalidSamples;
            deviceGpuAvg=$avg;deviceGpuPeak=$peak;deviceMiBPeak=$mem;sha256=$hash;video="$prefix.ivf"}
        $rows|Export-Csv "$dir/times.csv"
    }
}
if(($rows.frames|Sort-Object -Unique|Measure-Object).Count -ne 1){throw 'Frame count mismatch'}
# In a full-rejection test, bypassing the shader must give identical
# output. Also check audit parity when the unmodified path is in the run.
foreach($row in $rows){
    $target=Get-Av2RequiredPeer $row.mode
    if($target){
        $peer=@($rows|Where-Object {$_.mode -eq $target -and $_.round -eq $row.round})
        if($peer.Count -ne 1 -or $row.sha256 -ne $peer[0].sha256 -or
           $row.cdefRows -ne $peer[0].cdefRows -or $row.cdefSubmits -ne $peer[0].cdefSubmits){
            throw "Missing or mismatched transform, DIP or refinement control $target"
        }
        continue
    }
    if($row.mode -match '-rank(?:[2468]|1[02468])(?=-|$)'){
        $target=$row.mode -replace '-rank(?:[2468]|1[02468])(?=-|$)',''
        $peer=@($rows|Where-Object {$_.mode -eq $target -and $_.round -eq $row.round})
        if($peer.Count -ne 1 -or $row.sha256 -ne $peer[0].sha256 -or
           $row.cdefRows -ne $peer[0].cdefRows -or $row.cdefSubmits -ne $peer[0].cdefSubmits){
            throw "Missing or mismatched rank control $target"
        }
        continue
    }
    if($row.mode -match '^(.+)-gate[24]$'){
        $target=$Matches[1]
        $peer=$rows|Where-Object {$_.mode -eq $target -and $_.round -eq $row.round}
        if(!$peer -or $row.sha256 -ne $peer.sha256){throw "Missing or mismatched gate control $target"}
        continue
    }
    if($row.mode -match '^(.+)-tpl[1-8]$'){
        $target=$Matches[1]
        $peer=$rows|Where-Object {$_.mode -eq $target -and $_.round -eq $row.round}
        if(!$peer){$peer=$rows|Where-Object {$_.mode -eq "$target-tpl1" -and $_.round -eq $row.round}}
        if(!$peer){$peer=$rows|Where-Object {$_.mode -eq "$target-tpl3" -and $_.round -eq $row.round}}
        if(!$peer){$peer=$rows|Where-Object {$_.mode -eq "$target-tpl5" -and $_.round -eq $row.round}}
        if($peer -and $row.sha256 -ne $peer.sha256){throw "TPL search changed output for $target"}
        continue
    }
    if($row.mode -match '^(.+)-split[24]$'){
        $target=$Matches[1]
        $peer=$rows|Where-Object {$_.mode -eq $target -and $_.round -eq $row.round}
        if($peer -and $row.sha256 -ne $peer.sha256){throw "Split audit changed output for $target"}
        continue
    }
    if($row.mode -match '^(.+)-plan[24]$'){
        $target=$Matches[1]
        $peer=$rows|Where-Object {$_.mode -eq $target -and $_.round -eq $row.round}
        if($peer -and $row.sha256 -ne $peer.sha256){throw "Plan audit changed output for $target"}
        continue
    }
    if($row.mode -match '^(.+)-rd[12]$'){
        $target=$Matches[1]
        $peer=$rows|Where-Object {$_.mode -eq $target -and $_.round -eq $row.round}
        if($peer -and $row.sha256 -ne $peer.sha256){throw "RD reuse changed output for $target"}
        continue
    }
    if($row.mode -match '^(.+)-fit[24]$'){
        $target=$Matches[1]
        $peer=$rows|Where-Object {$_.mode -eq $target -and $_.round -eq $row.round}
        if($peer -and $row.sha256 -ne $peer.sha256){throw "Fit audit changed output for $target"}
        continue
    }
    if($row.mode -match '^(.+)-moments[12]$'){
        $target=$Matches[1]
        $peer=$rows|Where-Object {$_.mode -eq $target -and $_.round -eq $row.round}
        if($peer -and $row.sha256 -ne $peer.sha256){throw "Variance changed output for $target"}
        continue
    }
    if($row.mode -match '^(.+)-mosaic[24]$'){
        $target=$Matches[1]
        $peer=$rows|Where-Object {$_.mode -eq $target -and $_.round -eq $row.round}
        if($peer -and $row.sha256 -ne $peer.sha256){throw "Partition audit output changed for $target"}
        continue
    }
    if($row.mode -match '^(.+)-lr[24]$'){
        $target=$Matches[1]
        $peer=$rows|Where-Object {$_.mode -eq $target -and $_.round -eq $row.round}
        if($peer -and $row.sha256 -ne $peer.sha256){throw "LR audit output changed for $target"}
        continue
    }
    if($row.mode -match '^(.+)-rows[2-8]$'){
        $target=$Matches[1]
        $peer=$rows|Where-Object {$_.mode -eq $target -and $_.round -eq $row.round}
        if($peer -and $row.sha256 -ne $peer.sha256){throw "TIP row output changed for $target"}
        continue
    }
    if($row.mode -match '^(.+)-budget[246]$'){
        $target=$Matches[1]
        $peer=$rows|Where-Object {$_.mode -eq $target -and $_.round -eq $row.round}
        if($peer -and $row.sha256 -ne $peer.sha256){throw "Unexpected rate audit difference for $target"}
        continue
    }
    if($row.mode -match '^(.+)-recon[2468]$'){
        $target=$Matches[1]
        $peer=$rows|Where-Object {$_.mode -eq $target -and $_.round -eq $row.round}
        if($peer -and $row.sha256 -ne $peer.sha256){throw "Unexpected reconstruction audit difference for $target"}
        continue
    }
    if($row.mode -notmatch '^(.+)-tip([1-3])$'){continue}
    $stem=$Matches[1]
    $target=if($row.tipMode -eq 2){$stem}elseif($row.tipCalls -and $row.tipCalls -eq $row.tipSkipped){"$stem-tip4"}else{continue}
    $peer=$rows|Where-Object {$_.mode -eq $target -and $_.round -eq $row.round}
    if($peer -and $row.sha256 -ne $peer.sha256){throw "Unexpected TIP difference for $($row.mode) vs $target"}
}
foreach($row in $rows){
    if(!$metrics.ContainsKey($row.sha256)){
        & "$PSScriptRoot/av2-quality.ps1" -Decoder $Decoder -FFmpeg $FFmpeg -Source $Source -Video $row.video -Frames $row.frames -PQ:$PQ|Out-Null
        $metrics[$row.sha256]=Get-Content ([IO.Path]::ChangeExtension($row.video,'quality.json')) -Raw|ConvertFrom-Json
    }
}
Assert-Av2Timing $dir
$baseline=$metrics[$cpuDigest]
$cpuTime=($rows|Where-Object mode -eq cpu|Measure-Object seconds -Sum).Sum
$refBaseline=if($extraCpu){$metrics[$referenceDigest]}else{$baseline}
$refTime=if($extraCpu){($rows|Where-Object mode -eq cpu-reference|Measure-Object seconds -Sum).Sum}else{$cpuTime}
$summary=foreach($mode in $test){
    $samples=@($rows|Where-Object mode -eq $mode)
    $seconds=($samples|Measure-Object seconds -Sum).Sum
    $quality=@($samples|ForEach-Object {$metrics[$_.sha256]})
    $worstVmaf=($quality|Measure-Object vmaf -Minimum).Minimum
    $largest=($samples|Measure-Object bytes -Maximum).Maximum
    $paired=@(foreach($sample in $samples){
        $control=$rows|Where-Object {$_.mode -eq 'cpu' -and $_.round -eq $sample.round}
        $control.seconds/$sample.seconds
    })|Measure-Object -Minimum -Maximum
    [pscustomobject]@{mode=$mode;rounds=$Rounds;fps=($samples|Measure-Object frames -Sum).Sum/$seconds;
        crf=$samples[0].crf;cpuCrf=$Crf;referenceCrf=if($extraCpu){$ReferenceCrf}else{$Crf}
        speedupVsReference=$refTime/$seconds;sizeVsReference=$largest/$refBaseline.bytes;vmafVsReference=$worstVmaf-$refBaseline.vmaf
        minPaired=$paired.Minimum;maxPaired=$paired.Maximum;
        speedup=$cpuTime/$seconds;maxSizeRatio=$largest/$baseline.bytes;minVmafDelta=$worstVmaf-$baseline.vmaf;
        stableBitstream=if($Rounds -gt 1){@($samples.sha256|Sort-Object -Unique).Count -eq 1}else{$null}}
}
$summary|Export-Csv "$dir/summary.csv"
$summary
