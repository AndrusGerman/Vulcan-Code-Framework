#requires -Version 7.0
# Screen independent loops without re-encoding. This is not an HDR conformance check.
param(
    [Parameter(Mandatory)][string[]]$Directories,
    [Parameter(Mandatory)][ValidatePattern('^[a-z0-9-]+$')][string]$Mode,
    [ValidateRange(1.0,10.0)][double]$MinSpeedup=2.0,
    [ValidateRange(1.0,2.0)][double]$MaxSizeRatio=1.05,
    [ValidateRange(0.01,10.0)][double]$MaxVmafLoss=1.0,
    [ValidateRange(1,86400)][int]$MinSeconds=60,
    # Device-wide telemetry cannot be attributed to a process. Flag runs
    # with substantial unrelated GPU activity even under CPU-only encoding.
    [ValidateRange(0,100)][double]$MaxCpuDeviceLoad=5,
    # Supplement the same-CRF comparison, never replace its pass/fail gate.
    [ValidateRange(-1,255)][int]$ReferenceCrf=-1
)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/av2-clock.ps1"
. "$PSScriptRoot/av2-review.ps1"
$line=$null
$powerScheme=$null
$bandSetting=$null
$fusedSetting=$null
$stageSetting=$null
$compactSetting=$null
$deviceName=$null
if($Mode -in 'cpu','cpu-reference'){throw 'Select a GPU profile'}
$profiles=@('cpu',$Mode)
if($ReferenceCrf -ge 0){$profiles+='cpu-reference'}
$seen=@{}
$binary=$null
$params=$null
$planesSetting=$null
$tipSetting=$null
$packSetting=$null
$budgetSetting=$null
$reconSetting=$null
$localSetting=$null
$gdfSetting=$null
$gdfPlaneSetting=$null
$cases=foreach($directory in $Directories){
    $dir=(Resolve-Path -LiteralPath $directory).Path
    Assert-Av2Timing $dir
    $sourceLine=(Import-Csv -LiteralPath "$dir/times.csv"|Select-Object -First 1).powerLine
    if($null -ne $line -and $line -ne $sourceLine){throw 'Different power sources across scenes'}
    if($sourceLine -eq '255'){throw "Unknown power source in $dir"}
    $line=$sourceLine
    $scheme=[string](Import-Csv -LiteralPath "$dir/times.csv"|Select-Object -First 1).scheme
    if($null -ne $powerScheme -and $scheme -ne $powerScheme){throw 'Different power schemes across scenes'}
    $powerScheme=$scheme
    $files=@(Get-Content -LiteralPath "$dir/inputs.json" -Raw|ConvertFrom-Json)
    if($files.Count -ne 4){throw "Missing input fingerprints in $dir"}
    $transport=Split-Path -Leaf $files[2].Path
    if($transport -notin 'vkcf-av2-frames.dll','vkcf-ffmpeg.exe'){throw 'Unknown AV2 transport'}
    $frameApi=$transport -eq 'vkcf-av2-frames.dll'
    $fingerprint=$files[0..2].Hash -join '/'
    if($binary -and $fingerprint -ne $binary){throw 'Different encoder builds'}
    $binary=$fingerprint
    $clip=$files[3].Hash
    if($seen.ContainsKey($clip)){throw 'Duplicate test clip'}
    $seen[$clip]=$true
    $allRows=@(Import-Csv -LiteralPath "$dir/times.csv")
    $rows=@($allRows|Where-Object mode -in $profiles)
    $cpu=@($rows|Where-Object mode -eq cpu)
    $gpu=@($rows|Where-Object mode -eq $Mode)
    if(!$cpu.Count -or $gpu.Count -ne $cpu.Count){throw "Unpaired measurements in $dir"}
    if(($rows.frames|Sort-Object -Unique|Measure-Object).Count -ne 1){throw 'Different frame counts'}
    $ref=@($rows|Where-Object mode -eq cpu-reference)
    if($ReferenceCrf -ge 0 -and ($ref.Count -ne $cpu.Count -or [int]$cpu[0].crf -eq $ReferenceCrf)){
        throw "Missing distinct CPU reference at CRF $ReferenceCrf in $dir"
    }
    $geometry=$null
    $quality=@{}
    $gateUsed=$true
    foreach($row in $rows){
        if($row.mode -eq 'cpu-reference' -and [int]$row.crf -ne $ReferenceCrf){throw "Unexpected CPU reference CRF"}
        $pairedCrf=if($row.mode -eq 'cpu-reference'){$cpu[0].crf}else{$row.crf}
        $current="$pairedCrf/$($row.lp)/$([int]$row.jointMode)/$([int]$row.poolRemoved)/$([int]$row.poolParents)/$([int]$row.poolWorkers)/$([int]$row.poolPolicy)/$([int]$row.poolLazy)/$([int]$row.miniGop)/$([int]$row.storageMapped)/$([int]$row.frameStorage)/$([int]$row.miLayout)/$([int]$row.workerStorage)"
        if($params -and $current -ne $params){throw 'Mixed encoder settings'}
        $params=$current
        if($row.round -notmatch '^[0-9]+$'){throw 'Invalid round'}
        $base="$dir/$($row.round)-$($row.mode)"
        if((Get-FileHash -LiteralPath "$base.ivf").Hash -ne $row.sha256){throw "Changed file $base"}
        if((Get-Item -LiteralPath "$base.ivf").Length -ne [long]$row.bytes){throw "Size mismatch $base"}
        # Check the encoded AV02 stream. VMAF may be measured after scaling.
        [byte[]]$head=Get-Content -LiteralPath "$base.ivf" -AsByteStream -TotalCount 16
        if($head.Length -ne 16 -or [Text.Encoding]::ASCII.GetString($head,0,4) -ne 'DKIF' -or
           [Text.Encoding]::ASCII.GetString($head,8,4) -ne 'AV02'){throw "Invalid AV2 header $base"}
        $dimensions="$([BitConverter]::ToUInt16($head,12))x$([BitConverter]::ToUInt16($head,14))"
        if($geometry -and $geometry -ne $dimensions){throw "Changed picture dimensions in $dir"}
        $geometry=$dimensions
        $p=Get-Content -LiteralPath "$base.json" -Raw|ConvertFrom-Json
        if($p.cdef_isolation -or $p.device_trace){throw "Diagnostic excluded from speed tests $base"}
        if($row.mode -eq $Mode){
            if(!$p.gpu -or $p.gpu -match 'SwiftShader|lavapipe|llvmpipe'){throw "Hardware GPU required $base"}
            if($deviceName -and $p.gpu -ne $deviceName){throw 'Mixed devices across measurements'}
            $deviceName=$p.gpu
        }
        Assert-Av2Frames $p $frameApi $row.frames
        if([int]$row.frameApi -ne [int]$frameApi -or
           [long]$row.processPeak -ne [long]$p.host_timing.process_peak_commit -or
           [long]$row.processWorkingSet -ne [long]$p.host_timing.process_peak_working_set){
            throw "Frame API profile mismatch $base"
        }
        Assert-Av2Storage $p ([int]$row.storageMapped)
        Assert-Av2FrameStorage $p ([int]$row.frameStorage)
        Assert-Av2WorkerStorage $p ([int]$row.workerStorage)
        Assert-Av2MiLayout $p ([int]$row.miLayout)
        if([long]$row.miPages -ne [long]$p.mi_layout.pages -or [long]$row.miResident -ne [long]$p.mi_layout.resident){
            throw "MI telemetry mismatch $base"
        }
        if([long]$p.storage.peak_commit -ne [long]$row.storagePeakCommit -or
           [long]$p.storage.peak_working_set -ne [long]$row.storagePeakWS){throw "Memory telemetry mismatch $base"}
        $direct=[int]$row.directMode
        Assert-Av2Direct $p $direct
        $withoutDirect=$row.mode -replace '-direct[12]$',''
        if(($direct -and ($row.mode -ne "$withoutDirect-direct$direct" -or
                $withoutDirect -notmatch '(?:-rank17-contest5-angle1-key[13](?:-stop(?:[57]|9-final[1357]|(?:9|1[13])(?:-warp[013])?))?|-rank17-contest5-angle1-key3-stop13-warp0-(?:margin[1357]|fan[135]))$')) -or
           (!$direct -and $row.mode -ne $withoutDirect) -or
           [long]$row.directBytes -ne [long]$p.cdef_view.host_copy_bytes_saved){throw "Bad CDEF view $base"}
        if($direct){
            $control=@($allRows|Where-Object {$_.mode -eq $withoutDirect -and $_.round -eq $row.round})
            if($control.Count -ne 1 -or $control[0].sha256 -ne $row.sha256 -or
               (Get-FileHash -LiteralPath "$dir/$($row.round)-$withoutDirect.ivf").Hash -ne $row.sha256){
                throw "CDEF view changed bitstream $base"
            }
        }
        $branch=Get-Av2BranchMode $withoutDirect
        $withoutDirect=$branch.base
        $intraGate=$branch.intra
        $fan=$branch.fan
        $quota=$branch.quota
        $margin=$branch.margin
        $phase=$branch.phase
        if(($null -ne $row.intraGate -and $row.intraGate -notmatch '^[0-6]$') -or [int]$row.intraGate -ne $intraGate){
            throw "Bad intra gate metadata $base"
        }
        Assert-Av2IntraGate $p $intraGate
        if($intraGate -and !(($p.intra_gate.bins|Measure-Object blocks -Sum).Sum)){$gateUsed=$false}
        if(($null -ne $row.quota -and $row.quota -notmatch '^[0-6]$') -or [int]$row.quota -ne $quota){
            throw "Bad quota metadata $base"
        }
        Assert-Av2Quota $p $quota
        if(($null -ne $row.margin -and $row.margin -notmatch '^[0-8]$') -or [int]$row.margin -ne $margin){
            throw "Bad margin metadata $base"
        }
        Assert-Av2Margin $p $margin
        $scout=$branch.scout
        if(($null -ne $row.scout -and $row.scout -notmatch '^[0-6]$') -or [int]$row.scout -ne $scout){throw "Bad scout metadata $base"}
        Assert-Av2Scout $p $scout
        $origin=$branch.origin
        if(($null -ne $row.origin -and $row.origin -notmatch '^[0-2]$') -or [int]$row.origin -ne $origin){throw "Bad origin metadata $base"}
        Assert-Av2Origin $p $origin
        $ray=$branch.ray
        if(($null -ne $row.ray -and $row.ray -notmatch '^[0-6]$') -or [int]$row.ray -ne $ray){throw "Bad ray metadata $base"}
        Assert-Av2Ray $p $ray
        Assert-Av2TemporalProfile $p $branch.filter
        if([int]$row.tf_profile -ne $branch.filter -or ($branch.filter -and (
           [int]$row.tf_frames -ne $p.tf_gpu.calls -or [int]$row.tf_references -ne $p.tf_gpu.references))){
            throw "Invalid temporal filter metadata $base"
        }
        $rootMode=$branch.root
        if(($null -ne $row.rootMode -and $row.rootMode -notmatch '^(?:[0-9]|1[0-9]|2[0-9]|3[0-6])$') -or [int]$row.rootMode -ne $rootMode){throw "Bad root metadata $base"}
        Assert-Av2Seed $p $rootMode -Spatial
        if($origin -or $scout -in 2,4,6 -or $ray -in 2,4,6 -or $rootMode -in 2,4,6,8,10,12,14,16,18,20,22,24,26,28,30,32,34,36){
            $peer="$withoutDirect-margin7"
            $control=@($allRows|Where-Object {$_.mode -eq $peer -and $_.round -eq $row.round})
            if($control.Count -ne 1 -or $control[0].sha256 -ne $row.sha256 -or
                (Get-FileHash -LiteralPath "$dir/$($row.round)-$peer.ivf").Hash -ne $row.sha256){throw 'Reference optimization changed control output'}
        }
        if(($null -ne $row.phase -and $row.phase -notmatch '^[0-8]$') -or [int]$row.phase -ne $phase){
            throw "Bad phase metadata $base"
        }
        Assert-Av2Phase $p $phase
        if(($null -ne $row.fan -and $row.fan -notmatch '^[0-6]$') -or [int]$row.fan -ne $fan){
            throw "Bad base angular metadata $base"
        }
        Assert-Av2Fan $p $fan
        if($intraGate -in 2,4,6 -or $fan -in 2,4,6 -or $quota -in 2,4,6 -or $margin -in 2,4,6,8 -or $phase -in 2,4,6,8){
            $control=@($allRows|Where-Object {$_.mode -eq $withoutDirect -and $_.round -eq $row.round})
            if($control.Count -ne 1 -or $control[0].sha256 -ne $row.sha256 -or
               (Get-FileHash -LiteralPath "$dir/$($row.round)-$withoutDirect.ivf").Hash -ne $row.sha256){
                throw "Selection audit changed output $base"
            }
        }
        $cache=if($null -eq $row.warpCache){-1}elseif($row.warpCache -match '^(-1|[0-4])$'){[int]$row.warpCache}else{throw "Bad cache metadata $base"}
        if($cache -ge 0){
            if($withoutDirect -notmatch "-rank17-contest5-angle1-key[13]-stop(?:9|1[13])-warp$cache$"){
                throw "Bad warp label $base"
            }
            if($cache){
                $peerMode=$withoutDirect -replace '-warp[1-4]$','-warp0'
                $peer=@($allRows|Where-Object {$_.mode -eq $peerMode -and $_.round -eq $row.round})
                if($peer.Count -ne 1 -or $peer[0].warpCache -ne '0' -or $peer[0].sha256 -ne $row.sha256 -or
                    (Get-FileHash -LiteralPath "$dir/$($row.round)-$peerMode.ivf").Hash -ne $row.sha256){
                    throw "Warp reuse changed video or lacks a matched control $base"
                }
                $uncached=Get-Content -LiteralPath "$dir/$($row.round)-$peerMode.json" -Raw|ConvertFrom-Json
                Assert-Av2Stop $uncached ([int]$row.stopMode) 0
            }
            $withoutDirect=$withoutDirect -replace '-warp[0-4]$',''
        }
        $finalMode=[int]$row.finalMode
        Assert-Av2Final $p $finalMode
        $withoutFinal=$withoutDirect -replace '-final[1-8]$',''
        if(($finalMode -and ($withoutDirect -ne "$withoutFinal-final$finalMode" -or
            $withoutFinal -notmatch '-rank17-contest5-angle1-key3-stop9$')) -or
            (!$finalMode -and $withoutFinal -ne $withoutDirect) -or
            [long]$row.finalQuadrants -ne [long]$p.final_gpu.quadrants){throw "Bad final refinement $base"}
        if($finalMode -in 2,4,6,8){
            $control=@($allRows|Where-Object {$_.mode -eq $withoutFinal -and $_.round -eq $row.round})
            if($control.Count -ne 1 -or $control[0].sha256 -ne $row.sha256 -or
               (Get-FileHash -LiteralPath "$dir/$($row.round)-$withoutFinal.ivf").Hash -ne $row.sha256){
                throw "Final audit changed bitstream $base"
            }
        }
        $stopMode=[int]$row.stopMode
        Assert-Av2Stop $p $stopMode $cache
        $withoutStop=$withoutFinal -replace '-stop(?:[1-9]|1[0-4])$',''
        if(($stopMode -and ($withoutFinal -ne "$withoutStop-stop$stopMode" -or
           $withoutStop -notmatch '-rank17-contest5-angle1-key[13]$')) -or
           (!$stopMode -and $withoutStop -ne $withoutFinal) -or [long]$row.stopQuadrants -ne [long]$p.stop_gpu.quadrants){
            throw "Invalid stop label $base"
        }
        if($stopMode -in 2,4,6,8,10,12,14){
            $control=@($allRows|Where-Object {$_.mode -eq $withoutStop -and $_.round -eq $row.round})
            if($control.Count -ne 1 -or $row.sha256 -ne $control[0].sha256 -or
               (Get-FileHash -LiteralPath "$dir/$($row.round)-$withoutStop.ivf").Hash -ne $row.sha256){
                throw "Incorrect stop control $base"
            }
        }
        $seedMode=[int]$row.seedMode
        Assert-Av2Seed $p $seedMode
        $withoutSeed=$withoutStop -replace '-seed[1-6]$',''
        if(($seedMode -and ($withoutStop -ne "$withoutSeed-seed$seedMode" -or
           $withoutSeed -notmatch '-rank17-contest5-angle1-key[13]$')) -or
           (!$seedMode -and $withoutSeed -ne $withoutStop) -or [long]$row.seedRoots -ne [long]$p.seed_gpu.roots){
            throw "Invalid seed label $base"
        }
        if($seedMode -in 2,4,6){
            $control=@($allRows|Where-Object {$_.mode -eq $withoutSeed -and $_.round -eq $row.round})
            if($control.Count -ne 1 -or $row.sha256 -ne $control[0].sha256 -or
               (Get-FileHash -LiteralPath "$dir/$($row.round)-$withoutSeed.ivf").Hash -ne $row.sha256){
                throw "Incorrect seed control $base"
            }
        }
        $early=[int]$row.earlyMode
        Assert-Av2Early $p $early
        $withoutEarly=$withoutSeed -replace '-early[1-4]$',''
        if(($early -and ($withoutSeed -ne "$withoutEarly-early$early" -or
           $withoutEarly -notmatch '-rank17-contest[13579]-angle1-key[13]$')) -or
           (!$early -and $withoutEarly -ne $withoutSeed) -or [long]$row.earlyTiles -ne [long]$p.early_gpu.tiles){
            throw "Invalid early reference label $base"
        }
        if($early -in 2,4){
            $peer=@($allRows|Where-Object {$_.mode -eq $withoutEarly -and $_.round -eq $row.round})
            if($peer.Count -ne 1 -or $row.sha256 -ne $peer[0].sha256 -or
               (Get-FileHash -LiteralPath "$dir/$($row.round)-$withoutEarly.ivf").Hash -ne $row.sha256){
                throw "Incorrect early reference control $base"
            }
        }
        $keyAngle=[int]$row.keyAngleMode
        Assert-Av2KeyAngle $p $keyAngle
        $withoutKey=$withoutEarly -replace '-key[1-4]$',''
        if(($keyAngle -and ($withoutEarly -ne "$withoutKey-key$keyAngle" -or [int]$row.angleMode -ne 1)) -or
           (!$keyAngle -and $withoutKey -ne $withoutEarly) -or [long]$row.keyQuadrants -ne [long]$p.key_angle_gpu.quadrants){
            throw "Invalid key angle label $base"
        }
        if($keyAngle -in 2,4){
            $peer=@($allRows|Where-Object {$_.mode -eq $withoutKey -and $_.round -eq $row.round})
            if($peer.Count -ne 1 -or $row.sha256 -ne $peer[0].sha256 -or
               (Get-FileHash -LiteralPath "$dir/$($row.round)-$withoutKey.ivf").Hash -ne $row.sha256){
                throw "Incorrect key angle control $base"
            }
        }
        $angle=[int]$row.angleMode
        Assert-Av2Angle $p $angle
        $withoutAngle=$withoutKey -replace '-angle[1-4]$',''
        if(($angle -and ($withoutKey -ne "$withoutAngle-angle$angle" -or [int]$row.contestMode -notin 1,3,5,7,9)) -or
           (!$angle -and $withoutAngle -ne $withoutKey) -or [long]$row.angleQuadrants -ne [long]$p.angle_gpu.quadrants){
            throw "Invalid angular label $base"
        }
        if($angle -in 2,4){
            $peer=@($allRows|Where-Object {$_.mode -eq $withoutAngle -and $_.round -eq $row.round})
            if($peer.Count -ne 1 -or $row.sha256 -ne $peer[0].sha256 -or
               (Get-FileHash -LiteralPath "$dir/$($row.round)-$withoutAngle.ivf").Hash -ne $row.sha256){
                throw "Incorrect angular control $base"
            }
        }
        $contest=[int]$row.contestMode
        Assert-Av2Contest $p $contest
        $withoutContest=$withoutAngle -replace '-contest(?:[1-9]|10)$',''
        if($contest){
            $cx=[Math]::Ceiling([BitConverter]::ToUInt16($head,12)/64)
            $cy=[Math]::Ceiling([BitConverter]::ToUInt16($head,14)/64)
            if($withoutAngle -ne "$withoutContest-contest$contest" -or [long]$row.contestFrames -ne $p.contest_gpu.frames -or
               $p.contest_gpu.tiles -ne $cx*$cy*$p.contest_gpu.frames){throw "Inconsistent contest geometry $base"}
            if(!($contest%2)){
                $peer=@($allRows|Where-Object {$_.mode -eq $withoutContest -and $_.round -eq $row.round})
                if($peer.Count -ne 1 -or $row.sha256 -ne $peer[0].sha256 -or
                   (Get-FileHash -LiteralPath "$dir/$($row.round)-$withoutContest.ivf").Hash -ne $row.sha256){
                    throw "Inconsistent contest audit control $base"
                }
            }
        }elseif($withoutContest -ne $withoutAngle -or [long]$row.contestFrames){throw "Invalid contest label $base"}
        $tip8=[int]$row.tip8Mode
        Assert-Av2Tip8 $p $tip8
        $withoutTip8=$withoutContest -replace '-tip8x[12]$',''
        if($tip8){
            $peer=@($allRows|Where-Object {$_.mode -eq $withoutTip8 -and $_.round -eq $row.round})
            $tx8=[BitConverter]::ToUInt16($head,12)/8
            $ty8=[BitConverter]::ToUInt16($head,14)/8
            if($withoutContest -ne "$withoutTip8-tip8x$tip8" -or $peer.Count -ne 1 -or $row.sha256 -ne $peer[0].sha256 -or
               $row.cdefRows -ne $peer[0].cdefRows -or $row.cdefSubmits -ne $peer[0].cdefSubmits -or
               $tx8%1 -or $ty8%1 -or $p.tip8_gpu.tiles -ne $tx8*$ty8*$p.tip8_gpu.frames -or
               [long]$row.tip8Eligible -ne $p.tip8_gpu.eligible -or [long]$row.tip8Frames -ne $p.tip8_gpu.frames -or
               (Get-FileHash -LiteralPath "$dir/$($row.round)-$withoutTip8.ivf").Hash -ne $row.sha256){
                throw "Inconsistent TIP8 control $base"
            }
        }elseif($withoutTip8 -ne $withoutContest -or [long]$row.tip8Eligible -or [long]$row.tip8Frames){throw "Invalid TIP8 label $base"}
        $rmv=[int]$row.rmvMode
        Assert-Av2Rmv $p $rmv
        $withoutRmv=$withoutTip8 -replace '-rmv[1-4]$',''
        if($rmv){
            $rx=[BitConverter]::ToUInt16($head,12)/16-2
            $ry=[BitConverter]::ToUInt16($head,14)/16-2
            $peer=@($allRows|Where-Object {$_.mode -eq $withoutRmv -and $_.round -eq $row.round})
            if($withoutTip8 -ne "$withoutRmv-rmv$rmv" -or $peer.Count -ne 1 -or $row.sha256 -ne $peer[0].sha256 -or
               $row.cdefRows -ne $peer[0].cdefRows -or $row.cdefSubmits -ne $peer[0].cdefSubmits -or
               $rx -lt 1 -or $ry -lt 1 -or $rx%1 -or $ry%1 -or
               $p.refinemv_gpu.tiles -ne $rx*$ry*$p.refinemv_gpu.frames -or
               [long]$row.rmvMatches -ne $p.refinemv_gpu.matches -or
               [long]$row.rmvCentres -ne [long]$p.refinemv_gpu.centres -or
               [long]$row.rmvEarly -ne [long]$p.refinemv_gpu.early_tiles -or
               (Get-FileHash -LiteralPath "$dir/$($row.round)-$withoutRmv.ivf").Hash -ne $row.sha256){
                throw "Inconsistent refinement control $base"
            }
        }elseif($withoutRmv -ne $withoutTip8 -or [long]$row.rmvMatches){throw "Invalid refinement label $base"}
        $rank=[int]$row.rankMode
        Assert-Av2Rank $p $rank
        if($rank){
            $nx=[math]::Ceiling([BitConverter]::ToUInt16($head,12)/64)
            $ny=[math]::Ceiling([BitConverter]::ToUInt16($head,14)/64)
            if($row.mode -in 'cpu','cpu-reference' -or $p.rank_gpu.tiles -ne $nx*$ny*$p.rank_gpu.frames){
                throw "Incorrect rank coverage $base"
            }
            if(!($rank%2)){
                $control=$row.mode -replace '-rank(?:[2468]|1[02468])(?=-|$)',''
                $peer=@($allRows|Where-Object {$_.mode -eq $control -and $_.round -eq $row.round})
                if($control -eq $row.mode -or $peer.Count -ne 1 -or $peer[0].sha256 -ne $row.sha256 -or
                   (Get-FileHash -LiteralPath "$dir/$($row.round)-$control.ivf").Hash -ne $row.sha256){
                    throw "Missing or mismatched rank shadow $base"
                }
            }
        }
        $dip=[int]$row.dipMode
        Assert-Av2Dip $p $dip
        if([long]$row.dipBlocks -ne [long]$p.dip_gpu.blocks -or ($row.mode -in 'cpu','cpu-reference' -and $dip)){
            throw "Invalid DIP coverage $base"
        }
        $tx=[int]$row.txMode
        Assert-Av2Tx $p $tx
        if([long]$row.txFrames -ne [long]$p.tx_gpu.frames -or ($row.mode -in 'cpu','cpu-reference' -and $tx)){
            throw "Invalid TX coverage $base"
        }
        if([long]$row.storageBytes -ne [long]$p.storage.assigned -or
           [long]$row.storagePeakWS -ne [long]$p.storage.peak_working_set){throw "Invalid mapped storage counters $base"}
        $physical=$p.pools.recon
        if([int]$row.miniGop -ne [int]$p.host_timing.requested_mini_gop -or
           [int]$row.poolPolicy -ne [int]$p.pools.policy -or
           [int]$row.poolLazy -ne [int]$physical.deferred -or [int]$row.poolLive -ne [int]$physical.allocated -or
           [int]$row.poolReuse -ne [int]$physical.reused -or $physical.failed -or
           ($row.PSObject.Properties['poolChildren'] -and [int]$row.poolChildren -ne [int]$p.pools.children.count) -or
           ($p.pools.policy -eq 3 -and ($p.pools.children.count -ne 2 -or $p.pools.encdec.count -ne 2)) -or
           ($p.pools.policy -in 2,3 -and (!$physical.deferred -or $physical.deferred -ne $p.pools.references.count -or
            !$physical.allocated -or $physical.allocated -gt $physical.deferred)) -or
           [int]$row.poolRemoved -ne [int]$p.pools.removed.count -or
           [int]$row.poolParents -ne [int]$p.pools.parents.count -or
           [int]$row.poolWorkers -ne [int]$p.pools.workers.count -or
           [long]$row.poolReady -ne [long]$p.pools.ready.commit -or
           ($p.pools -and ([long]$row.childPeak -ne [long]$p.host_timing.child_peak_commit -or
            [long]$row.freeCommitMinFeed -ne [long]$p.host_timing.free_commit_min_feed))){
            throw "Invalid memory profile $base"
        }
        if($p.failures -or $p.mismatches -or ![double]::IsFinite([double]$row.seconds) -or [double]$row.seconds -le 0 -or [long]$row.frames -lt 1){throw "Invalid profile $base"}
        Assert-Av2JointRounds $p.joint_gpu
        if([long]$row.jointRounds -ne [long]$p.joint_gpu.rounds -or
           [long]$row.jointPairEvaluations -ne [long]$p.joint_gpu.pair_evaluations){throw "Joint CDEF workload mismatch $base"}
        if([int]$row.jointMode -ne [int]$p.joint_gpu.mode -or [int]$row.jointCalls -ne [int]$p.joint_gpu.compute.calls -or
           $p.joint_gpu.differences -or $p.joint_gpu.mode -eq 2){throw "Invalid joint CDEF profile $base"}
        if($row.mode -eq $Mode){
            $bands=[int]$p.cdef_gpu.band_rows
            if([int]$row.cdefRows -ne $bands -or $p.cdef_gpu.incomplete_rows -or
               ($null -ne $bandSetting -and $bands -ne $bandSetting)){throw "Inconsistent CDEF profile $base"}
            $bandSetting=$bands
            $pack=[int]$p.cdef_gpu.fused_batch
            $stage=[int]$p.cdef_gpu.staged+[int]$p.cdef_gpu.streamed
            $compact=[int]$p.cdef_gpu.compact
            Assert-Av2CdefBatch $p $pack $stage $compact
            if(($null -ne $compactSetting -and $compactSetting -ne $compact) -or
               [int]$row.cdefCompact -ne $compact -or ($null -ne $p.cdef_gpu.dense_bytes -and
               ([long]$row.cdefDenseBytes -ne $p.cdef_gpu.dense_bytes -or [long]$row.cdefCopiedBytes -ne $p.cdef_gpu.copied_bytes))){
                throw "CDEF score layout mismatch $base"
            }
            $compactSetting=$compact
            if(($null -ne $stageSetting -and $stageSetting -ne $stage) -or [int]$row.cdefStaged -ne $stage -or
               [long]$row.cdefUploadBytes -ne [long]$p.cdef_gpu.uploaded_bytes){throw "CDEF transfer mismatch $base"}
            $stageSetting=$stage
            if(($null -ne $fusedSetting -and $pack -ne $fusedSetting) -or
               [int]$row.cdefFused -ne $pack -or [long]$row.cdefBands -ne [long]$p.cdef_gpu.bands -or
               [long]$row.cdefDispatches -ne [long]$p.cdef_gpu.dispatches){throw "Inconsistent fused CDEF profile $base"}
            $fusedSetting=$pack
            if($p.cdef_gpu.device_bytes){
                $cw,$ch=$geometry.Split('x')|ForEach-Object {[int]$_}
                Assert-Av2BandGeometry $p $cw $ch
                $expected=[int]$p.cdef_gpu.requested_rows
                if($cw*$ch -gt 1920*1088){
                    $cap=[math]::Floor(3072/($cw/8))
                    if(!$expected -or $expected -gt $cap){$expected=$cap}
                }
                if($expected -ne $bands -or $p.cdef_gpu.copies -ne $p.cdef_gpu.compute.calls -or
                   $p.cdef_gpu.phase -ne 'complete' -or $p.cdef_gpu.copied_bytes -le 0 -or
                   $p.cdef_gpu.copied_bytes -gt $p.cdef_gpu.copies*$p.cdef_gpu.device_bytes){
                    throw "Invalid CDEF device copy $base"
                }
            }
            if($null -ne $p.cdef_gpu.submits){
                $perFrame=if($bands){[Math]::Ceiling([int]($geometry.Split('x')[1])/(8*$bands))}else{1}
                if($null -ne $p.cdef_gpu.bands -and $p.cdef_gpu.bands -ne $p.cdef_gpu.compute.calls*$perFrame){
                    throw "Invalid CDEF bands $base"
                }
                $perFrame=[math]::Ceiling($perFrame/[math]::Max(1,$pack))
                if([long]$row.cdefSubmits -ne $p.cdef_gpu.submits -or
                   $p.cdef_gpu.submits -ne $p.cdef_gpu.compute.calls*$perFrame){throw "Invalid CDEF submits $base"}
            }
            if([int]$row.localMode -ne [int]$p.local_gpu.mode -or $p.local_gpu.differences -or
               $p.local_gpu.mode -in 2,4 -or ($null -ne $localSetting -and $localSetting -ne [int]$row.localMode)){
                throw "Invalid local profile $base"
            }
            $localSetting=[int]$row.localMode
            Assert-Av2TipPack $p
            if([int]$row.tipPack -ne [int]$p.tip_pack.mode -or [long]$row.tipPacked -ne [long]$p.tip_pack.cells -or
               ($null -ne $packSetting -and [int]$row.tipPack -ne $packSetting)){throw "Inconsistent TIP packing $base"}
            $packSetting=[int]$row.tipPack
            if([int]$row.tipMode -ne [int]$p.tip_gpu.mode -or $p.tip_gpu.differences -or
               [int]$row.tipCalls -ne [int]$p.tip_gpu.compute.calls -or
               [int]$row.tipSkipped -ne [int]$p.tip_gpu.skipped -or
               [int]$row.tipMode -notin 0,1,3 -or ($row.tipMode -in '1','3' -and ![int]$row.tipCalls) -or
               ($null -ne $tipSetting -and $tipSetting -ne [int]$row.tipMode)){
                throw "Invalid TIP configuration $base"
            }
            $withoutDip=$withoutRmv -replace '-dip[1-8]$',''
            if(($dip -and $withoutRmv -ne "$withoutDip-dip$dip") -or (!$dip -and $withoutDip -ne $withoutRmv)){throw "Invalid DIP label $base"}
            if($dip){
                $dim=$geometry.Split('x')
                $tiles=0
                foreach($pair in @(@(16,16),@(32,32),@(64,64),@(16,32),@(32,16),@(32,64),@(64,32))){
                    $tiles+=[math]::Floor([int]$dim[0]/$pair[0])*[math]::Floor([int]$dim[1]/$pair[1])
                }
                if($p.dip_gpu.blocks -ne $tiles*$p.dip_gpu.frames){throw "Incorrect DIP grid size $base"}
            }
            $withoutTx=$withoutDip -replace '-tx[1-8]$',''
            if(($tx -and $withoutDip -ne "$withoutTx-tx$tx") -or (!$tx -and $withoutTx -ne $withoutDip)){throw "Invalid TX label $base"}
            $withoutRank=$withoutTx -replace '-rank(?:[1-9]|1[0-8])$',''
            if(($rank -and ($withoutTx -ne "$withoutRank-rank$rank" -or [long]$row.rankTiles -ne $p.rank_gpu.tiles)) -or
               (!$rank -and $withoutRank -ne $withoutTx)){throw "Invalid rank label $base"}
            $withoutReview=$withoutRank -replace '-review[1-6]$',''
            $review=[int]$row.reviewMode
            Assert-Av2Review $p $review
            if(($review -and ($withoutRank -ne "$withoutReview-review$review" -or
               $row.reviewCalls -ne ($p.review.calls -join ','))) -or
               (!$review -and $withoutReview -ne $withoutRank)){throw "Invalid review label $base"}
            $withoutCoherence=$withoutReview -replace '-cohere[1-3]$',''
            $coherence=[int]$row.coherenceMode
            Assert-Av2Coherence $p $coherence
            if(($coherence -and ($withoutReview -ne "$withoutCoherence-cohere$coherence" -or
                [long]$row.cells32 -ne $p.coherence.cells32 -or [long]$row.cells64 -ne $p.coherence.cells64 -or
                [long]$row.regions128 -ne $p.field.regions128)) -or
               (!$coherence -and $withoutCoherence -ne $withoutReview)){throw "Invalid motion coherence label $base"}
            $withoutRestore=$withoutCoherence -replace '-restore[1-4]$',''
            $policy=[int]$row.restoreMode
            $filter=$p.restore_filters
            if($policy -notin 0,1,2,3,4 -or $policy -ne [int]$filter.mode -or
               ($policy -and ($withoutCoherence -ne "$withoutRestore-restore$policy" -or !$filter.highest -or
                $filter.pictures -lt $filter.highest -or ($policy -ne 4 -and $filter.pictures -ne $filter.highest) -or
                [int]$row.restorePictures -ne $filter.pictures -or [int]$row.restoreHighest -ne $filter.highest)) -or
               (!$policy -and $withoutRestore -ne $withoutCoherence)){throw "Invalid filter policy $base"}
            $withoutGate=$withoutRestore -replace '-gate[1-4]$',''
            $gate=[int]$row.gateMode
            $g=$p.gate_gpu
            if($gate -notin 0,1,3 -or $gate -ne [int]$g.mode -or
               ($gate -and ($withoutRestore -ne "$withoutGate-gate$gate" -or !$g.classes -or !$g.pixels -or
                 $g.rejected -or $g.better -or [long]$row.gateWarp -ne $g.warp -or
                 [long]$row.gatePairs -ne $g.pairs -or [long]$row.gatePixels -ne $g.pixels)) -or
               (!$gate -and $withoutGate -ne $withoutRestore)){throw "Invalid GPU candidate gate $base"}
            $withoutTpl=$withoutGate -replace '-tpl[1-8]$',''
            $tpl=[int]$row.tplMode
            if($tpl -ne [int]$p.tpl_gpu.mode -or $tpl -notin 0,1,3,5,7 -or
               ($tpl -and ($withoutGate -ne "$withoutTpl-tpl$tpl" -or $p.tpl_gpu.differences -or $p.tpl_gpu.checked -or
                $p.tpl_gpu.sad_errors -or ($tpl -eq 7 -and (!$p.tpl_gpu.wide -or !$p.tpl_gpu.wide_sad -or
                 $p.tpl_gpu.wide -gt $p.tpl_gpu.consumed -or $p.tpl_gpu.wide_sad -gt $p.tpl_gpu.wide -or
                 $p.tpl_gpu.wide_sad -gt $p.tpl_gpu.sad -or [long]$row.tplWide -ne $p.tpl_gpu.wide -or
                 [long]$row.tplWideSad -ne $p.tpl_gpu.wide_sad)) -or ($tpl -ge 5 -and (!$p.tpl_gpu.sad -or $p.tpl_gpu.sad -gt $p.tpl_gpu.consumed -or
                 $p.tpl_gpu.winners -gt $p.tpl_gpu.sad -or [long]$row.tplSad -ne $p.tpl_gpu.sad -or
                 [long]$row.tplWinners -ne $p.tpl_gpu.winners)) -or
                ($tpl -ge 3 -and (!$p.tpl_gpu.slots -or !$p.tpl_gpu.cache_bytes -or !$p.tpl_gpu.plane_uploads -or
                 [long]$row.tplSlots -ne $p.tpl_gpu.slots -or [long]$row.tplReserved -ne $p.tpl_gpu.cache_bytes -or
                 [long]$row.tplHits -ne $p.tpl_gpu.cache_hits)) -or
                !$p.tpl_gpu.consumed -or !$p.tpl_gpu.submits -or !$p.tpl_gpu.uploaded_bytes -or
                $p.tpl_gpu.consumed -ne [long]$row.tplUsed -or $p.tpl_gpu.fallback -ne [long]$row.tplFallback -or
                $p.tpl_gpu.submits -ne [long]$row.tplSubmits -or $p.tpl_gpu.uploaded_bytes -ne [long]$row.tplUploads)) -or
               (!$tpl -and $withoutTpl -ne $withoutGate)){throw "Invalid GPU TPL search $base"}
            $withoutSplit=$withoutTpl -replace '-split[1-4]$',''
            $split=[int]$row.splitMode
            if($split -ne [int]$p.split_gpu.mode -or $split -notin 0,1,3 -or
               ($split -and ($withoutTpl -ne "$withoutSplit-split$split" -or $p.split_gpu.differences -or
                $p.split_gpu.checked -or !$p.split_gpu.tiles -or !$p.split_gpu.accepted -or !$p.split_gpu.pixels -or
                $p.split_gpu.accepted -ne [long]$row.splitBlocks -or $p.split_gpu.pixels -ne [long]$row.splitPixels)) -or
               (!$split -and $withoutSplit -ne $withoutTpl)){throw "Invalid GPU partition map $base"}
            $withoutPlan=$withoutSplit -replace '-plan[1-4]$',''
            $plan=[int]$row.planMode
            $blocks=[long]$p.plan_gpu.guided+[long]$p.plan_gpu.limited+[long]$p.plan_gpu.strict
            if($plan -ne [int]$p.plan_gpu.mode -or $plan -notin 0,1,3 -or
               ($plan -and ($withoutSplit -ne "$withoutPlan-plan$plan" -or $p.plan_gpu.differences -or
                $p.plan_gpu.checked -or !$p.plan_gpu.tiles -or !$blocks -or !$p.plan_gpu.pixels -or
                $blocks -ne [long]$row.planBlocks -or $p.plan_gpu.pixels -ne [long]$row.planPixels)) -or
               (!$plan -and $withoutPlan -ne $withoutSplit)){throw "Invalid GPU effort plan $base"}
            $withoutRd=$withoutPlan -replace '-rd[12]$',''
            $rd=[int]$row.rdMode
            if($rd -ne [int]$p.rd_distortion.mode -or $rd -notin 0,1 -or
               ($rd -and ($withoutPlan -ne "$withoutRd-rd1" -or $p.rd_distortion.differences -or
                $p.rd_distortion.checked -or !$p.rd_distortion.skipped_luma_pixels -or
                $p.rd_distortion.skipped_luma_pixels -ne [long]$row.rdSaved -or
                $p.rd_distortion.empty_residuals -ne [long]$row.rdEmpty -or
                $p.rd_distortion.gpu_predictions -ne [long]$row.rdGpu)) -or
               (!$rd -and $withoutRd -ne $withoutPlan)){throw "Invalid RD reuse $base"}
            $withoutFit=$withoutRd -replace '-fit[1-4]$',''
            $fit=[int]$row.fitMode
            $extraWarp=[long]$p.fit_gpu.stack+[long]$p.fit_gpu.refined+[long]$p.fit_gpu.compound
            if($fit -ne [int]$p.fit_gpu.mode -or $fit -notin 0,1,3 -or
               ($fit -and ($withoutRd -ne "$withoutFit-fit$fit" -or $p.fit_gpu.differences -or !$extraWarp -or
                $extraWarp -ne [int]$row.fitExtra -or $p.fit_gpu.checked -or
                $p.fit_gpu.regions -ne [int]$row.fitRegions -or $p.fit_gpu.votes -ne [int]$row.fitVotes)) -or
               (!$fit -and $withoutFit -ne $withoutRd)){throw "Invalid affine fit $base"}
            $withoutMoments=$withoutFit -replace '-moments[12]$',''
            $mom=[int]$row.momentsMode
            if($mom -ne [int]$p.tip_moments.mode -or $mom -notin 0,1 -or
               ($mom -and ($withoutFit -ne "$withoutMoments-moments1" -or $p.screen.errors -or !$p.screen.skipped_pixels -or
                $p.screen.checked -or $p.screen.queries -ne [int]$row.screen_queries -or
                $p.tip_moments.tiles -ne [int]$row.momentsTiles -or $p.tip_moments.frames -ne [int]$row.momentsMaps)) -or
               (!$mom -and $withoutMoments -ne $withoutFit)){throw "Invalid temporal variance $base"}
            $withoutMosaic=$withoutMoments -replace '-mosaic[1-4]$',''
            $mx=[int]$row.mosaicMode
            if($mx -ne [int]$p.mosaic_gpu.mode -or $mx -notin 0,1,3 -or $p.mosaic_gpu.differences -or
               ($mx -and ($withoutMoments -ne "$withoutMosaic-mosaic$mx" -or !$p.mosaic_gpu.used -or
                $p.mosaic_gpu.used -ne [int]$row.mosaicUsed -or $p.mosaic_gpu.checked -ne [int]$row.mosaicChecked)) -or
               (!$mx -and $withoutMosaic -ne $withoutMoments)){throw "Invalid partition map $base"}
            $policy=$withoutMosaic -replace '-lr[1-4]$',''
            $lr=[int]$row.lrMode
            if($lr -ne [int]$p.lr_gpu.mode -or $lr -notin 0,1,3 -or $p.lr_gpu.differences -or
               ($lr -and ($withoutMosaic -ne "$policy-lr$lr" -or !$p.lr_gpu.tiles -or $p.lr_gpu.checked -or
                $p.lr_gpu.skipped -ne [int]$row.lrSkipped -or $p.lr_gpu.compute.calls -ne [int]$row.lrProbes)) -or
               (!$lr -and $policy -ne $withoutMosaic)){throw "Invalid restoration screening $base"}
            $stem=$policy -replace '-rows[2-8]$',''
            $workers=[int]$p.tip_rows.workers
            if($workers -ne [int]$row.tipWorkers -or $p.tip_rows.audit -or $p.tip_rows.differences -or
               ($workers -and ($policy -ne "$stem-rows$workers" -or $p.tip_rows.time.calls -ne [int]$row.tipBuilds -or
                $p.tip_rows.rows -ne [int]$row.tipRows)) -or (!$workers -and $stem -ne $policy)){
                throw "Invalid TIP workers $base"
            }
            $budget=[int]$row.budgetMode
            $label=$stem -replace '-budget(?:[1-7]|9|1[13579]|2[13579])$',''
            Assert-Av2LayerBudget $p $budget
            if($budget -ne [int]$p.budget_gpu.mode -or $budget -notin 0,1,3,5,7,9,11,13,15,17,19,21,23,25,27,29 -or
               ($null -ne $budgetSetting -and $budgetSetting -ne $budget) -or
               ($budget -and ($stem -ne "$label-budget$budget" -or !$p.budget_gpu.changed -or
                $p.budget_gpu.checked -ne $p.budget_gpu.maps -or $p.budget_gpu.differences -or
                $p.budget_gpu.changed -ne [int]$row.budgetChanged -or $p.budget_gpu.qindex_delta -ne [int]$row.budgetDelta)) -or
               (!$budget -and $label -ne $stem)){throw "Invalid rate budget $base"}
            $budgetSetting=$budget
            $recon=[int]$row.reconMode
            if($recon -ne [int]$p.recon_gpu.mode -or $recon -notin 0,1,3,5,7 -or
               ($recon -ge 5 -and ($p.recon_gpu.satd_blocks -ne $p.tip_gpu.blocks -or
                 !$p.recon_gpu.satd_shortcuts -or $p.recon_gpu.satd_shortcuts -ne [long]$row.satdShortcuts -or
                 $p.recon_gpu.satd_shortcuts -gt $p.recon_gpu.satd_queries)) -or
               ($null -ne $reconSetting -and $reconSetting -ne $recon) -or
               ($recon -and (!$p.recon_gpu.blocks -or $p.tip_gpu.checked -or
                $p.recon_gpu.frames -ne $p.tip_gpu.compute.calls -or $p.recon_gpu.blocks -ne [long]$row.reconBlocks)) -or
               ($label -match '-recon([1-8])$' -and [int]$Matches[1] -ne $recon)){
                throw "Invalid reconstruction map $base"
            }
            $reconSetting=$recon
            if($label -match '-tip([1-3])(?:-recon[1-8])?$' -and [int]$Matches[1] -ne [int]$row.tipMode){
                throw "TIP profile label disagrees with the encoder $base"
            }
            $tipSetting=[int]$row.tipMode
            if([int]$row.planes -ne [int][bool]$p.planes_saved -or
               ($null -ne $planesSetting -and $planesSetting -ne [int]$row.planes)){
                throw "Mixed plane settings $base"
            }
            $planesSetting=[int]$row.planes
            if([int]$row.gdfReuse -ne [int]$p.gdf_reuse.mode -or $p.gdf_reuse.differences -or
               $p.gdf_reuse.mode -eq 2 -or ($null -ne $gdfSetting -and $gdfSetting -ne [int]$row.gdfReuse)){
                throw "Invalid GDF reconstruction profile $base"
            }
            $gdfSetting=[int]$row.gdfReuse
            $planeMode=[int]$row.gdfPlanes
            if($planeMode -notin 0,1 -or ($null -ne $gdfPlaneSetting -and $gdfPlaneSetting -ne $planeMode) -or
               [long]$row.gdfPlaneBytes -ne [long]$p.gdf_planes.uploaded_bytes -or
               [long]$row.gdfPlaneUnits -ne [long]$p.gdf_planes.units){throw "Invalid GDF plane profile $base"}
            Assert-Av2GdfPlanes $p $planeMode ([BitConverter]::ToUInt16($head,12)) ([BitConverter]::ToUInt16($head,14))
            $gdfPlaneSetting=$planeMode
        }
        if($row.mode -ne $Mode){
            if($p.mode -ne 0 -or $p.gpu -or $p.planes_saved -or $p.tip_gpu.bypassed -or [int]$row.submits -ne 0){throw 'Invalid SIMD control'}
        }elseif(!$p.gpu -or [int]$row.submits -le 0){throw 'No GPU dispatches'}
        # The loop decodes one stream per digest. A peer outside the selected
        # pair can own its quality log, e.g. the serial control for parallel TIP.
        $metricsBase=$base
        if(!(Test-Path -LiteralPath "$base.quality.json") -and !$quality[$row.sha256]){
            $peer=$allRows|Where-Object sha256 -eq $row.sha256|Select-Object -First 1
            if($peer.mode -notmatch '^[a-z0-9-]+$' -or $peer.round -notmatch '^[0-9]+$'){throw 'Invalid metrics peer'}
            $metricsBase="$dir/$($peer.round)-$($peer.mode)"
            if((Get-FileHash -LiteralPath "$metricsBase.ivf").Hash -ne $row.sha256){throw "Changed quality peer $metricsBase"}
        }
        if(Test-Path -LiteralPath "$metricsBase.quality.json"){
            $metric=Get-Content -LiteralPath "$metricsBase.quality.json" -Raw|ConvertFrom-Json
            if($metric.frames -ne [long]$row.frames -or $metric.bytes -ne [long]$row.bytes -or
               $null -eq $metric.vmaf -or ![double]::IsFinite($metric.vmaf)){throw "Metrics mismatch $base"}
            $quality[$row.sha256]=$metric
        }
    }
    $relative=@()
    $pairs=foreach($idx in 0..($cpu.Count-1)){
        $a=@($cpu | Where-Object round -eq "$idx")
        $b=@($gpu | Where-Object round -eq "$idx")
        if($a.Count -ne 1 -or $b.Count -ne 1){throw "Missing round $idx"}
        $qa=$quality[$a[0].sha256];$qb=$quality[$b[0].sha256]
        if(!$qa -or !$qb -or $qa.tonemapped1080p -ne $qb.tonemapped1080p){throw 'Inconsistent quality measurements'}
        if($ReferenceCrf -ge 0){
            $r=@($ref | Where-Object round -eq "$idx")
            if($r.Count -ne 1){throw "Missing CPU reference round $idx"}
            $qr=$quality[$r[0].sha256]
            if(!$qr -or $qr.tonemapped1080p -ne $qb.tonemapped1080p){throw 'Missing CPU reference quality'}
            $relative+=[pscustomobject]@{speedup=[double]$r[0].seconds/[double]$b[0].seconds;
                ratio=[double]$b[0].bytes/[double]$r[0].bytes;loss=$qr.vmaf-$qb.vmaf}
        }
        [pscustomobject]@{speedup=[double]$a[0].seconds/[double]$b[0].seconds;
            ratio=[double]$b[0].bytes/[double]$a[0].bytes;loss=$qa.vmaf-$qb.vmaf}
    }
    $stable=@($cpu.sha256|Sort-Object -Unique).Count -eq 1 -and @($gpu.sha256|Sort-Object -Unique).Count -eq 1 -and $cpu.Count -ge 2
    # Pool elapsed times for equal work, and expose spread. A single slow
    # CPU run can lift the pooled rate above the threshold on its own.
    $simdTime=$cpu|Measure-Object seconds -Minimum -Maximum -Sum
    $hybridTime=$gpu|Measure-Object seconds -Minimum -Maximum -Sum
    $frameCount=[long]$cpu[0].frames*$cpu.Count
    $worst=($pairs|Measure-Object speedup -Minimum).Minimum
    $size=($pairs|Measure-Object ratio -Maximum).Maximum
    $loss=($pairs|Measure-Object loss -Maximum).Maximum
    $shortest=($rows|Where-Object mode -ne cpu-reference|Measure-Object seconds -Minimum).Minimum
    $loads=@($cpu|Where-Object {[int]$_.deviceSamples -gt 0 -and $_.deviceGpuAvg -ne ''}|
        ForEach-Object {[double]$_.deviceGpuAvg})
    $coverage=@(foreach($sample in $cpu){
        $n=[long]$sample.deviceSamples
        $lost=[long]$sample.deviceMissing
        if($n -lt 0 -or $lost -lt 0){throw 'Invalid device sample count'}
        if($n){$n/($n+$lost)}else{0}
    })
    $minCoverage=($coverage|Measure-Object -Minimum).Minimum
    $peakMean=($loads|Measure-Object -Maximum).Maximum
    $quiet=$loads.Count -eq $cpu.Count -and $peakMean -le $MaxCpuDeviceLoad
    $extra=$null
    if($relative.Count){
        $extra=[pscustomobject]@{cpuCrf=$ReferenceCrf;stable=($ref.Count -ge 2 -and @($ref.sha256|Sort-Object -Unique).Count -eq 1);
            minSpeedup=($relative|Measure-Object speedup -Minimum).Minimum
            maxRatio=($relative|Measure-Object ratio -Maximum).Maximum
            maxLoss=($relative|Measure-Object loss -Maximum).Maximum}
    }
    [pscustomobject]@{scene=(Split-Path $files[3].Path -Leaf);device=$deviceName;rounds=$cpu.Count;frames=[int]$cpu[0].frames;
        crf=[int]$cpu[0].crf;reference=$extra;stable=$stable;minSeconds=$shortest;minSpeedup=$worst;maxRatio=$size;maxLoss=$loss;
        cpuSeconds=$simdTime.Sum;hybridSeconds=$hybridTime.Sum
        cpuFps=$frameCount/$simdTime.Sum;hybridFps=$frameCount/$hybridTime.Sum
        pooledSpeedup=$simdTime.Sum/$hybridTime.Sum;bestVsBest=$simdTime.Minimum/$hybridTime.Minimum
        cpuSpread=$simdTime.Maximum/$simdTime.Minimum;hybridSpread=$hybridTime.Maximum/$hybridTime.Minimum
        maxCpuDeviceLoad=$peakMean;quietControl=$quiet;minCpuTelemetryCoverage=$minCoverage;
        storageMapped=[int]$cpu[0].storageMapped;frameStorage=[int]$cpu[0].frameStorage;miLayout=[int]$cpu[0].miLayout;workerStorage=[int]$cpu[0].workerStorage
        geometry=$geometry;miniGop=[int]$cpu[0].miniGop;poolPolicy=[int]$cpu[0].poolPolicy
        scheme=$scheme
        passed=$gateUsed -and [int]$gpu[0].rootMode -notin 2,4,6,8,10,12,14,16,18,20,22,24,26,28,30,32,34,36 -and [int]$gpu[0].ray -notin 2,4,6 -and [int]$gpu[0].origin -ne 2 -and [int]$gpu[0].scout -notin 2,4,6 -and [int]$gpu[0].phase -notin 2,4,6,8 -and [int]$gpu[0].margin -notin 2,4,6,8 -and [int]$gpu[0].quota -notin 2,4,6 -and [int]$gpu[0].fan -notin 2,4,6 -and [int]$gpu[0].intraGate -notin 2,4,6 -and [int]$gpu[0].warpCache -notin 2,4 -and [int]$gpu[0].finalMode -notin 2,4,6,8 -and [int]$gpu[0].seedMode -notin 2,4,6 -and [int]$gpu[0].stopMode -notin 2,4,6,8,10,12,14 -and [int]$gpu[0].earlyMode -notin 2,4 -and [int]$gpu[0].keyAngleMode -notin 2,4 -and [int]$gpu[0].angleMode -notin 2,4 -and [int]$gpu[0].contestMode -notin 2,4,6,8,10 -and [int]$gpu[0].tip8Mode -ne 2 -and [int]$gpu[0].rmvMode -notin 2,4 -and [int]$gpu[0].dipMode -notin 2,4,6,8 -and [int]$gpu[0].txMode -notin 2,4,6,8 -and [int]$gpu[0].rankMode -notin 2,4,6,8,10,12,14,16,18 -and ![int]$gpu[0].reviewMode -and [int]$cpu[0].miniGop -eq 0 -and $geometry -eq '3840x2160' -and [int]$cpu[0].lp -eq 0 -and [int]$cpu[0].poolPolicy -in 0,1,2 -and $stable -and $quiet -and $worst -ge $MinSpeedup -and $size -le $MaxSizeRatio -and $loss -lt $MaxVmafLoss -and $shortest -ge $MinSeconds}
}
$totalCpu=($cases|Measure-Object cpuSeconds -Sum).Sum
$totalHybrid=($cases|Measure-Object hybridSeconds -Sum).Sum
[pscustomobject]@{mode=$Mode;scenes=@($cases);pooledSpeedup=$totalCpu/$totalHybrid;screenPassed=$seen.Count -ge 2 -and @($cases|Where-Object { !$_.passed }).Count -eq 0}
