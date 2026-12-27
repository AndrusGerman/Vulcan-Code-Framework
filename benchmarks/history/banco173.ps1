# PowerShell 7. Alternate order and keep the same budget across both paths.
param(
  [Parameter(Mandatory)][string]$Entrada,
  [Parameter(Mandatory)][string]$Directorio,
  [string]$Anterior,
  [ValidateRange(0,2147483647)][int]$Inicio=0,
  [ValidateRange(1,86400)][int]$Segundos=5,
  [ValidateRange(2,64)][int]$Hilos=8,
  [ValidateRange(1,3)][int]$Nivel=2,
  [ValidateRange(128,8192)][int]$Bloques=2048,
  [ValidateRange(1,20)][int]$Rondas=2
)
$ErrorActionPreference='Stop'
$src=(Resolve-Path -LiteralPath $Entrada).Path
$exe=Join-Path $PSScriptRoot 'vulkanvvc.exe'
if(!(Test-Path $exe)){$exe=Join-Path $PSScriptRoot 'bin/vulkanvvc.exe'}
$control=if($Anterior){(Resolve-Path -LiteralPath $Anterior).Path}else{$exe}
$folder=(New-Item -ItemType Directory -Path $Directorio).FullName
$common=@('--modo','vulkan','--nivel17',"$Nivel",'--qp','30','--inicio',"$Inicio",'--segundos',"$Segundos",'--hilos',"$Hilos",'--sin-perfil',
          '--subpel',"$($Bloques*3)",'--dmvr',"$Bloques",'--tr8',"$Bloques",'--tr16',"$Bloques",'--tr32',"$Bloques")
$ref=$null
$rows=foreach($round in 1..$Rondas){
  $order=if($round%2){'control','lotes'}else{'lotes','control'}
  foreach($mode in $order){
    $bin=if($mode -eq 'lotes'){$exe}else{$control}
    foreach($type in 'balance17','auditar17'){
      $id="$mode-$type-$round"
      $options=@("--$type")+$common
      if($mode -eq 'lotes'){$options+=@('--lotes173',"$Bloques")}
      & $bin $src "$folder/$id.mkv" @options *> "$folder/$id.log"
      if($LASTEXITCODE){throw "Error en $id. Consulta $folder/$id.log"}
      $rec=Get-Content -LiteralPath "$folder/$id.json" -Raw|ConvertFrom-Json
      $v=$rec.runs[-1]
      $z=$v.lotes173
      if(!$v.sha256 -or !$v.frames -or $v.multi.errors -or $v.multi.dropped -or $v.pool16.parked -ne $v.pool16.continued -or $v.stripes.errors){throw "Resultado incorrecto en $id"}
      if(!$ref){$ref=$v}
      if($ref.sha256 -ne $v.sha256 -or $ref.frames -ne $v.frames -or $ref.video_bytes -ne $v.video_bytes){throw "Flujo distinto en $id"}
      $jobs=[long]$z.subpel_jobs
      $calls=[long]$z.submissions
      $wait=[double]$z.worker_wait_ms
      $checked=[long]$z.checked
      foreach($k in 'dmvr','subpel','transform8','transform16','transform32'){
        $m=$v.filters.$k
        if($m.errors -or ($type -eq 'auditar17' -and $m.values -ne $m.checked)){throw "Error de $k en $id"}
        $jobs+=$m.jobs
        $calls+=$m.batches
        $wait+=$m.worker_ms
        $checked+=$m.checked
      }
      if($jobs -ne 7*$Bloques){throw "Cuota incompleta en $id. Elige un corte con más bloques compatibles o reduce -Bloques."}
      if($mode -eq 'lotes' -and (!$z.blocks -or ($type -eq 'auditar17' -and $z.checked -ne $z.candidates))){throw "Fallo en el lote MCTF de $id"}
      [pscustomobject]@{prueba=$id;version=$rec.version;fotogramas=$v.frames;fps=$v.steady_fps;inicio_ms=$v.setup_ms;total_ms=$v.wall_ms;
        trabajos=$jobs;envios=$calls;ms_acumulados_hilos=$wait;mctf_bloques=$z.blocks;mctf_envios=$z.submissions;
        mctf_productor_ms=$z.producer_ms;dmvr_envios=$v.filters.dmvr.batches;transformadas_pico=$z.transform_audit_peak;
        comprobados=$checked;bytes=$v.video_bytes;sha256=$v.sha256}
    }
  }
}
$rows|Export-Csv -LiteralPath "$folder/lotes.csv"
$rows
