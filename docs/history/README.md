# VulkanVVC Studio 1.0 · C++17 para Windows x64

Consulta [la guía de uso](INICIO.md). En la carpeta del proyecto abre **Abrir Studio.cmd**. La aplicación no inicia trabajos al abrirse.

## Versión 1.0.0

La interfaz Win32 llama al mismo motor que convertir.cmd. --segmentos 2, 3 o 4 activa el modo paralelo con --modo cpu o vulkan y --qp fijo. --vk-decode es la alternativa a --nvdec. Para medir el transporte de fotogramas en el proyecto ejecuta .\interop.ps1 -Video archivo.mkv -Inicio 0 en PowerShell 7. --piramide N envía hasta N imágenes a la pirámide Vulkan de MCTF y --auditar-filtros valida sus niveles frente a VVenC. El modo auto reutiliza perfiles salvo con --recalibrar o --sin-cache. El JSON indica cache_hit y muestra el tiempo de calibración de esta ejecución.

El ejecutable bin/vulkanvvc.exe usa las bibliotecas de FFmpeg, VVenC y el controlador Vulkan. La ejecución no requiere Python, PyAV, ffmpeg.exe ni una instalación del SDK. El shader de cálculo se compila desde GLSL al construir la aplicación. El controlador de Vulkan debe estar instalado incluso al ejecutar el modo CPU.

## Versión 0.9.1 · rutas automáticas

Ejemplos desde la carpeta VulkanVVC con nombres de salida nuevos.

```powershell
$video = '..\Shang-Chi.2021.2160p.AV1.HDR10.Atmos.mkv'
.\convertir.cmd $video seleccion.mkv --modo auto --dinamico --inicio 1920 --segundos 4 --qp 30 --hilos 8 --nvdec --sin-perfil
.\convertir.cmd $video verificar.mkv --modo comparar --flujo --raster-simd --dinamico --vram --auditar-filtros --inicio 1920 --segundos 4 --qp 30 --hilos 8 --nvdec --sin-perfil
```

**0.9.0**. --modo auto prueba CPU convencional, CPU con flujo paralelo y búsqueda SIMD, y Vulkan con preparación paralela sobre los primeros cuatro segundos solicitados o el tramo completo si es menor. Usa tres rondas por defecto. --repetir indica rondas de calibración. Mantiene los hilos, el decodificador y el preset. Requiere QP fijo, por defecto 30. Rechaza una ruta si falla o si cambia el flujo de referencia. Elige la mediana más baja. Si se midió todo el tramo reutiliza el archivo de la opción ganadora. Para una conversión más larga solo se verifica la igualdad del prefijo y luego se codifica con el perfil seleccionado. La calibración consume tiempo adicional y se repite al iniciar cada conversión. El JSON contiene los tiempos en tuning.

**0.9.1**. --dinamico activa muestreo por operación en la ruta híbrida. Sin límites explícitos admite hasta 256 filas de interpolación y 512 tareas de cada otro tipo. Si se indican límites individuales, solo participan los filtros solicitados. Cada muestra calcula ambas rutas y verifica el resultado. Tras ocho muestras por operación, se prefiere Vulkan si reduce la latencia estimada al menos un 5 %. Se excluye la primera muestra de la estimación y se da un peso del 25 % a cada nueva medida tras el arranque. Se vuelve a sondear cada 128 filas de interpolación o 32.768 tareas elegibles de los demás tipos, mientras quede presupuesto. Los trabajadores en vuelo pueden superar ocho muestras iniciales. El control por coste abarca los ocho filtros adicionales. MCTF grueso o TZ se eligen por separado. El tiempo de GPU por muestra incluye preparación, cola y lectura. El tiempo CPU corresponde al cálculo de referencia. Son estimaciones de latencia por tarea y no deben sumarse para estimar el tiempo total.

## Ampliaciones de 0.8

- **0.8.2**. --vram con --frac N o --dinamico mantiene los planos completos de luminancia de MCTF de una generación en memoria local del dispositivo. Reserva 127 MiB para hasta ocho planos y 1 MiB para comandos y datos de trabajo. Las coordenadas se limitan en los bordes. No almacena el croma ni sustituye la caché TZ. El JSON informa de los bytes cargados acumulados y las filas que reutilizaron las referencias. Si ninguna carga es posible se rechaza esta ruta.
- **0.8.3**. --tr16 N y --tr32 N agregan transformadas directas cuadradas sin recorte con las matrices de VVenC. Los bloques con recorte y las transformadas inversas siguen en CPU.
- **0.8.4**. --alf N activa ALF de crominancia 5×5 para CTU sin división por fronteras especiales. --sao-bo N aplica la corrección de bandas SAO. ALF de luminancia y los modos de borde SAO permanecen en CPU.

## Versión 0.8.1 · transformadas y SAO experimentales

--tr8 N lleva a Vulkan hasta N transformadas directas de 8×8 sin recorte. Usa las matrices y los desplazamientos enteros de VVenC para DCT-II, DCT-VIII y DST-VII según los tipos seleccionados por el codificador. --sao N calcula los recuentos y las diferencias de las 32 bandas de SAO en un máximo de N bloques de diez bits. La selección de modos sigue en CPU. La interpolación devuelve dos muestras por palabra de 32 bits.

```powershell
$video = '..\Shang-Chi.2021.2160p.AV1.HDR10.Atmos.mkv'
.\convertir.cmd $video auditoria08.mkv --inicio 1920 --segundos 4 --qp 30 --hilos 8 --modo comparar --nvdec --flujo --raster-simd --frac 64 --dmvr 512 --tr8 512 --sao 512 --auditar-filtros --sin-perfil
```

Las opciones de filtro son independientes y están desactivadas por defecto. Los límites acotan el coste de sincronización. Una fila de interpolación reúne muchos bloques por envío. Desde 0.8.1, DMVR, SAO y transformadas agrupan hasta 32 bloques de la misma operación por despacho. Cada bloque mantiene dimensiones, desplazamientos de entrada y salida independientes. La cola no espera un mínimo de tareas. El JSON distingue tareas (jobs) de envíos (batches). Para medir tiempos, repetir sin --auditar-filtros y con un destino distinto. El JSON registra las operaciones en filters. El tiempo de cada filtro incluye su primera inicialización, copia, envío y lectura, excluye la preparación de los vectores y la espera por la cola. El campo gpu mide por separado MCTF grueso o TZ.

## Versión 0.7.0 · interpolación y DMVR

--frac N envía hasta N filas de bloques de luminancia del filtrado temporal a Vulkan, con filtros separables de cuatro o seis coeficientes. --dmvr N procesa hasta N búsquedas de 5×5 posiciones sobre predicciones bilineales de diez bits. Se conserva el coste central ajustado por VVenC y se usan los otros 24 costes. --auditar-filtros comprueba los resultados con la CPU. Se exige actividad de cada operación solicitada, que depende de la escena y de la longitud del clip. Si faltan datos, no se publica la salida. El tramo 4K de 96 fotogramas activa ambos filtros.

## Versión 0.6.2 · preparación paralela y búsqueda SIMD

--flujo habilita una cola de tres imágenes entre el decodificador y VVenC. Para entradas YUV 4:2:0 de diez bits decodificadas a P010 o P016 se separan y desplazan las muestras mediante SSE2. La cola reserva aproximadamente 71 MiB adicionales en 4K. El contador input_wait_ms mide el tiempo que bloquea la entrada y simd_frames indica las imágenes que usaron esta conversión.

--raster-simd reutiliza los costes horizontales y verticales de los vectores de movimiento y compara cuatro posiciones por llamada SIMD en CPU. Es incompatible con --tz, que sustituye esa misma búsqueda. En modo Vulkan sin --tz se ejecuta el shader de movimiento grueso del filtro temporal MCTF.

Al comparar, --flujo y --raster-simd se aplican a ambos modos salvo si se especifica --control-serie. Este último compara el conversor anterior con la ruta híbrida completa. Para aislar el efecto de Vulkan hay que omitir --control-serie. --nvdec activa el decodificador de NVIDIA en ambas rutas. Video Encode no interviene. Un nombre de salida nuevo evita sobrescrituras.

```powershell
$video = '..\Shang-Chi.2021.2160p.AV1.HDR10.Atmos.mkv'
.\convertir.cmd $video comparacion.mkv --modo comparar --nvdec --inicio 1920 --segundos 4 --qp 30 --sin-perfil --flujo --raster-simd --control-serie --repetir 3
.\convertir.cmd $video aislado.mkv --modo comparar --nvdec --inicio 1920 --segundos 4 --qp 30 --sin-perfil --flujo --raster-simd --repetir 3
```

En otra terminal, durante la conversión, ejecutar `.\motores.ps1 -Seconds 30 -Csv motores.csv`. Usa contadores de rendimiento de Windows en inglés, identifica el proceso por PID y recoge las muestras que expone el controlador. Las mediciones del monitor pueden afectar al rendimiento. Medir los tiempos por separado.

## Versión 0.6.0 · búsqueda TZ experimental

El plan de validación y las etapas posteriores se encuentran en [PLAN.md](PLAN.md).

* 0.4 guarda hasta 65.536 filas de ventanas reconstruidas por lote en una caché persistente. Compara píxeles con una copia en RAM antes de reutilizar cada fila. El shader minimiza SAD más coste de vector con desempate por orden y devuelve 8 bytes por barrido sin auditoría.
* 0.5 permite --tz-lotes 2 para solapar dos lotes de trabajadores con sus propias colas, cachés y fences. Por defecto usa uno. Cada lote reserva unos 115 MiB de buffers Vulkan y unos 97 MiB en RAM para la caché. device_local informa si se obtuvo memoria local del dispositivo. overlapping_batches cuenta solapamientos en el host, sin asegurar ejecución simultánea de shaders.
* 0.6 añade --tz-jerarquia. Examina primero una de cada cuatro posiciones por eje. En las demás, si hay más de 64 muestras, usa las primeras 64 para calcular una cota inferior y descarta solo cuando supera el mejor coste inicial. El contador pruned añade cuatro bytes por barrido. Es una jerarquía espacial de posiciones a resolución completa. Las pirámides de imágenes quedan como experimento futuro.
* En auditoría, la CPU calcula todos los costes, contrasta las posiciones completadas en GPU y verifica el ganador global incluyendo las descartadas. En ejecución normal solo se lee el ganador y, si corresponde, el contador. Los tiempos de GPU suman lotes que se pueden solapar. Usar wall_ms para comparar.

Usa --tz con --modo comparar o --modo vulkan para activar la búsqueda en cuadrícula en GPU. Así se mide TZ por separado, con MCTF en CPU. Sin --tz se mantiene el comportamiento de la versión 0.2.0.

```powershell
$video = '..\Shang-Chi.2021.2160p.AV1.HDR10.Atmos.mkv'
.\convertir.cmd $video auditoria.mkv --tz-jerarquia --tz-lotes 2 --inicio 1920 --segundos 1 --modo comparar --nvdec --auditar-tz --tz-limite 1024
.\convertir.cmd $video tiempo.mkv --tz-jerarquia --tz-lotes 2 --inicio 1920 --segundos 4 --modo comparar --nvdec --tz --tz-min 1024 --tz-limite 0
```

El umbral --tz-min indica el número mínimo de posiciones de una cuadrícula, con 512 por defecto. --tz-limite permite ensayar hasta 4096 cuadrículas por pasada de forma predeterminada. Con 0 se ensayan todas las elegibles. El resto se procesa en CPU. Si ninguna cumple el umbral, la prueba se interrumpe.

--auditar-tz recalcula los costes completos con SIMD sin el descarte anticipado y detiene la publicación si hay diferencias. El modo comparar contrasta el flujo final byte por byte. La auditoría añade carga y debe desactivarse para medir rendimiento.

En el JSON, tz_gpu separa el trabajo del shader de los contadores de la CPU. El histograma cuenta barridos de 1–127, 128–255, 256–511, 512–1023, 1024–2047 y 2048 o más posiciones antes de aplicar límites. Las posiciones de la GPU incluyen candidatos que la CPU podría descartar sin evaluarlos. worker_ms suma esperas y trabajo desde cada hilo. Este valor puede superar el tiempo real. El número de cuadrículas se registra también en gpu.blocks para este modo.

Los archivos raster.inc y raster.ps1 integran el código en InterSearch.cpp. El shader tz.comp calcula SAD de luminancia con signo y submuestreo vertical. La cola en tz.cpp agrupa hasta 16 trabajos sin exigir que se llene el lote. Conserva el dispositivo, la tubería y las asignaciones de memoria. Actualiza solo las filas que faltan en la caché. Aún no mantiene fotogramas completos residentes entre búsquedas.

## Uso en PowerShell

Abre PowerShell en la carpeta VulkanVVC. La prueba predeterminada toma cuatro segundos. Cada ejecución requiere nombres nuevos de MKV, JSON, CSV y HTML.

```powershell
$video = '..\Shang-Chi.2021.2160p.AV1.HDR10.Atmos.mkv'
.\bin\vulkanvvc.exe $video prueba.mkv --modo comparar --inicio 1920 --segundos 4 --nvdec --repetir 2
```

El modo comparar alterna el orden CPU/Vulkan en rondas sucesivas, usa QP base 30 y compara el SHA-256 del video H.266 de todas las pasadas. Si los resultados difieren, solo se publican los informes. Una única pasada no demuestra equivalencia. El tiempo de inicialización de Vulkan se paga una vez por proceso. Para comparar arranques en frío, usa procesos separados. NVDEC es opcional e independiente del modo de codificación.

```powershell
.\convertir.cmd $video cpu.mkv --inicio 1920 --segundos 4 --modo cpu --qp 30
.\convertir.cmd $video gpu.mkv --inicio 1920 --segundos 4 --modo vulkan --qp 30
.\convertir.cmd $video control.mkv --inicio 1920 --segundos 4 --modo cpu --qp 30 --sin-perfil
```

- Los modos individuales admiten --kbps 4700 para control de tasa en una pasada, o --qp 30 para fijar el QP base. La comparación siempre usa QP fijo.
- --hilos 16 y --preset faster son los valores iniciales. También se admite fast, medium o slow.
- --segundos 0 procesa hasta el final. No hay reanudación automática. El archivo temporal .266 y la salida MKV requieren espacio adicional. Evita mover la fuente durante la operación.
- --sin-perfil omite los contadores internos por etapa y las estadísticas de candidatos. Conserva los tiempos globales y los del dispositivo.
- Para probar la GPU usa al menos 2 a 4 segundos. Si no se activa la etapa Vulkan o falla el controlador, el programa informa del error.

## Interpretación

- HTML presenta cada pasada y permite desplegar la lista de etapas. CSV registra llamadas, milisegundos acumulados por hilo y porcentaje. JSON contiene los datos crudos, la huella del video y los tiempos de la parte nativa.
- wall_ms mide la pasada hasta el cierre del codificador. Incluye apertura, lectura, decodificación, preparación de píxeles, llamadas a VVenC y escritura del flujo temporal. mux_ms y verify_ms se contabilizan una sola vez. La verificación revisa las marcas de presentación de todos los paquetes y la cantidad de pistas.
- Los tiempos internos son exclusivos dentro de cada hilo. La suma puede superar el tiempo real al haber paralelismo. Incluyen esperas y pausas del sistema. No son porcentajes de utilización de CPU ni predicciones de aceleración.
- Las consultas de tiempo Vulkan rodean el despacho de cómputo. shader_ms queda incluido en submit_wait_ms. timed_batches indica cuántos lotes tienen marcas del dispositivo. upload_ms y read_ms miden las copias desde y hacia memoria mapeada.
- P_TZ_INTEGER mide la búsqueda entera entre fotogramas. tz_sad cuenta candidatos efectivamente evaluados por las funciones xTZSearchHelp y xTZSearchFlush. Las rutas individuales y de cuatro posiciones se informan por separado. Estos conteos no cubren todas las medidas de distorsión del codificador.
- P_INTER_MRG_DMVR corresponde al refinamiento de movimiento, P_FRAC_PEL a la búsqueda fraccionaria, P_COMPRESS_CU a trabajo residual de la unidad de codificación y P_SAO al filtro de compensación de muestras. P_TRAFO y P_QUANT corresponden a transformaciones y cuantización.
- P_MCTF_COARSE mide la búsqueda inicial en CPU que sustituye Vulkan. P_GPU_HOST incluye la llamada al motor Vulkan y la recuperación de resultados. El resto del filtro y de VVenC sigue en CPU.

## Arquitectura y límites

main.cpp implementa el CLI, la comparación y las comprobaciones. media.hpp usa libavformat, libavcodec, libswscale y libavutil para leer y escribir. converter.hpp entrega imágenes directamente a VVenC y obtiene marcas de presentación y decodificación de cada unidad de acceso. profile.hpp y candidates.hpp agregan mediciones por hilo después de cerrar el codificador. dashboard.hpp produce HTML sin servicios de red.

Se ha probado MKV de frecuencia constante, 4:2:0 de 10 bits, HDR10 PQ BT.2020, audio E-AC-3 Atmos y subtítulos SRT. También se admite SDR BT.709. Se copian audio y subtítulos compatibles con MKV. El corte de audio se ajusta a paquetes completos y puede variar unas decenas de milisegundos. No se conservan capítulos, adjuntos ni metadatos dinámicos Dolby Vision o HDR10+. No se admite mov_text ni frecuencia variable. Esta versión codifica H.266. AV2 es un proyecto independiente.

## Compilación

En una copia nueva de Git, ejecuta .\restore.ps1 para descargar y verificar las bibliotecas de FFmpeg. Si ya existe ffmpeg, omite esa descarga. Después ejecuta .\build.ps1 en PowerShell 7 con Visual Studio 2022 Build Tools, Vulkan SDK con glslc, CMake y Ninja. El script regenera src desde vvenc.tar y aplica instrument.ps1, candidates.ps1 y hook.inc. Haz los cambios en los archivos raíz. Las subcarpetas src y build son de compilación. El ejecutable y las DLL quedan en bin. El proyecto usa VVenC 529cef5f31baf6cf3cdd602c701e6314548164e7, modificado localmente para las mediciones y el cálculo Vulkan. Se incluyen las licencias de VVenC y FFmpeg.

Dependencias de FFmpeg obtenidas de [FFmpeg-Builds](https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases) para Windows x64, variante LGPL compartida. SHA-256 del paquete original f9e42d2432040ad050c1eb565795d9cba1d263a0a523c2ab7e1b394cd6ed102a.


Ejecuta .\test.ps1 para comprobar paridad CPU/Vulkan, desactivación del perfilador, decodificación y protección frente a sobrescritura con una señal sintética. El script usa los ejecutables de FFmpeg solo como herramientas de prueba.
