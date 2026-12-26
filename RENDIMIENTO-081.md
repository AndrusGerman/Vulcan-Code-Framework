# VulkanVVC 0.8.1 · Comparación en RTX 5070 Laptop

La mediana bajó un 4,63 % en el corte medido. Dos de tres rondas favorecieron a Vulkan. La variación entre rondas supera la distancia entre medianas. Esta prueba no demuestra una ventaja general ni permite atribuir la diferencia a un shader concreto.

## Prueba de tiempo

Shang-Chi, 96 fotogramas desde el segundo 1920, 3840 × 2160, PQ, preset faster, QP 30, 8 hilos, NVDEC, flujo paralelo y raster SIMD en ambas rutas. Se alternó el orden. El tiempo incluye apertura, decodificación y codificación hasta el cierre de VVenC. El montaje y la verificación final del MKV se hacen una vez fuera de los tiempos.

| Ronda | Orden | VVenC CPU (s) | Híbrido (s) |
|---|---|---:|---:|
| 1 | CPU primero | 16,658 | 14,849 |
| 2 | Vulkan primero | 17,565 | 16,766 |
| 3 | CPU primero | 15,063 | 15,887 |
| Mediana | | 16,658 | 15,887 |

Rendimiento mediano de 5,76 y 6,04 fotogramas/s. Las seis pasadas generaron el mismo flujo H.266. SHA-256 f6c7a795ceb40fa3021fcb2dc25f992ba48e93c9856775de46476d91f00a2d64.

## Auditoría independiente

| Operación GPU | Tareas | Envíos | Valores comprobados |
|---|---:|---:|---:|
| Interpolación de luminancia | 64 | 64 | 7.864.320 |
| DMVR | 512 | 383 | 12.288 |
| Transformadas 8×8 | 512 | 322 | 32.768 |
| Estadísticas SAO por bandas | 512 | 235 | 32.768 |
| Total | 1.600 | 1.004 | 7.942.144 |

Cero diferencias. La versión 0.8.0 necesitó 1.600 envíos para estas tareas. El total excluye los 14 envíos del shader de búsqueda gruesa MCTF, activo también en la prueba de tiempo. Las tareas fuera de los límites permanecen en CPU, incluida la posición central ajustada de DMVR, ALF y la aplicación final de SAO.

## Reproducir desde la carpeta del proyecto

```powershell
$video = '..\Shang-Chi.2021.2160p.AV1.HDR10.Atmos.mkv'
.\convertir.cmd $video medida081.mkv --modo comparar --inicio 1920 --segundos 4 --nvdec --qp 30 --sin-perfil --hilos 8 --flujo --raster-simd --frac 64 --dmvr 512 --tr8 512 --sao 512 --repetir 3
```

Para la auditoría, cambiar el nombre de salida y sustituir --repetir 3 por --auditar-filtros. Para 0.9, comparar escenas con grano, movimiento rápido y poco movimiento. Repetir con límites distintos y observar temperatura, dispersión y tiempo total antes de seleccionar automáticamente un perfil.
