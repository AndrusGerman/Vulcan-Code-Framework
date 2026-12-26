# VulkanVVC · C++17 para Windows x64

El ejecutable bin/vulkanvvc.exe usa las bibliotecas de FFmpeg, VVenC y el controlador Vulkan. La ejecución no requiere Python, PyAV, ffmpeg.exe ni una instalación del SDK. El shader de cálculo se compila desde GLSL al construir la aplicación. El controlador de Vulkan debe estar instalado incluso al ejecutar el modo CPU.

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
