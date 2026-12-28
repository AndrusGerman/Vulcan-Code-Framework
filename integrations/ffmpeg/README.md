# Integración con FFmpeg 9.0

La distribución mantiene dos herramientas distintas.

| Programa | Función |
| --- | --- |
| vkcf-ffmpeg.exe | FFmpeg 9.0 personalizado con libvkcf_vvc y libsvtav2. Contiene sólo los módulos incluidos en build.sh. |
| ffmpeg.exe y ffprobe.exe | Distribución compartida para leer vídeos, obtener métricas, validar pistas y servir de entrada a VKCF. |

El ejecutable personalizado utiliza libavcodec, libavformat y libavutil enlazadas estáticamente. El adaptador de VVC intercambia planos y paquetes con la ABI de VKCF. El proceso de VVenC vive en vkcf.exe. Distribuye ambos ejecutables, vkcf.dll y las bibliotecas de la carpeta junto con ellos. La versión personalizada no reemplaza el FFmpeg del sistema.

## Ejemplo reproducible desde la carpeta portátil

```powershell
./vkcf-ffmpeg.exe -hide_banner -encoders | Select-String "vkcf|svtav2"
./vkcf-ffmpeg.exe -f lavfi -i "testsrc2=size=528x304:rate=24:duration=4" -pix_fmt yuv420p10le -c:v libvkcf_vvc -vkcf_gpu 1 -vkcf_threads 8 -vkcf_qp 30 salida.mkv
./ffprobe.exe -v error -count_frames -select_streams v:0 -show_entries stream=codec_name,nb_read_frames salida.mkv
```

El perfil libvkcf_vvc admite YUV420P10LE, cadencia constante y SDR. -vkcf_gpu 1 selecciona RD30 y 0 CPU SIMD. En este adaptador se utiliza QP fijo. Para HDR10 o preservación de pistas usa el conversor VVC del proyecto. FFmpeg comprueba la cadencia y entrega paquetes en orden de codificación, con marcas PTS y DTS en la base de tiempos de la salida. Se vacía el retardo del codificador al finalizar.

## Vulkan Video y Vulkan Compute

La opción --vk-direct de vkcf.exe usa el dispositivo de FFmpeg y sus semáforos de línea temporal para leer AVVkFrame. El shader unpack.comp convierte NV12 o P010 a planos de diez bits. La ruta reutiliza el grupo de comandos, los descriptores y los búferes entre imágenes. Si el formato o las colas son incompatibles con la importación se usa la descarga habitual de FFmpeg. El JSON de VVC cuenta los fotogramas directos en direct_vk_frames. La opción requiere un decodificador Vulkan Video para la fuente.

VVenC todavía consume planos de CPU. La conversión directa evita una imagen de host intermedia en las entradas compatibles, pero conserva una copia hacia los planos del codificador. No se activa automáticamente y no se incluyó en la medida de referencia de RD30.

## AV2 con Vulkan

```powershell
./vkcf-ffmpeg.exe -i entrada.y4m -an -c:v libsvtav2 -preset 5 -crf 100 -vkcf_me 3 -vkcf_report audit.json auditoria.ivf
```

Usa 0 para SIMD, 1 para auto, 2 para Vulkan HME y 3 para auditoría. El informe se crea una sola vez al cerrar la sesión. En FFmpeg, revisa el registro y el JSON antes de consumir la salida porque el cierre del codificador puede ocurrir después del multiplexado. VKCF CLI verifica el informe antes de publicar el IVF. La configuración binaria de SVT incluye un puntero privado de sesión. Compila el plugin y la biblioteca estática juntos con build-ffmpeg.ps1.

## Reconstrucción

Primero genera vkcf.lib con build.ps1. Después ejecuta build-ffmpeg.ps1 en PowerShell 7 con Git para Windows, NASM 2.16.03 y GNU Make de MSYS2. Se incluyen la [distribución original de FFmpeg 9.0](https://ffmpeg.org/releases/ffmpeg-9.0.tar.xz) y la instantánea de SVT-AV2. El script comprueba sus hashes y prepara build/companion. Los cambios de integración están en patch.ps1, libvkcf_vvc.c y build.sh. Los parches de SVT-AV2 provienen de la propia instantánea. El adaptador adapta el enlace para MSVC y la detección de herramientas en sistemas localizados. FFmpeg se distribuye con su licencia LGPL, junto con el código utilizado para modificarlo.
