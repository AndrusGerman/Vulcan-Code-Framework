# Diseño de VKCF y comparación técnica

## Ruta de una conversión

```text
Studio Win32 → vkcf.exe ────┐
Programa C o C++ ───────────┼─ vkcf.dll → registro → VVC → VVenC
                            │                       ↕          ↕
                            │                  FFmpeg     Vulkan Compute
                            │                       ↓
                            └──── resultado ← MKV verificado + informes
```

Studio conserva el trabajo en un proceso hijo para aislar errores y permitir cancelación. La entrada C `vkcf_encode_file` se ejecuta dentro del proceso del cliente. La DLL no necesita que el cliente incluya Vulkan, FFmpeg ni VVenC. Un bloqueo de sesión evita que dos clientes modifiquen al mismo tiempo los contadores globales. No se añade una llamada de ABI por CTU. El backend usa el código C++ interno de v30.

La ruta de compilación extrae el archivo de VVenC en build/generated, aplica los parches y empotra los kernels SPIR-V. El directorio de fuentes permanece limpio. Los motores de cómputo se enlazan de forma estática con VVenC dentro de vkcf.dll. Los 19 archivos GLSL y de cómputo conservan sus identificadores de contenido de v30. Las tareas de cómputo y la biblioteca siguen compartiendo algunas estructuras específicas del codificador, en especial el mapa de referencias y los costes RD.

## Qué se puede aprovechar de otros proyectos

| Fuente primaria | Problema que resuelve | Aplicación en VKCF |
| --- | --- | --- |
| [FFmpeg, libavutil/vulkan.h](https://www.ffmpeg.org/doxygen/trunk/vulkan_8h_source.html) | Mantiene contextos de ejecución y referencias asociadas hasta que el dispositivo termina. | Conservar los recursos de cada grupo hasta la señal final. Un paso futuro es convertir estas dependencias en un objeto de sesión por códec. |
| [Khronos, gestión de command buffers](https://docs.vulkan.org/samples/latest/samples/performance/command_buffer_usage/README.html) | Compara el coste de reciclar comandos uno por uno o reiniciar el grupo completo. | Variante VKCF_RESET_POOL de esta entrega. La hipótesis se mide en reconstrucción UHD. |
| [4KVCD, vvdec-vulkan](https://github.com/4KVCD/vvdec-vulkan) | Muestra el coste de descargar imágenes 4K decodificadas por PCIe. | Conservar mapas compactos en el dispositivo y transferir sólo resultados que necesite VVenC. Es un decodificador, de modo que sus FPS no son una referencia de codificación. |
| [PyroEnc](https://github.com/HansKristian-Work/pyroenc) y [PixelForge](https://github.com/hgaiser/pixelforge) | Empaquetan Vulkan Video en bibliotecas reutilizables por el cliente. | Exponer una API pequeña. Para VVC el trabajo se ejecuta mediante shaders y VVenC. Los tiempos de otros formatos no permiten estimar una ganancia en RD30. |

Se implementó el experimento localmente a partir de la técnica documentada. No se incorporó código de terceros adicional. La referencia de rendimiento es el binario v30 de este equipo. Los resultados de otras GPU o de otros códecs sólo sirven para elegir experimentos.

## Experimento aislado

Con `VKCF_RESET_POOL=1` se reinicia el grupo dedicado a reconstrucción al empezar una ventana. El primer índice sólo se alcanza tras esperar la señal de la ventana anterior. La rama requiere un grupo de bandas timeline y ausencia de comando de copia independiente. Los índices posteriores graban los comandos ya reiniciados. Los búferes de transferencia y los envíos de otras colas mantienen su política. Sigue habilitado el indicador de reinicio individual para que el resto de operaciones del motor pueda usar la ruta habitual. El contador `rd28.pool_resets` comprueba que se tomó la rama.

Comparar `-ProbarPool -Estricto -ExigirIdentidad` en el banco contra VKCF con la misma prioridad de tareas. Para promover la variante se necesita una mejora repetida, identidad de salida y cero fallos de sincronización. Una muestra corta no permite decidir una política global.

## Límites observables

La rotación de tareas de RD30 puede cambiar el orden de decisiones independientes. El modo estricto se activa definiendo VVC_STRICT30=1 antes de lanzar el proceso. Para volver al modo habitual hay que quitar la variable del entorno. La comparación de identidad se hace sobre la pista codificada, ya que los metadatos Matroska pueden cambiar. Se deben medir por separado los FPS sostenidos, el tiempo de arranque y el tiempo de montaje y verificación.

El siguiente cambio de arquitectura útil es extraer del adaptador VVC las dependencias por imagen y las reservas de VRAM, manteniendo las mismas pruebas antes de incorporar un segundo códec.
