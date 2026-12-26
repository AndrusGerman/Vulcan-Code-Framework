# VulkanVVC Studio 7.1.0 · Sustitución directa

En Studio elige **Comparar directo (512)**. Para una película completa se recomienda seguir con CPU optimizada si se necesita igualdad con el vídeo de referencia. El modo directo está destinado a verificación y diagnóstico. Los envíos síncronos por bloque penalizan el rendimiento en esta RTX 5070 Laptop.

## Qué resultado usa el codificador

- **TZ Grid**. Se reutiliza el motor TZ ya presente para barrer la cuadrícula completa de las llamadas compatibles. El shader devuelve posición, SAD y coste total del ganador. VVenC recibe el precio del vector por diferencia y actualiza su mejor candidato sin recalcular el precio. Los empates favorecen la primera posición en orden de barrido. Están cubiertas las rutas de subgrupos y portátil. Las otras etapas de la búsqueda TZ y el refinamiento subpíxel permanecen en CPU.
- **DMVR**. Para las subunidades compatibles de 10 bits, el shader calcula los 24 costes desplazados y decide el ganador de la ventana de 5 × 5. Se preserva el coste central con descuento calculado por VVenC y su prioridad en empates. La ruta sin auditoría evita tanto la llamada SIMD por fila como el bucle de selección del ganador. VVenC conserva interpolación, refinamiento fraccionario y reconstrucción.
- **SAO**. Se reemplaza el cálculo de estadísticas de bloque en planos de 10 bits de 8 a 128 muestras por lado. El shader obtiene en una sola operación las orientaciones 0°, 90°, 135° y 45° y las 32 bandas. Devuelve 52 recuentos y 52 sumas de diferencias por componente. La CPU deriva los offsets, elige el modo y aplica la reconstrucción final. Bloques fuera de los límites conservan el comportamiento original.

El modo directo funciona por separado de Plan7. Con --directo N el cupo N se aplica a cada familia de operaciones por pasada. Con 0 se intentan todas las compatibles, con respaldo en CPU en casos no admitidos o de cola saturada. --auditar-directo calcula además la referencia SIMD. --modo comparar exige que coincida el SHA-256 del vídeo elemental antes de entregar el MKV. La igualdad comprobada es con VVenC al mismo QP, no con la fuente previa a la compresión.

## Resultados sin auditoría interna

Cortes de 24 imágenes, desde 1920 s de Shang-Chi y 1800 s de Thunderbolts. VVenC faster, QP 30, 8 hilos, libdav1d, alimentación en flujo. Equipo Ryzen 9 8940HX y RTX 5070 Laptop. Para el control sintético se usó testsrc2 de FFmpeg a 640 × 360, 48 imágenes, 4 hilos. Cada fila corresponde a una pasada por motor. El reloj incluye inicialización y excluye el empaquetado y la verificación posterior.

| Ensayo | SIMD (s) | Vulkan (s) | Tiempo relativo | Envíos totales | Suma de tiempos de shader (ms) |
|---|---:|---:|---:|---:|---:|
| Shang-Chi 4K | 5,103 | 57,025 | 11,18 × | 506.810 | 1691,60 |
| Thunderbolts 1080p | 1,465 | 13,585 | 9,27 × | 120.642 | 390,49 |
| Shang-Chi 4K · 2048 | 5,000 | 5,246 | 1,05 × | 2596 | 20,35 |
| Sintético | 0,753 | 4,144 | 5,50 × | 37.624 | 79,44 |

Los tiempos de shader de distintas colas pueden solaparse. La espera de los hilos durante el procesamiento no se suma al tiempo de reloj. El límite de 2.048 trabajos por tipo reduce el coste porque el resto se procesa en CPU. No se deben extrapolar estos tiempos a películas completas.

## Comprobaciones independientes

| Ensayo | Candidatos TZ | Ganadores DMVR | Bloques SAO | Valores SAO |
|---|---:|---:|---:|---:|
| Shang-Chi 4K | 158.236.477 | 1.066.620 | 146.880 | 15.275.520 |
| Thunderbolts 1080p | 49.304.495 | 196.189 | 35.190 | 3.659.760 |
| Shang-Chi 4K · 2048 | 2.196.614 | 2048 | 2048 | 212.992 |
| Sintético | 7.780.831 | 25.849 | 8640 | 898.560 |
| Sintético portátil · 512 | 310.959 | 512 | 512 | 53.248 |

En las filas auditadas, cada trabajo DMVR comprueba 24 costes, el índice ganador y el coste elegido. Cada bloque SAO comprueba 104 valores. Los vídeos de las pasadas auditadas y sin auditoría se contrastaron con sus respectivos controles SIMD. El caso portable fuerza la alternativa sin subgrupos en TZ.

Para generar el informe con tus propios resultados consulta INICIO.md. Los identificadores uhdfull y hd representan pruebas sin cupo en 4K y 1080p, respectivamente. uhd usa 2.048 trabajos por tipo. plain y full corresponden al control sintético sin cupo. Los identificadores terminados en Audit, full y portable incluyen auditoría.
