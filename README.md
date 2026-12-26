# VulkanVVC

Prototipo local para Windows. El ejecutable bin/vvenc-vk.exe integra un shader Vulkan Compute en VVenC. El algoritmo de compresión es H.266. La RTX 5070 calcula la primera búsqueda de movimiento del filtro temporal MCTF. El resto de VVenC se ejecuta en CPU. El proyecto no modifica el FFmpeg instalado.

## Prueba desde PowerShell

Abre PowerShell en la carpeta VulkanVVC. El siguiente ejemplo genera unos dos segundos y un informe JSON. Elige nombres de salida nuevos para cada ejecución.

```powershell
$video = '..\Shang-Chi.2021.2160p.AV1.HDR10.Atmos.mkv'
.\convertir.cmd $video .\prueba.mkv --inicio 1920 --segundos 2 --modo comparar --nvdec
```

El modo comparar usa QP base 30, ejecuta CPU y Vulkan, y exige que el flujo H.266 coincida byte por byte. Rechaza la salida si se omite el shader. Para aplicar una tasa objetivo usa uno de los modos individuales.

```powershell
.\convertir.cmd $video .\tramo.mkv --inicio 1920 --segundos 4 --modo vulkan --kbps 4700
```

El valor predeterminado es cuatro segundos. El valor 0 en --segundos procesa todo el video restante en una sola ejecución, sin reanudación. Puede tardar muchas horas. El programa nunca elimina la entrada. Deja espacio para el flujo temporal y el MKV. Para procesar solo con CPU usa --modo cpu sin --nvdec.

## Arquitectura

1. FFprobe identifica dimensiones, frecuencia y datos de color. FFmpeg lee el archivo y envía video YUV420 de 10 bits por una tubería. --nvdec usa el decodificador de NVIDIA si está disponible.
2. VVenC recibe los fotogramas. La variable de entorno VVC_MOTION_VK habilita el código de hook.inc dentro de MotionSearch::motionEstimationLumaJobs. El conversor la configura solo para el proceso hijo.
3. gpu.hpp elige preferentemente una GPU NVIDIA. Agrupa referencias en un búfer, despacha motion.comp y copia los resultados. Cada grupo resuelve un bloque con desplazamientos de hasta ocho píxeles. Compara sumas de diferencias al cuadrado y prioriza el primer candidato en caso de empate. Las búsquedas con predicción previa y el refinamiento subpíxel siguen en CPU.
4. pack.py utiliza PyAV para reconstruir las marcas de presentación a partir de los índices POC de VVenC. Integra audio y subtítulos y comprueba tiempos y número de pistas. El archivo JSON incluye duración de la prueba, huella del video y contadores del shader. El contador total_ms excluye la inicialización del dispositivo.
5. Para un solo comando nativo de FFmpeg, el siguiente paso sería enlazar una compilación propia de FFmpeg con la biblioteca modificada mediante --enable-libvvenc. Se mantendría la interfaz -c:v libvvenc. Esta entrega usa la interfaz externa de VVenC.

## Límites y pruebas

La entrada probada es un MKV 4K de frecuencia fija 24000/1001 con HDR10 PQ, E-AC-3 Atmos y subtítulos SRT. Se admite video SDR o PQ BT.2020 de frecuencia constante. No se trasladan capítulos, adjuntos, Dolby Vision ni HDR10+. Un subtítulo que empieza antes del corte puede omitirse. Con clips cortos puede que el filtro temporal no se active. La comparación de tiempos es sensible a temperatura, carga de fondo, copias de memoria y arranque de Vulkan. No se garantiza ninguna aceleración. AV2 requeriría otra integración en SVT-AV2.

benchmark.py toma el mismo YUV una vez, alterna CPU, Vulkan, Vulkan, CPU y verifica las huellas a QP base fijo. Usa unos 2,4 GB temporales con 96 fotogramas 4K. Para repetir, usa el Python indicado en convertir.cmd y ejecuta benchmark.py con la ruta del video como argumento.

## Compilación y dependencias

La carpeta incluye el ejecutable para este equipo. convertir.cmd apunta al Python 3.12 local y convertir.py busca el FFmpeg local. Se puede indicar la carpeta de ffmpeg.exe y ffprobe.exe en FFMPEG_BIN. PyAV 19.1 para CPython 3.12 está en pkgs.

Para reconstruir desde PowerShell 7 con el SDK Vulkan, glslc, Visual Studio Build Tools 2022, Ninja y CMake, ejecuta .\build.ps1. Se regeneran src y build desde vvenc.tar. Edita gpu.hpp, motion.comp o hook.inc en la raíz. Evita editar src directamente.

VVenC de Fraunhofer HHI, revisión 529cef5f31baf6cf3cdd602c701e6314548164e7. La licencia se incluye en LICENSE-VVenC.txt. La compilación local contiene cambios en la búsqueda de movimiento.

- [VVenC](https://github.com/fraunhoferhhi/vvenc)
- [FFmpeg y libvvenc](https://ffmpeg.org/ffmpeg-codecs.html#libvvenc)
- [Vulkan Compute](https://docs.vulkan.org/guide/latest/compute_shaders.html)

