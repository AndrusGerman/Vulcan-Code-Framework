# VulkanVVC 0.9.1 · Validación de selección por coste

La ruta elegida fue CPU con preparación paralela y búsqueda SIMD. La mediana de esa ruta bajó un 12,1 % frente a la CPU convencional. La calibración es un coste aparte. Dos rondas en un solo corte no permiten extrapolar la mejora a una película completa.

## Resultados del ajuste automático

Shang-Chi, segundo 1920, 96 fotogramas de 3840 × 2160 HDR PQ, 8 hilos, QP 30, preset faster, NVDEC y perfil de etapas desactivado. En la segunda ronda se invirtió el orden. El conversor empleó 101,14 s para evaluar las seis pasadas. Reutilizó el archivo seleccionado al cubrir todo el fragmento.

| Ruta | Primera (s) | Segunda (s) | Mediana (s) |
|---|---:|---:|---:|
| CPU convencional | 17,64 | 16,41 | 17,02 |
| CPU con flujo y SIMD | 17,11 | 12,83 | 14,97 |
| Vulkan con selección dinámica y VRAM | 19,73 | 17,11 | 18,42 |

Las tres rutas generaron el mismo vídeo H.266 con SHA-256 f6c7a795ceb40fa3021fcb2dc25f992ba48e93c9856775de46476d91f00a2d64. En todas se usó la GPU para decodificar AV1. El tiempo incluye la apertura y la codificación de vídeo. La mezcla de pistas y la verificación del contenedor se hacen una vez al final.

## Qué se verificó

En una comparación independiente de 96 fotogramas se comprobaron 3.613.680 valores sin diferencias. Las ocho operaciones terminaron con preferencia por CPU. El shader de búsqueda gruesa de movimiento MCTF sigue ejecutándose en el modo híbrido. En la prueba específica de memoria se reutilizaron dos planos completos de luminancia durante 127 filas posteriores a la primera carga. Al sondear solo filas aisladas, una nueva generación exige volver a subir los planos y puede anular esa ventaja.

| Cambio | Alcance |
|---|---|
| 0.8.2 | Planos de luminancia completos de MCTF residentes en memoria local Vulkan. El croma y otras referencias de VVenC no forman parte de esa caché. |
| 0.8.3 | Transformadas directas de 16×16 y 32×32 sin recorte, además de 8×8. |
| 0.8.4 | ALF de crominancia 5×5 en bloques ordinarios y aplicación de offsets SAO por bandas. |
| 0.9.0 | Ajuste por mediana y coincidencia con la referencia de CPU en un máximo de cuatro segundos. |
| 0.9.1 | Muestreo de latencia y verificación por operación. La ruta puede cambiar durante la conversión hasta alcanzar el límite de pruebas. |

## Repetir en la carpeta del conversor

```powershell
$video = '..\Shang-Chi.2021.2160p.AV1.HDR10.Atmos.mkv'
.\convertir.cmd $video auto091.mkv --modo auto --dinamico --vram --repetir 2 --hilos 8 --inicio 1920 --segundos 4 --qp 30 --nvdec --sin-perfil
.\convertir.cmd $video control091.mkv --modo comparar --flujo --raster-simd --dinamico --vram --auditar-filtros --hilos 8 --inicio 1920 --segundos 4 --qp 30 --nvdec --sin-perfil
```

Para repetir la ruta ganadora sin pagar la calibración, usar --modo cpu --flujo --raster-simd --hilos 8 --qp 30 --nvdec --sin-perfil. Se mantienen las opciones explícitas de entrada, salida, inicio y duración. Las rutas automáticas son opcionales y no se guarda una preferencia permanente.
