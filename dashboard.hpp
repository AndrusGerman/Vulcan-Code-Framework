#pragma once
#include "media.hpp"
inline void dashboard(const fs::path& output,const json& report){
    ofstream f(output);
    f.exceptions(ios::badbit|ios::failbit);
    f<<fixed<<setprecision(2);
    auto& runs=report.at("runs");
    auto& first=runs.front();
    f<<R"(<!doctype html><html lang="es"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>VulkanVVC · Perfil de ejecución</title><style>
body{background:#10191f;color:#edf2f6;font:16px/1.5 system-ui;margin:4vw auto;padding:0 4%;max-width:1050px}h1{font-size:clamp(26px,4vw,48px);margin:12px 0;line-height:1.1}
b,summary{color:#72e6c6}p{color:#bbc9d5}section{overflow:auto}table{font-variant-numeric:tabular-nums;width:100%;border-collapse:collapse;white-space:nowrap}td,th{text-align:right;padding:9px;border-bottom:1px solid #33454d}td:first-child,th:first-child{text-align:left}
th{font-size:13px;color:#b2c8d6}details{margin:18px 0;background:#19272e;border-radius:10px;padding:18px}summary{cursor:pointer;font-weight:600}i{display:block;height:10px;background:#72e6c6;border-radius:2px}small{color:#a8bfcc}code{font-size:14px}footer{margin-top:24px;color:#b4c5ce}</style>
<b>VulkanVVC &nbsp; / &nbsp; H.266</b><h1>Perfil de ejecución</h1><p>)"
     <<first["width"]<<" × "<<first["height"]<<" · "<<(report.contains("parallel")?report["parallel"]["frames"]:first["frames"])<<" fotogramas · "<<report["preset"].get<string>()
     <<" · "<<report["threads"]<<" hilos · "<<report["rate"].get<string>()<<" · "<<(report.contains("comparison")?"decodificador por pasada":first["decoder"].get<string>())<<"</p>";
    if(report.contains("tuning")){
        auto& a=report["tuning"];
        if(a.value("cache_hit",false))f<<"<p>Perfil reutilizado. Las medianas son de la calibración anterior.</p>";
        f<<"<p>Selección automática · <b>"<<a["selected"].get<string>()<<"</b> · calibración "
         <<a["calibration_ms"].get<double>()/1000<<" s</p>";
        for(auto& c:a["candidates"]){
            f<<"<p>"<<c["name"].get<string>()<<" · ";
            if(c.contains("buffers"))f<<c["threads"]<<" hilos · "<<c["buffers"]<<" búferes · lote máximo "<<c["batch_limit"]<<" · ";
            if(c.contains("median_ms"))f<<c["median_ms"].get<double>()/1000<<" s de mediana";
            else f<<"descartado (ver JSON)";
            f<<"</p>";
        }
    }
    if(report.contains("comparison")){
        f<<"<section><table><tr><th>Ruta</th><th>Pasadas</th><th>Mediana (s)</th><th>Mín. (s)</th><th>Máx. (s)</th><th>Tiempo frente a la primera ruta</th></tr>";
        for(auto& c:report["comparison"]){
            f<<"<tr><td>"<<c["name"].get<string>()<<"</td><td>"<<c["runs"]<<"</td>";
            for(auto key:{"median_ms","min_ms","max_ms"})f<<"<td>"<<c[key].get<double>()/1000<<"</td>";
            f<<"<td>"<<c["delta_pct"].get<double>()<<" %</td></tr>";
        }
        f<<"</table></section><p>Un porcentaje negativo indica menos tiempo. Compara las rutas con el mismo decodificador para aislar el efecto de Vulkan.</p>";
    }
    if(report.contains("parallel")){
        auto& p=report["parallel"];
        f<<"<b>"<<p["segments"]<<" segmentos independientes · "<<p["wall_ms"].get<double>()/1000
         <<" s de pared · "<<p["fps"].get<double>()<<" fps</b><p>Las filas muestran cada segmento por separado.</p>";
    }else if(runs.size()>1)f<<"<b>"<<(report["identical"].get<bool>()?"Los flujos de video coinciden byte por byte.":"Los flujos difieren. No se publicó el MKV.")<<"</b>";
    f<<"<section><table><tr><th>Pasada</th><th>Total (s)</th><th>FPS</th><th>Inicio (s)</th><th>FPS sin inicio</th><th>Lectura y decode (s)</th><th>YUV (s)</th><th>VVenC (s)</th><th>Shader (ms)</th></tr>";
    int i=0;
    for(auto& r:runs){
        f<<"<tr><td>"<<++i<<" · "<<r.value("variant",r["mode"].get<string>())<<" · "<<r["decoder"].get<string>()<<(r["pipeline"].get<bool>()?" + flujo":"")<<(r["raster_simd"].get<bool>()?" + raster SIMD":"")<<"</td>";
        for(auto key:{"wall_ms","fps","setup_ms","steady_fps","decode_ms","copy_convert_ms","encode_api_ms"})
            f<<"<td>"<<r[key].get<double>()/((string(key)=="fps"||string(key)=="steady_fps")?1:1000)<<"</td>";
        f<<"<td>";
        if(r["gpu"]["timed_batches"].get<int>()) f<<setprecision(3)<<r["gpu"]["shader_ms"].get<double>()<<setprecision(2);else f<<"—";
        f<<"</td></tr>";
    }
    f<<"</table></section><p>Los FPS sin inicio excluyen la preparación inicial del codificador. El total incluye el inicio y la escritura del video. La unión del MKV y su verificación se realizan una sola vez, al final. El tiempo del shader está incluido en VVenC. Con flujo paralelo, la preparación de los fotogramas se solapa con VVenC.</p>";
    i=0;
    for(auto& r:runs){
        f<<"<details "<<(i==0?"open":"")<<"><summary>Pasada "<<(i+1)<<" · "<<r["mode"].get<string>()<<" · "<<r["wall_ms"].get<double>()/1000<<" s</summary>";
        ++i;
        f<<"<p>Espera de entrada · "<<r["input_wait_ms"].get<double>()<<" ms. Fotogramas convertidos por SSE2 · "<<r["simd_frames"]<<".</p>";
        if(r.contains("mctf23")){
            auto& a=r["mctf23"];
            if(r.contains("overlap24")){
                auto& z=r["overlap24"];
                f<<"<h3>MCTF 24 · Sincronización</h3><p>"<<z["consumed"]<<" de "<<z["prefetched"]
                 <<" búsquedas anticipadas utilizadas · "<<z["ready"]<<" listas al solicitarlas · "
                 <<z["reused_blends"]<<" de "<<z["planned_blends"]<<" mezclas anticipadas reutilizadas</p>"
                 <<"<p>Espera por búsqueda · "<<z["search_wait_ms"].get<double>()<<" ms · Por mezcla · "
                 <<z["blend_wait_ms"].get<double>()<<" ms · Consultas a VVenC · "<<z["polls"]<<"</p>";
            }else f<<"<h3>MCTF 23 · Vulkan Compute</h3>";
            f<<"<p>"<<a["filtered"]<<" imágenes filtradas · "<<a["refs"]<<" referencias · "
             <<a["blocks"]<<" bloques · "<<a["submits"]<<" envíos · "<<a["dispatches"]<<" despachos · "
             <<a["bytes"].get<double>()/1048576<<" MiB de búferes · "<<a["hits"]<<" reutilizaciones</p>";
            if(a["timed"].get<int>())f<<"<p>Tiempo GPU en ms · Pirámide "<<a["pyramid_gpu_ms"].get<double>()
             <<" · Entera "<<a["integer_gpu_ms"].get<double>()<<" · Fraccionaria "<<a["fractional_gpu_ms"].get<double>()
             <<" · Vecinos "<<a["neighbors_gpu_ms"].get<double>()<<" · Métricas "<<a["metrics_gpu_ms"].get<double>()
             <<" · Filtro "<<a["blend_gpu_ms"].get<double>()<<"</p>";
            f<<"<p>Espera del hilo de VVenC · "<<a["wait_ms"].get<double>()<<" ms</p>";
            if(a["audit"].get<bool>())f<<"<p>Auditoría · Diferencias de vectores "<<a["mv_diff"]<<" · Métricas "<<a["metric_diff"]
               <<" · Y / U / V "<<a["y_diff"]<<" / "<<a["u_diff"]<<" / "<<a["v_diff"]<<" · Máxima "<<a["max_diff"]<<"</p>";
        }
        if(r["references"]["bytes"].get<uint64_t>())
            f<<"<p>Referencias completas de luminancia · "<<r["references"]["bytes"].get<double>()/1e6
             <<" MB enviados · "<<r["references"]["rows_reused"]<<" filas reutilizaron la copia.</p>";
        if(r.contains("filters"))for(auto& item:r["filters"].items()){
            auto& m=item.value();
            f<<"<p><b>Vulkan · "<<item.key()<<"</b> · "<<m["jobs"]<<" tareas · "<<m["batches"]<<" envíos · "<<m["checked"]
             <<" comprobaciones · "<<m["errors"]<<" diferencias · "<<m["ms"].get<double>()<<" ms</p>";
        }
        if(r.contains("filters"))for(auto& item:r["filters"].items()){
            auto& m=item.value();
            if(m["samples"].get<unsigned>()>0)
                f<<"<p>"<<item.key()<<" · "<<m["samples"]<<" muestras · CPU "<<m["cpu_us"].get<double>()
                 <<" μs · GPU "<<m["gpu_us"].get<double>()<<" μs · decisión <b>"<<m["decision"].get<string>()<<"</b></p>";
        }
        auto& v=r["gpu"];
        if(r.contains("stripes")&&r["stripes"]["batches"].get<int>()){
            auto& t=r["stripes"];
            f<<"<p><b>MCTF en franjas</b> · "<<t["temporary_bits"]<<" bits · "<<t["candidates"]<<" candidatos · "<<t["batches"]<<" envíos · pico de "<<t["peak"]<<" candidatos por envío · "<<t["upload_bytes"]<<" bytes enviados · "<<t["read_bytes"]<<" bytes leídos · "<<t["errors"]<<" diferencias.</p>";
        }
        auto& tz=r["tz_gpu"];
        if(r.contains("fusion")){
            auto& q=r["fusion"];
            f<<"<p>Imágenes en paralelo · máximo configurado "<<r["max_parallel_frames"]<<" · pico observado en CTU "<<tz["concurrent_pictures"]
             <<" · CTU planificadas "<<tz["ctu_planned"]<<" · con búsqueda TZ en GPU "<<tz["ctu_selected"]<<"</p>";
            if(q["levels"].get<uint64_t>())f<<"<p>Transformada y precuantización · "<<q["levels"]<<" niveles · decisiones selectivas reutilizadas "<<q["used"]<<" · errores "<<q["errors"]<<"</p>";
        }
        if(tz["enabled"].get<bool>()){
            if(!v["batches"].get<int>())f<<"<p>Sin barridos elegibles. Esta pasada se completó en CPU con SIMD.</p>";
            else f<<"<p><b>"<<(tz["subgroup32"].get<bool>()?"Subgrupos de 32":"Vulkan portable")
             <<"</b> · "<<tz["pictures"]<<" imágenes · "<<tz["simd_busy"]<<" barridos a SIMD por ocupación.</p>";
            if(tz.contains("timeline")&&v["batches"].get<int>()){
                f<<"<p>"<<(tz["timeline"].get<bool>()?"Timeline Semaphore":"Fence")<<" · "
                 <<tz["multi_batches"]<<" lotes con varias regiones · "<<tz["grouped_regions"]<<" regiones agrupadas · "
                 <<tz["reuse_bytes"].get<double>()/1e6<<" MB de copias evitadas · "<<tz["speculative_candidates"]<<" hipótesis SIMD.</p>";
            }
            f<<"<p>Referencias reutilizadas · "<<tz["row_hits"]<<" filas. Lotes iniciados con otro activo · "
             <<tz["overlapping_batches"]<<". Candidatos descartados por cota · "<<tz["pruned"]<<".</p>";
            f<<"<p><b>Vulkan · búsqueda TZ</b> · "<<tz["grids"]<<" barridos · "<<tz["candidates"]
             <<" candidatos · máximo de "<<tz["peak_grids"]<<" barridos por envío.</p><p>"
             <<tz["checked"]<<" comprobaciones en CPU · "<<tz["errors"]<<" diferencias · "
             <<tz["input_bytes"].get<double>()/1e6<<" MB de entrada · "<<tz["output_bytes"].get<double>()/1e6<<" MB de salida.</p>";
        }
        if(v["batches"].get<int>())f<<"<p>Vulkan · "<<v["blocks"]<<" bloques en "<<v["batches"]<<" lotes. Inicio "<<v["init_ms"].get<double>()
           <<" ms · copia de entrada "<<v["upload_ms"].get<double>()<<" ms · envío y espera "<<v["submit_wait_ms"].get<double>()<<" ms · lectura "<<v["read_ms"].get<double>()<<" ms.</p>";
        if(!report["profile"].get<bool>()){f<<"<p>Perfil por etapas desactivado.</p></details>";continue;}
        auto& q=r["tz_sad"];
        f<<"<p>Búsqueda TZ · "<<q["candidates"]<<" candidatos evaluados en "<<q["single_calls"]<<" llamadas individuales y "<<q["four_calls"]<<" llamadas de cuatro posiciones.</p>";
        f<<"<section><table><tr><th>Etapa</th><th>Llamadas</th><th>ms por hilos, suma</th><th>Porcentaje</th><th style='width:24%'></th></tr>";
        for(auto& s:r["stages"]){
            double pct=s["percent"];
            f<<"<tr><td><code>"<<s["stage"].get<string>()<<"</code></td><td>"<<s["calls"]<<"</td><td>"<<s["thread_ms"].get<double>()<<"</td><td>"<<pct<<" %</td><td><i style='width:"<<pct<<"%'></i></td></tr>";
        }
        f<<"</table></section></details>";
    }
    f<<"<footer>Los porcentajes dividen el tiempo exclusivo acumulado en las etapas instrumentadas. Pueden incluir esperas y solaparse entre hilos. No equivalen al porcentaje del tiempo total que se ahorraría al acelerar una etapa.</footer></html>";
}
