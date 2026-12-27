# Integración con FFmpeg

`media.hpp` utiliza libavformat, libavcodec, libavutil y libswscale. VKCF abre el archivo, decodifica la imagen, entrega muestras al codificador VVC y escribe la pista resultante en Matroska. La compatibilidad con audio y subtítulos depende del contenedor y de la fuente. Se conserva la ruta de VulkanVVC. La validación de salida verifica muestras y marcas de tiempo.

En el repositorio se descargan los binarios compartidos y las cabeceras mediante `restore.ps1`. En el ZIP los ejecutables y las DLL residen en el mismo directorio. Ejemplo desde el ZIP en PowerShell, con un destino nuevo y cuatro segundos de vídeo sintético.

```powershell
./ffmpeg.exe -v error -f lavfi -i "testsrc2=size=528x304:rate=24:duration=4" -pix_fmt yuv420p10le -c:v ffv1 entrada.mkv
./vkcf.exe --codec vvc entrada.mkv salida.mkv --modo vulkan --rd30 --flujo --hilos 8 --qp 30 --preset faster --sin-perfil
./ffprobe.exe -v error -select_streams v:0 -show_entries stream=codec_name,width,height -of json salida.mkv
```

## Límite de esta versión

La ABI 1 opera sobre archivos. Una aplicación que procese AVFrame necesitará una API posterior para abrir una sesión, enviar fotogramas, extraer paquetes y vaciar la cola sin remultiplexar. Se deben definir la propiedad de los planos, las marcas de tiempo y los errores de contrapresión antes de exponer ese contrato.

El FFmpeg distribuido conserva su catálogo de codificadores. `-c:v libvkcf_vvc` no está registrado. El [adaptador oficial de VVenC](https://github.com/fraunhoferhhi/vvenc/wiki/FFmpeg-Integration) es una referencia para un futuro binario FFmpeg personalizado. Enlazar VVenC sin configurar los controles de VKCF tampoco activaría automáticamente RD30.
