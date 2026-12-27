$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$dir=Join-Path $root ('build/test-'+[guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $dir | Out-Null
$exe=Join-Path $root 'bin/vulkanvvc.exe'
$ff=Join-Path $root 'ffmpeg/bin/ffmpeg.exe'
$fp=Join-Path $root 'ffmpeg/bin/ffprobe.exe'
$src=Join-Path $dir 'test.mkv'
$dest=Join-Path $dir 'result.mkv'
& $ff -v error -nostdin -n -f lavfi -i 'testsrc2=size=640x360:rate=24:duration=3' -f lavfi -i 'anullsrc=cl=stereo:r=48000:d=3' -c:v ffv1 -pix_fmt yuv420p10le -c:a flac $src
if($LASTEXITCODE){throw 'Crear muestra'}
& $exe $src $dest --modo comparar --segundos 2 --inicio 0.5 --hilos 4
if($LASTEXITCODE){throw 'Prueba de paridad'}
$r=Get-Content -Raw "$dir/result.json" | ConvertFrom-Json
if(!$r.identical -or $r.runs.Count -ne 2 -or $r.runs[1].gpu.batches -lt 1 -or $r.runs[0].stages.Count -lt 4){throw 'Perfil incompleto'}
$s=(& $fp -v error -count_frames -show_streams -of json $dest | ConvertFrom-Json).streams
if($s[0].nb_read_frames -ne 48 -or $s[0].codec_name -ne 'vvc' -or $s[1].codec_name -ne 'flac'){throw 'Comprobacion de pistas'}
& $exe $src "$dir/control.mkv" --modo cpu --qp 30 --segundos 2 --inicio 0.5 --hilos 4 --sin-perfil
if($LASTEXITCODE){throw 'Control'}
$control=Get-Content -Raw "$dir/control.json" | ConvertFrom-Json
if($control.runs[0].sha256 -ne $r.runs[0].sha256 -or $control.runs[0].stages.Count -ne 0){throw 'El perfil cambia el flujo'}
$before=(Get-FileHash $dest).Hash
$PSNativeCommandUseErrorActionPreference=$false
$ErrorActionPreference='Continue'
try {
    $rejection=& $exe $src $dest --modo cpu 2>&1
} finally {
    $ErrorActionPreference='Stop'
}
if($LASTEXITCODE -ne 1 -or "$rejection" -notmatch 'ya existe|nombre MKV nuevo' -or (Get-FileHash $dest).Hash -ne $before){throw 'Proteccion de salida'}
Write-Output 'Sobrescritura rechazada correctamente'
$tzFile=Join-Path $dir 'tz-test.mkv'
& $exe $src $tzFile --modo comparar --segundos 2 --inicio 0.5 --hilos 4 --auditar-tz --tz-min 16 --tz-limite 320
if($LASTEXITCODE){throw 'Prueba TZ'}
$tz=Get-Content -Raw "$dir/tz-test.json" | ConvertFrom-Json
$v=$tz.runs[1].tz_gpu
if(!$tz.identical -or $v.checked -lt 1 -or $v.checked -ne $v.candidates -or $v.errors -ne 0 -or $v.grids -gt 320 -or $tz.runs[1].sha256 -ne $r.runs[0].sha256){
    throw 'Resultados incorrectos en Vulkan TZ'
}
foreach($case in 'compact','hierarchy'){
    $flags=@(if($case -eq 'compact'){'--tz'}else{'--tz-jerarquia','--auditar-tz'})
    & $exe $src "$dir/$case.mkv" --modo comparar --segundos 2 --inicio 0.5 --hilos 4 --tz-lotes 2 --tz-min 16 --tz-limite 320 @flags
    if($LASTEXITCODE){throw "Prueba $case"}
    $report=Get-Content -Raw "$dir/$case.json" | ConvertFrom-Json
    $v=$report.runs[1].tz_gpu
    if(!$report.identical -or $v.errors -or $v.slots -ne 2 -or $v.row_hits -lt 1 -or $v.grids -ne 320){throw "Resultados $case"}
    if($case -eq 'compact' -and $v.output_bytes -ne 12*$v.grids){throw 'Salida compacta'}
    if($case -eq 'hierarchy' -and (!$v.hierarchy -or $v.pruned -lt 1 -or $v.checked -ne $v.candidates)){throw 'Poda TZ'}
}
& $exe $src "$dir/flow.mkv" --modo comparar --flujo --raster-simd --control-serie --segundos 2 --inicio 0.5 --hilos 4
if($LASTEXITCODE){throw 'Prueba de flujo'}
$flow=Get-Content -Raw "$dir/flow.json" | ConvertFrom-Json
if(!$flow.identical -or $flow.runs[0].pipeline -or !$flow.runs[1].pipeline -or !$flow.runs[1].raster_simd -or $flow.runs[0].raster_simd -or $flow.runs[1].sha256 -ne $r.runs[0].sha256){throw 'Paridad de flujo'}
& $exe $src "$dir/filters.mkv" --modo comparar --segundos 2 --inicio 0.5 --hilos 4 --dmvr 128 --tr8 128 --sao 128 --tr16 128 --tr32 128 --sao-bo 128 --alf 128 --auditar-filtros
if($LASTEXITCODE){throw 'Filtros GPU'}
$filter=Get-Content -Raw "$dir/filters.json" | ConvertFrom-Json
if(!$filter.identical -or $filter.runs[1].filters.dmvr.checked -ne (26*128)){throw 'DMVR'}
foreach($key in 'transform8','sao'){
    $metric=$filter.runs[1].filters.$key
    if($metric.checked -ne (128*64) -or $metric.errors -ne 0){throw "Auditoria $key"}
}
foreach($key in 'transform16','transform32','offset','alf'){
    $metric=$filter.runs[1].filters.$key
    if(!$metric.checked -or $metric.checked -ne $metric.values -or $metric.errors){throw "Auditoria $key"}
}
& $exe $src "$dir/noaudit.mkv" --modo comparar --segundos 2 --inicio 0.5 --hilos 4 --dmvr 128 --tr8 128 --sao 128 --tr16 128 --tr32 128 --sao-bo 128 --alf 128
if($LASTEXITCODE){throw 'Filtros sin auditoria'}
$plain=Get-Content -Raw "$dir/noaudit.json"|ConvertFrom-Json
if(!$plain.identical -or $plain.runs[1].sha256 -ne $r.runs[0].sha256){throw 'Paridad de filtros'}
& $exe $src "$dir/adaptive.mkv" --modo comparar --segundos 2 --inicio 0.5 --hilos 4 --dinamico
if($LASTEXITCODE){throw 'Prueba dinamica'}
$adaptive=Get-Content -Raw "$dir/adaptive.json"|ConvertFrom-Json
if(!$adaptive.identical -or $adaptive.runs[1].filters.transform8.samples -lt 8){throw 'Muestreo incompleto'}
if($adaptive.comparison.Count -ne 2 -or $adaptive.comparison[0].median_ms -ne $adaptive.runs[0].wall_ms){throw 'Mediana'}
& $exe $src "$dir/classic.mkv" --modo vulkan --qp 30 --segundos 2 --inicio 0.5 --hilos 4 --dinamico --sondeo-clasico
if($LASTEXITCODE){throw 'Control de sondeo'}
$classic=Get-Content -Raw "$dir/classic.json"|ConvertFrom-Json
if($classic.runs[0].sha256 -ne $adaptive.runs[0].sha256 -or $classic.runs[0].filters.dmvr.eligible -ne $adaptive.runs[1].filters.dmvr.eligible){throw 'Paridad de sondeo'}
& $exe $src "$dir/tuned.mkv" --modo auto --segundos 2 --inicio 0.5 --hilos 4 --dinamico --repetir 1
if($LASTEXITCODE){throw 'Calibracion'}
$tuned=Get-Content -Raw "$dir/tuned.json"|ConvertFrom-Json
$best=$tuned.tuning.candidates | Where-Object {$_.median_ms -gt 0} | Sort-Object median_ms | Select-Object -First 1
if(!$best -or $best.name -ne $tuned.tuning.selected -or $tuned.runs[0].sha256 -ne $r.runs[0].sha256){throw 'Seleccion incorrecta'}
& $exe $src "$dir/reuse.mkv" --modo auto --segundos 2 --inicio 0.5 --hilos 4 --dinamico --repetir 1
if($LASTEXITCODE){throw 'Perfil persistente'}
$cache=Get-Content -Raw "$dir/reuse.json"|ConvertFrom-Json
if(!$cache.tuning.cache_hit -or $cache.runs[0].sha256 -ne $r.runs[0].sha256){throw 'Cache'}
& $exe $src "$dir/parts.mkv" --modo cpu --segundos 0 --hilos 4 --qp 30 --segmentos 3 --flujo
if($LASTEXITCODE){throw 'Segmentos'}
$s=(& $fp -v error -count_frames -show_streams -of json "$dir/parts.mkv"|ConvertFrom-Json).streams
if($s[0].nb_read_frames -ne 72 -or $s[1].codec_name -ne 'flac'){throw 'Union de segmentos'}
& $ff -v error -xerror -i "$dir/parts.mkv" -map 0:v -f null -
if($LASTEXITCODE){throw 'Decodificacion de segmentos'}
& $exe $src "$dir/pictures.mkv" --modo comparar --segundos 2 --inicio 0.5 --hilos 4 --tz-jerarquia --tz-min 16 --tz-imagen 8 --tz-limite 0 --auditar-tz
if($LASTEXITCODE){throw 'Presupuesto TZ'}
$p=Get-Content -Raw "$dir/pictures.json"|ConvertFrom-Json
$grid=$p.runs[1].tz_gpu
if(!$p.identical -or $grid.pictures -lt 2 -or $grid.grids -gt 8*$grid.pictures -or $grid.checked -ne $grid.candidates -or $grid.errors){throw 'Distribucion por imagen'}
if($grid.grids -ne ($p.runs[1].gpu.batches-$grid.multi_batches+$grid.grouped_regions) -or $grid.speculative_candidates%4 -or $grid.speculative_candidates -gt (4*$grid.grids)){throw 'Contadores de cola'}
$oldFence=$env:VV_TZ_FENCE
try {
    $env:VV_TZ_FENCE='1'
    & $exe $src "$dir/single.mkv" --modo vulkan --qp 30 --segundos 2 --inicio 0.5 --hilos 1 --tz-jerarquia --tz-min 16 --tz-limite 64 --auditar-tz
    if($LASTEXITCODE){throw 'Cola individual'}
    $single=(Get-Content -Raw "$dir/single.json"|ConvertFrom-Json).runs[0].tz_gpu
    if($single.timeline -or $single.grids -ne 64 -or $single.checked -ne $single.candidates -or $single.errors){throw 'Fence'}
} finally { $env:VV_TZ_FENCE=$oldFence }
if(!($p.runs[0].stages.stage -contains 'P_TZ_GRID')){throw 'Fases de movimiento'}
& $exe $src "$dir/rtx.mkv" --modo auto --ajustar-rtx --inicio 0.5 --segundos 2 --hilos 4 --repetir 1 --sin-cache
if($LASTEXITCODE){throw 'Ajuste RTX'}
$rx=Get-Content -Raw "$dir/rtx.json"|ConvertFrom-Json
if($rx.tuning.candidates.Count -ne 7 -or $rx.tuning.reference_sha256 -ne $rx.runs[0].sha256 -or $rx.threads -ne $rx.runs[0].threads){throw 'Ajuste incompatible'}
& $exe $src "$dir/ctu.mkv" --modo comparar --segundos 2 --inicio 0.5 --hilos 4 --cuadros 4 --flujo --tz-jerarquia --tz-min 16 --tz-imagen 32 --tz-limite 0 --subpel 128 --fusion --tr8 128 --tr16 128 --auditar-tz --auditar-filtros
if($LASTEXITCODE){throw 'CTU + MCTF'}
$ctu=Get-Content -Raw "$dir/ctu.json"|ConvertFrom-Json
$g=$ctu.runs[1]
if(!$ctu.identical -or $g.tz_gpu.ctu_selected -lt 1 -or $g.tz_gpu.checked -ne $g.tz_gpu.candidates -or $g.fusion.errors -or !$g.fusion.levels -or !$g.filters.subpel.checked -or $g.filters.subpel.checked -ne $g.filters.subpel.values -or $g.max_parallel_frames -ne 4){throw 'Auditoria de CTU'}
& $exe $src "$dir/stripes.mkv" --modo comparar --segundos 2 --hilos 4 --flujo --raster-simd --franjas 24 --auditar-filtros
if($LASTEXITCODE){throw 'Franjas MCTF'}
$st=Get-Content -Raw "$dir/stripes.json"|ConvertFrom-Json
$t=$st.runs[1].stripes
if(!$st.identical -or !$t.local -or $t.peak -lt 192 -or $t.checked -ne $t.candidates -or $t.errors -or $t.upload_bytes -ge $t.legacy_input_bytes){throw 'Auditoria de franjas'}
& $exe $src "$dir/trio.mkv" --modo trio --segundos 2 --hilos 4 --repetir 1 --sin-perfil
if($LASTEXITCODE){throw 'Comparacion de tres rutas'}
$tr=Get-Content -Raw "$dir/trio.json"|ConvertFrom-Json
if(!$tr.identical -or $tr.comparison.Count -ne 3 -or $tr.runs[0].pipeline -or $tr.runs[0].raster_simd -or !$tr.runs[1].raster_simd -or !$tr.runs[1].pipeline -or $tr.runs[1].gpu.batches -or !$tr.runs[2].stripes.batches){throw 'Rutas incorrectas'}
foreach($variant in 'inter','inter-vram'){
    & $exe $src "$dir/$variant.mkv" --modo comparar --segundos 2 --inicio 0.5 --hilos 4 --flujo "--$variant" --tz-min 16 --tz-lotes 2 --tz-limite 320 --auditar-tz
    if($LASTEXITCODE){throw "Prueba $variant"}
    $pair=Get-Content -Raw "$dir/$variant.json"|ConvertFrom-Json
    $grid=$pair.runs[1].tz_gpu
    if(!$pair.identical -or !$grid.inter -or $grid.checked -lt 1 -or $grid.checked -ne $grid.candidates -or $grid.errors -or $pair.runs[0].sha256 -ne $r.runs[0].sha256){throw "Paridad $variant"}
    if($variant -eq 'inter-vram' -and !$grid.hierarchy){throw 'Jerarquia de referencias'}
    if(!($pair.runs[0].stages.stage -contains 'F_InterSearch_xPatternRefinement')){throw 'Perfil de refinamiento'}
}
foreach($variant in 'dense','frequent'){
    $extra=@()
    if($variant -eq 'frequent'){$extra=@('--inter-vram')}
    & $exe $src "$dir/$variant.mkv" --modo comparar --segundos 2 --inicio 0.5 --hilos 4 --flujo --inter-denso --tz-min 16 --tz-lotes 2 --tz-limite 320 --auditar-tz @extra
    if($LASTEXITCODE){throw "Prueba $variant"}
    $pair=Get-Content -Raw "$dir/$variant.json"|ConvertFrom-Json
    $grid=$pair.runs[1].tz_gpu
    if(!$pair.identical -or !$grid.dense -or $grid.checked -lt 1 -or $grid.checked -ne $grid.candidates -or $grid.errors -or $pair.runs[0].sha256 -ne $r.runs[0].sha256){throw "Paridad $variant"}
    if($grid.used_ahead -gt $grid.ahead -or $grid.cross_trials[0] -eq 0 -or $grid.cross_trials[1] -eq 0){throw "Predicciones $variant"}
}
& $exe $src "$dir/field.mkv" --modo comparar --segundos 2 --inicio 0.5 --hilos 4 --flujo --auditar-campo --sin-perfil
if($LASTEXITCODE){throw 'Campo exacto'}
$pair=Get-Content -Raw "$dir/field.json"|ConvertFrom-Json
$f=$pair.runs[1].field
if(!$pair.identical -or $pair.runs[0].sha256 -ne $r.runs[0].sha256 -or !$f.enabled -or $f.turbo -or !$f.maps -or $f.checked -ne $pair.runs[1].gpu.blocks -or $f.wrong -or $f.short_scans -or $f.split_skips){throw 'Campo exacto o mapa incompleto'}
& $exe $src "$dir/turbo.mkv" --modo vulkan --qp 30 --segundos 2 --inicio 0.5 --hilos 4 --flujo --campo-turbo --sin-perfil
if($LASTEXITCODE){throw 'Campo turbo'}
$fast=(Get-Content -Raw "$dir/turbo.json"|ConvertFrom-Json).runs[0]
if(!$fast.field.turbo -or !$fast.field.pictures -or $fast.frames -ne 48){throw 'Campo turbo incompleto'}
if(($f.classes|Measure-Object -Sum).Sum -ne $f.checked -or $f.direct){throw 'Clasificacion o auditoria'}
if($fast.field.direct -gt $fast.field.uploads -or ($fast.field.classes|Measure-Object -Sum).Sum -ne $fast.gpu.blocks){throw 'Contadores de campo'}
& "$root/banco-calidad.ps1" -Video $src -Destino "$dir/quality" -Inicio 0 -Segundos 1 -Hilos 4 -Rondas 1
if(!(Test-Path "$dir/quality/informe.html")){throw 'Informe de calidad'}
$metrics=Get-Content -Raw "$dir/quality/calidad.json"|ConvertFrom-Json
if($metrics.Count -ne 3 -or $metrics[0].SHA256 -ne $metrics[1].SHA256 -or !$metrics[2].VMAF -or !$metrics[2].SSIM){throw 'Banco de calidad'}
if(!$r.runs[0].ctu_dependencies.count -or ($f.fanout|Measure-Object -Sum).Sum -ne $f.pictures){throw 'Perfil CTU o referencias'}
& $exe $src "$dir/scenes.mkv" --escenas --energia --modo vulkan --flujo --sin-perfil --qp 30 --segundos 2 --hilos 4
if($LASTEXITCODE){throw 'Modo Escenas'}
$scene=(Get-Content -Raw "$dir/scenes.json"|ConvertFrom-Json).runs[0]
if(!$scene.field.pictures -or ($scene.field.scenes|Measure-Object -Sum).Sum -ne $scene.field.pictures -or !$scene.energy.cpu_seconds -or $scene.frames -ne 48){throw 'Politicas o telemetria'}
if(!$scene.field.preplanned -or !$scene.field.tree_nodes -or $scene.field.rd_candidates -ne 9*$scene.gpu.blocks){throw 'Arboles o costes RD'}
& "$root/banco-sostenido.ps1" -Video $src -Desde 0 -Destino "$dir/sostenido" -Segundos 1 -Hilos 4
$pair529=Get-Content "$dir/sostenido/sostenido.json" -Raw|ConvertFrom-Json
if($pair529.Frames -ne 24 -or !$pair529.Calidad.Elegido -or !$pair529.Vulkan.VMAF){throw 'Banco sostenido'}
& $exe $src "$dir/plan.mkv" --modo vulkan --plan7 --auditar-campo --sin-perfil --qp 30 --segundos 2 --hilos 4
if($LASTEXITCODE){throw 'Plan7'}
$z=(Get-Content -Raw "$dir/plan.json"|ConvertFrom-Json).runs[0]
$tiles=$z.field.pictures*20*12
if(!$tiles -or $z.plan7.checked -ne $tiles -or $z.field.wrong -or
   ($z.plan7.actions|Measure-Object -Sum).Sum -ne $tiles -or ($z.plan7.shapes|Measure-Object -Sum).Sum -ne $tiles -or
   ($z.plan7.modes|Measure-Object -Sum).Sum -ne $tiles){throw 'Contadores Plan7'}
# Tiny inputs may finish before the first Vulkan plan is consumed. Check live
# decision queries on the real film benchmark, and validate every tile here.
if($z.plan7.quick -gt $tiles -or $z.plan7.paired -gt $z.field.pictures){throw 'Limites del plan'}
foreach($variant in 'audit','live'){
    $flags=@()
    if($variant -eq 'audit'){$flags+='--auditar-directo'}
    & $exe $src "$dir/direct-$variant.mkv" --modo comparar --segundos 2 --inicio 0.5 --hilos 4 --qp 30 --sin-perfil --directo 256 @flags
    if($LASTEXITCODE){throw "Directo $variant"}
    $pair=Get-Content "$dir/direct-$variant.json" -Raw|ConvertFrom-Json
    $v=$pair.runs[1]
    if(!$pair.identical -or $v.direct.dmvr_winners -ne 256 -or $v.filters.sao_all.jobs -ne 256 -or
       $v.tz_gpu.grids -ne 256 -or $v.tz_gpu.errors -or $v.filters.dmvr.errors -or $v.filters.sao_all.errors){throw 'Cobertura de sustituciones'}
    if($variant -eq 'audit'){
        if($v.tz_gpu.checked -ne $v.tz_gpu.candidates -or $v.filters.sao_all.checked -ne 104*256 -or
           $v.direct.dmvr_verified -ne 256 -or $v.filters.dmvr.checked -ne 26*256){throw 'Auditoria directa'}
        $hashDirect=$v.sha256
    }elseif($v.sha256 -ne $hashDirect -or $v.filters.sao_all.checked -or $v.filters.dmvr.checked -or $v.tz_gpu.checked){throw 'Ruta directa sin auditoria'}
}
foreach($variant in 'audit','live'){
    $flags=@()
    if($variant -eq 'audit'){$flags+='--auditar-directo'}
    & $exe $src "$dir/lotes-$variant.mkv" --modo comparar --segundos 2 --inicio 0.5 --hilos 4 --qp 30 --sin-perfil --lotes 0 @flags
    if($LASTEXITCODE){throw "Lotes $variant"}
    $pair=Get-Content "$dir/lotes-$variant.json" -Raw|ConvertFrom-Json
    $v=$pair.runs[1]
    $o=$v.overlap
    if(!$pair.identical -or $v.sha256 -ne $hashDirect -or !$o.sao_yield -or $o.sao_yield -ne $o.sao_resume -or
       !$o.dmvr_prefix_blocks -or !$o.tz_prefix_candidates -or $o.peak_filter_jobs -gt 256 -or
       ($o.sao_resume+$o.dmvr_packets) -ne ($o.merged_packets+$v.filters.sao_all.batches+$v.filters.dmvr.batches)){
        throw 'Lotes pendientes, cobertura o hash'
    }
    if($variant -eq 'audit' -and ($v.direct.dmvr_verified -ne $v.filters.dmvr.jobs -or
       $v.filters.sao_all.checked -ne $v.filters.sao_all.values -or $v.tz_gpu.checked -ne $v.tz_gpu.candidates)){
        throw 'Auditoria de lotes'
    }
}
foreach($variant in 'audit','live'){
    $flags=@()
    if($variant -eq 'audit'){$flags+='--auditar-directo'}
    & $exe $src "$dir/continuo-$variant.mkv" --modo comparar --segundos 2 --inicio 0.5 --hilos 4 --qp 30 --sin-perfil --continuo 16 @flags
    if($LASTEXITCODE){throw "Continuo $variant"}
    $pair=Get-Content "$dir/continuo-$variant.json" -Raw|ConvertFrom-Json
    $v=$pair.runs[1]
    $c=$v.continuous
    if(!$pair.identical -or $v.sha256 -ne $hashDirect -or !$c.frame_dispatch -or !$c.frame_blocks -or
       !$v.tz_gpu.grids -or !$v.overlap.dmvr_packets -or !$v.overlap.sao_resume -or
       $v.overlap.sao_resume -ne $v.overlap.sao_yield -or $v.overlap.sao_resume -gt 16*$v.frames -or
       $v.tz_gpu.grids -gt 16*$v.frames -or $v.overlap.dmvr_packets -gt 16*$v.frames -or
       $c.dispatch_total -ne ($v.gpu.batches+$c.frame_dispatch+$v.filters.sao_all.batches+$v.filters.dmvr.batches)){
        throw 'Cuotas, conteo o hash de Continuo'
    }
    if($variant -eq 'audit' -and (!$v.field.checked -or $v.field.wrong -or $v.tz_gpu.checked -ne $v.tz_gpu.candidates -or
       $v.filters.dmvr.checked -ne $v.filters.dmvr.values -or $v.filters.sao_all.checked -ne $v.filters.sao_all.values)){
        throw 'Auditoria de Continuo'
    }
}
foreach($mask in 1,2,4,8,15){
    $flags=@()
    if($mask -eq 15){$flags+='--auditar-directo'}
    & $exe $src "$dir/adapt-$mask.mkv" --modo comparar --segundos 2 --inicio 0.5 --hilos 4 --qp 30 --sin-perfil --adaptativo 8 --etapas $mask @flags
    if($LASTEXITCODE){throw "Adaptativo $mask"}
    $pair=Get-Content "$dir/adapt-$mask.json" -Raw|ConvertFrom-Json
    $v=$pair.runs[1]
    $c=$v.continuous
    $f=$v.adaptive
    if(!$pair.identical -or $v.sha256 -ne $hashDirect -or $f.mask -ne $mask -or
        $f.complete_grids -ne $v.tz_gpu.grids -or $v.overlap.tz_prefix_candidates -or
        $v.overlap.sao_yield -ne $v.overlap.sao_resume -or $v.tz_gpu.grids -gt 8*$v.frames -or
        $v.overlap.dmvr_packets -gt 8*$v.frames -or $v.overlap.sao_resume -gt 8*$v.frames){
        throw "Paridad o cuotas adaptativas $mask"
    }
    $lanes=@($v.gpu.batches,$v.filters.dmvr.batches,$v.filters.sao_all.batches,$c.frame_dispatch)
    for($i=0;$i -lt 4;$i++){
        if([bool]$lanes[$i] -ne [bool]($mask -band (1 -shl $i))){throw "Cobertura $mask etapa $i"}
    }
    if($mask -eq 15 -and (!$v.field.checked -or $v.field.wrong -or $v.tz_gpu.checked -ne $v.tz_gpu.candidates -or
        $v.filters.dmvr.checked -ne $v.filters.dmvr.values -or $v.filters.sao_all.checked -ne $v.filters.sao_all.values)){
        throw 'Auditoria adaptativa'
    }
}
foreach($variant in 'audit','live','control'){
    $flags=@('--modo','comparar','--regional')
    if($variant -eq 'audit'){$flags+='--auditar-campo'}
    if($variant -eq 'control'){$flags=@('--modo','cpu','--regional-cpu')}
    & $exe $src "$dir/regional-$variant.mkv" @flags --segundos 2 --inicio 0.5 --hilos 4 --qp 30 --sin-perfil
    if($LASTEXITCODE){throw "Regional $variant"}
    $pair=Get-Content "$dir/regional-$variant.json" -Raw|ConvertFrom-Json
    $v=$pair.runs[-1]
    $g=$v.regional
    if(!$g -or $v.sha256 -ne $hashDirect -or $g.errors){throw "Hash regional $variant"}
    if($variant -eq 'control'){
        if($v.gpu.batches -or $g.device -or $v.field.enabled){throw 'Control regional con Vulkan'}
    }else{
        if(!$pair.identical -or !$g.device -or !$g.regions -or $g.candidates -ne 16*$g.regions -or
            $g.regions -ne 4*$v.gpu.blocks -or $g.peak -gt $g.candidates -or $g.tighter -gt $g.hits){
            throw 'Contadores regionales'
        }
        if($variant -eq 'audit' -and ($g.checked -ne $g.regions -or $v.field.wrong -or $g.samples -ne $g.hits)){
            throw 'Auditoria de regiones'
        }
    }
}
& $exe $src "$dir/investigar.mkv" --modo comparar --investigar --reusar-vk --repetir 2 --segundos 2 --inicio 0.5 --hilos 4 --qp 30 --sin-perfil
if($LASTEXITCODE){throw 'Estudio regional'}
$pair=Get-Content "$dir/investigar.json" -Raw|ConvertFrom-Json
$v=$pair.runs[2]
$g=$v.regional
if(!$pair.identical -or $v.sha256 -ne $hashDirect -or $pair.runs[1].regional.reused -or !$g.reused -or
   $v.gpu.init_ms -or !$g.checked -or $g.errors -or $v.field.wrong -or !$g.hits -or $g.samples -ne $g.hits){throw 'Reuso regional'}
$total=0
foreach($age in 'current','1-3','4-11'){
    $t=$g.trials.$age
    foreach($key in 'child16','parent32','zero','incumbent'){
        if($t.$key.count -ne $t.plain.count -or $t.$key.exact -gt $t.$key.tight){throw 'Muestra desigual'}
    }
    if($g.oracle.$age.quartets -gt $t.plain.quartets -or $g.oracle.$age.improvable -gt $t.plain.count){throw 'Cota ideal'}
    $total+=$t.plain.count
}
if(!$total){throw 'Sin muestras de predictores'}
& $exe $src "$dir/bounds.mkv" --modo comparar --verificar-cotas --segundos 2 --inicio 0.5 --hilos 4 --qp 30 --sin-perfil
if($LASTEXITCODE){throw 'Cotas Vulkan'}
$pair=Get-Content "$dir/bounds.json" -Raw|ConvertFrom-Json
$b=$pair.runs[1].bounds
if(!$pair.identical -or $pair.runs[1].sha256 -ne $hashDirect -or !$b.checked -or $b.checked -ne $b.gpu_candidates -or
   !$b.sad.pairs -or $b.sad.pairs -gt $b.baseline.pairs -or $b.sad.calls+$b.skipped_groups -ne $b.baseline.calls -or
   $b.failed -or $b.errors){throw 'Verificacion SAD'}
& $exe $src "$dir/persistent.mkv" --modo comparar --verificar-persistente --segundos 2 --inicio 0.5 --hilos 4 --qp 30 --sin-perfil
if($LASTEXITCODE){throw 'Persistente'}
$r=Get-Content "$dir/persistent.json" -Raw|ConvertFrom-Json
$v=$r.runs[1]
$p=$v.persistent
if(!$r.identical -or $v.sha256 -ne $hashDirect -or !$p.checked -or !$p.used -or $p.errors -or
   $p.used -ne $v.regional.samples -or $p.submissions -ne $v.gpu.batches -or
   $p.built+$p.reused -ne $p.submissions -or $p.grids -ne $p.peak*$p.submissions){throw 'Mapas persistentes'}
& $exe $src "$dir/multi.mkv" --modo comparar --verificar-multi --cache-vram 4 --segundos 2 --inicio 0.5 --hilos 4 --qp 30 --sin-perfil
if($LASTEXITCODE){throw 'Multi'}
$r=Get-Content "$dir/multi.json" -Raw|ConvertFrom-Json
$v=$r.runs[1]
$p=$v.multi
if(!$r.identical -or $v.sha256 -ne $hashDirect -or !$p.checked -or !$p.used -or $p.errors -or $p.slots -ne 4 -or
   $p.used -ne $v.regional.samples -or $p.submissions -ne $v.gpu.batches -or $p.built+$p.reused -ne $p.references -or
   $p.occupied -gt $p.buffer -or $p.peak_slots -gt $p.slots -or $p.queries -ne $p.missing+$p.used+$p.late){throw 'Cache multi'}
& $exe $src "$dir/autonomo.mkv" --modo comparar --verificar-autonomo --segundos 2 --inicio 0.5 --hilos 4 --qp 30 --sin-perfil
if($LASTEXITCODE){throw 'Autonomo'}
$r=Get-Content "$dir/autonomo.json" -Raw|ConvertFrom-Json
$v=$r.runs[1]
$a=$v.autonomous
if(!$r.identical -or $v.sha256 -ne $hashDirect -or !$a.tz_checked -or $a.tz_checked -ne $a.tz_candidates -or
   !$a.reused_sads -or !$a.budget_polls -or $a.original_sent -ge $a.original_raw -or $v.multi.errors -or
   $v.multi.submissions+$a.tz_batches+$a.copy_batches -ne $v.gpu.batches){throw 'Verificacion autonoma'}
& "$root/sincronia15.ps1" -Entrada $src -Directorio "$dir/sync15" -Hilos 4 -Segundos 2 -Auditar
if($LASTEXITCODE){throw 'Cola hibrida'}
& "$root/pool16-banco.ps1" -Entrada $src -Directorio "$dir/pool16" -Hilos 4 -Segundos 2 -Auditar -Rondas 1
$check=Get-Content "$dir/pool16/auditoria-0.json" -Raw|ConvertFrom-Json
$p=$check.runs[-1].pool16
if(!$p.continued -or $p.parked -ne $p.continued -or $p.peak_pending -gt $p.contexts){throw 'Continuaciones CTU'}
foreach($profile in 'rapido16','sprint16'){
    & $exe $src "$dir/$profile.mkv" --modo vulkan "--$profile" --segundos 2 --hilos 4 --qp 30 --sin-perfil
    if($LASTEXITCODE){throw "Error $profile"}
    $v=(Get-Content "$dir/$profile.json" -Raw|ConvertFrom-Json).runs[-1]
    if(!$v.pool16.rapid -or $v.frames -ne 48 -or !$v.multi.grids -or $v.tz_gpu.errors -or
        $v.pool16.sprint -ne ($profile -eq 'sprint16')){throw "Telemetría $profile"}
}
$global:LASTEXITCODE=0
"OK. Resultados en $dir"
