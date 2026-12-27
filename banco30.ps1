#requires -Version 7.0
[CmdletBinding()]
param(
 [Parameter(Mandatory)][string]$Entrada,
 [Parameter(Mandatory)][string]$Directorio,
 [ValidateRange(0,9999999)][int]$Inicio=0,
 [ValidateRange(1,86400)][int]$Segundos=60,
 [ValidateRange(1,5)][int]$Rondas=1,
 [ValidateRange(2,64)][int]$Hilos=8,
 [ValidateRange(0,63)][int]$QP=30,
 [switch]$MedirCTU,[switch]$ExigirIdentidad,[switch]$Calidad,[switch]$Auditar
)
$ErrorActionPreference='Stop'
$src=(Resolve-Path -LiteralPath $Entrada).Path
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path -LiteralPath $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
$ff=Join-Path $PSScriptRoot 'ffmpeg.exe'
if(!(Test-Path -LiteralPath $ff)){$ff=Join-Path $PSScriptRoot 'ffmpeg/bin/ffmpeg.exe'}
if($Calidad){. "$PSScriptRoot/medir-calidad.ps1"}
$dir=(New-Item -ItemType Directory -Path $Directorio).FullName
$common=@('--inicio',$Inicio,'--hilos',$Hilos,'--qp',$QP,'--preset','faster','--flujo','--sin-perfil')
if($MedirCTU){$common+='--medir30'}
$order=@('CPU','RD29','RD30')
$rows=@()
Push-Location -LiteralPath $dir
try{
    for($round=1;$round -le $Rondas;$round++){
        if($round -gt 1){[array]::Reverse($order)}
        $jobs=$order
        if($Auditar -and $round -eq $Rondas){$jobs+='Auditoria'}
        foreach($name in $jobs){
            $id="$name-$round"
            $opts=switch($name){
                CPU {@('--modo','cpu')}
                RD29 {@('--modo','vulkan','--rd29')}
                RD30 {@('--modo','vulkan','--rd30')}
                Auditoria {@('--modo','vulkan','--auditar30','--diagnostico28','sync')}
            }
            $sec=if($name -eq 'Auditoria'){1}else{$Segundos}
            & $exe $src "$dir/$id.mkv" @common --segundos $sec @opts *> "$id.log"
            if($LASTEXITCODE){throw "Falló $id. Consulta $dir/$id.log"}
            $rep=Get-Content "$id.json" -Raw|ConvertFrom-Json
            $v=$rep.runs[-1];$z=$v.rd26
            if($name -in 'RD29','RD30','Auditoria'){
                $diag=$v.rd28
                if(!$diag -or $diag.devices -ne 1 -or $diag.errors -or !$diag.queue0_shared -or $v.rd22.isolated25){throw "Dispositivo no verificado en $id"}
                if($diag.paced_maps -and ($diag.offered -ne $diag.ran+$diag.cancelled -or $diag.ran -ne $v.rd19.submissions)){throw "Mapas sin resolver en $id"}
            }
            if($name -in 'RD30','Auditoria'){
                $s=$v.rd30
                if(!$s -or $s.errors -or $s.both_pending -gt $s.pairs -or $s.pairs*2 -gt $v.multi.built -or $s.sse_related -gt $s.sse_reuse){throw "Incoherencia RD30 en $id"}
                $t=$v.rd29
                if(!$t -or $rep.backend -ne 'RD30' -or $v.rd27.payload_hits -or $v.rd27.restored -or
                   $t.read -ne $v.rd28.reads -or $t.host_waits -gt $v.rd28.bands -or $t.peak -gt 4 -or
                   ($v.rd19.submissions -and (!$t.read -or $t.read -ge $t.equivalent28))){throw "Transferencia RD30 inválida en $id"}
            }
            if((Select-String -Path "$id.log" -Pattern 'idle=-4|DeviceLost|queue close -4') -or $rep.fallback25 -or $v.rd22.restarts25 -or $v.rd19.errors -or $v.multi.errors){throw "Error o sustitución en $id"}
            if($name -ne 'CPU'){
                $factor=if($z.policy -ge 5){32}else{16}
                if(!$z.blocks -or $z.options -ne (4*$z.blocks+$factor*$z.expanded) -or $v.rd18.errors){throw "RD inválido en $id"}
                if($name -eq 'Auditoria' -and ($z.checked_options -ne $z.options -or ($v.rd27.tree_nodes -and !$v.rd21.checked_trees))){throw 'Auditoría incompleta'}
            }
            $rows+=[pscustomobject]@{
                id=$id;motor=$name;ronda=$round;version=$rep.version;inicio=$Inicio;ancho=$v.width;alto=$v.height
                cuadros=$v.frames;fps=$v.fps;fps_sin_inicio=$v.steady_fps;bytes=$v.video_bytes;sha256=$v.sha256
                bloques=$z.blocks;opciones=$z.options;fraccionales=$z.fractional;comprobadas=$z.checked_options
                dispositivos=$v.rd28.devices;mapas=$v.rd19.submissions;bandas=$v.rd28.bands;cancelados=$v.rd28.cancelled
                pares=$v.rd30.pairs;doble_pendiente=$v.rd30.both_pending;mapas_secundarios=$v.rd30.peer_jobs;bytes_secundarios=$v.rd30.peer_bytes
                consultas=$v.rd30.prediction_reads;repetidas=$v.rd30.same_tile;sse=$v.rd30.sse_reuse;relacionados=$v.rd30.sse_related
                ctu=$v.dependencies30.ctus;izquierda_ms=$v.dependencies30.left.ms;arriba_ms=$v.dependencies30.above.ms
                diagonal_ms=$v.dependencies30.above_right.ms;referencia_ms=$v.dependencies30.reference.ms;espera_plan_ms=$v.dependencies30.source_wait_ms
                lectura=$v.rd28.reads;equivalente=$v.rd29.equivalent28;locales=$v.rd29.local_copies
                esperas=$v.rd29.host_waits;pico=$v.rd29.peak;timeline=$v.rd29.timeline;arboles_omitidos=$v.rd29.tree_skips
                omitidos=$v.rd28.bypassed;igual_a_rd29=$null
                proteccion_uhd=$v.rd22.uhd_guard;cuarto=$z.quarter;complejos=$z.protected_complex;cola=$z.peak_queue;restaurados=$v.rd27.restored
                coincidencias=$v.rd27.payload_hits;nodos=$v.rd27.tree_nodes;exactos=$v.rd27.exact_zero
                enteros_confirmados=$z.integer_confirmed;omisiones_residuo=$z.skip_residual;mezclas_cortas=$z.merge_short;reinicios=$v.rd22.restarts25
                vs_cpu_pct=$null;vs_rd29_pct=$null;delta_bytes_pct=$null;VMAF=$null;PSNR=$null;SSIM=$null;delta_vmaf=$null;objetivo=$null
            }
            $rows|Export-Csv pasadas.csv -Encoding utf8
        }
    }
    $runs=@($rows|Where-Object motor -ne 'Auditoria')
    if(@($runs.cuadros|Sort-Object -Unique).Count -ne 1){throw 'Fotogramas diferentes'}
    if($Calidad){
        foreach($g in $runs|Group-Object sha256){
            $r=$g.Group[0]
            $model=if($r.ancho -ge 3840){'vmaf_4k_v0.6.1'}else{'vmaf_v0.6.1'}
            $m=Get-QualityMetrics $r.id "$($r.id).mkv" $r.cuadros $model
            foreach($item in $g.Group){$item.VMAF=$m.VMAF;$item.PSNR=$m.PSNR;$item.SSIM=$m.SSIM}
        }
    }
    foreach($r in $runs){
        $cpu=$runs|Where-Object {$_.ronda -eq $r.ronda -and $_.motor -eq 'CPU'}
        $old=$runs|Where-Object {$_.ronda -eq $r.ronda -and $_.motor -eq 'RD29'}
        $r.igual_a_rd29=$r.sha256 -eq $old.sha256
        if(!$r.sha256){throw "Falta SHA-256 de $($r.id)"}
        if($r.motor -eq 'RD30' -and !$r.igual_a_rd29){
            Write-Warning "Pistas distintas entre RD29 y RD30 en $($r.id). Revisar hash y métricas por pista."
        }
        $r.vs_cpu_pct=100*($r.fps_sin_inicio/$cpu.fps_sin_inicio-1)
        $r.vs_rd29_pct=100*($r.fps_sin_inicio/$old.fps_sin_inicio-1)
        $r.delta_bytes_pct=100*($r.bytes/$cpu.bytes-1)
        if($Calidad){
            $r.delta_vmaf=$r.VMAF-$cpu.VMAF
            $r.objetivo=$r.vs_cpu_pct -ge 100 -and $r.delta_vmaf -gt -1 -and [math]::Abs($r.delta_bytes_pct) -le 5
        }
    }
    $rows|Export-Csv pasadas.csv -Encoding utf8
    $diff=@($runs|Where-Object {$_.motor -eq 'RD30' -and !$_.igual_a_rd29})
    if($diff.Count -and ($ExigirIdentidad -or !$Calidad)){throw 'Hay pistas distintas. Consulta pasadas.csv. Usa -Calidad para medir cada pista.'}
    $runs|Select-Object id,igual_a_rd29,fps,fps_sin_inicio,vs_cpu_pct,vs_rd29_pct,delta_vmaf,delta_bytes_pct,objetivo
}finally{Pop-Location}
