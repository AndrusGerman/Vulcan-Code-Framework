# VulkanVVC Studio 5.7.1 · InterSearch

El modo Comparar inter SIMD / GPU mide el barrido de búsqueda entera TZ dentro de InterSearch. Las decisiones de particionado y la codificación final siguen en CPU. Perfilado, auditorías y prueba de rendimiento se ejecutaron por separado en Shang-Chi a partir de 1920 s, resolución 3840 × 2160, 24 fps, QP 30, preset faster, 8 hilos y decodificación AV1 por CPU. Hardware Ryzen 9 8940HX y RTX 5070 Laptop.

## Perfil CPU SIMD · 48 fotogramas

El perfilado agrega 312 identificadores de métodos de seis clases a las etapas existentes. El generador selecciona definiciones fuera de línea con firmas compatibles y agrupa sobrecargas. Se observaron 282 métodos y etapas con tiempo distinto de cero. Los porcentajes son exclusivos sobre tiempo de hilos instrumentado. Pueden incluir esperas y coste de instrumentación. Los ámbitos hijos descuentan su duración del ámbito padre. No cubre todas las funciones de VVenC ni mide utilización de GPU.

| Etapa | % |
|---|---:|
| Barrido TZ | 18,74 |
| DMVR | 5,59 |
| SAO | 5,08 |
| Refinamiento fraccionario xPatternRefinement | 4,93 |
| TZ estrella | 4,18 |
| TZ diamante | 3,88 |

## Cambios y límites

- 5.1 amplía el perfilado. 5.2 mantiene los kernels AVX2 de VVenC, agrupa cuatro SAD y suma costes en dos carriles de 64 bits. En cuarto de píxel se evita evaluar la distorsión, incluido SATD cuando se usa, si el coste del vector ya impide ganar. No se ha medido por separado una mejora de SATD.
- 5.3 y 5.4 compactan retículas distintas en un despacho lineal con subgrupos de 32, acortan la ventana de agrupación y registran las CTU distintas por envío. Se conserva la alternativa rectangular para jerarquía y lotes grandes.
- 5.5 usa cuatro ranuras de luminancia por cola para imágenes reconstruidas completas hasta 4096 × 2304, con un nivel adicional de resolución mitad. La GPU usa una submuestra para obtener un límite inferior del SAD. Bordes y referencias incompletas conservan la caché de filas. Se reserva un búfer de entrada de 128 MiB por cola en este modo.
- 5.6 inicia la evaluación GPU de la segunda mitad de la retícula mientras CPU evalúa la primera en barridos elegibles de al menos 8 × 8. La comparación estricta conserva el primer ganador. No adelanta CTU futuras.
- 5.7 simplifica índices y reducciones en el shader. No se midieron registros ni ocupación física. 5.7.1 integra la interfaz y corrige la compilación de las referencias residentes. Usar esta revisión para compilar.

## Auditorías · 48 fotogramas

| Modo | Barridos | Candidatos | Envíos de búsqueda con varias CTU | Entrada MB | Errores |
|---|---:|---:|---:|---:|---:|
| Compacto | 3008 | 2320780 | 910 | 234,05 | 0 |
| VRAM | 3008 | 2320360 | 914 | 949,53 | 0 |

Se evitaron 19.720 grupos vacíos en compacto. La ruta VRAM cargó 55 planos, atendió 2.602 barridos con planos residentes y podó 257.965 candidatos. En los descartes se usa el coste de referencia CPU para validar el ganador de la retícula. Ambos flujos coincidieron con la referencia CPU. La planificación puede cambiar el conjunto de candidatos entre ejecuciones. Los tiempos de auditoría incluyen trabajo adicional.

## Rendimiento · 360 fotogramas por pasada

| Ronda | CPU SIMD | Híbrido inter compacto | Orden |
|---|---:|---:|---|
| 1 | 45,001 s | 48,301 s | CPU primero |
| 2 | 54,135 s | 52,776 s | GPU primero |
| Mediana | 49,568 s | 50,539 s | +1,96 % de tiempo híbrido |

El vídeo H.266 coincidió byte por byte en las cuatro pasadas. Se cronometraron entrada y codificación, sin multiplexado ni verificación. Cada motor ganó una ronda. La variación entre pasadas supera la diferencia observada. Se mantiene CPU SIMD como recomendación. Este corte de 15 segundos no demuestra una ventaja sostenida del híbrido. La meta de 6.0 queda abierta.

En la primera pasada híbrida se delegaron 4.801 barridos de los 517.499 + 66.536 del histograma con al menos 1.024 posiciones. El presupuesto por imagen limita el trabajo delegado. Se midieron 30,70 ms de GPU y 788,64 ms de envío y espera en el host para 2.329 lotes. En la segunda se midieron 32,69 y 888,39 ms para 2.306 lotes. Los tiempos se solapan y no deben sumarse a la duración de la pasada. Conviene probar menos sincronizaciones por imagen antes de subir ese presupuesto.

## Reproducción

Ejecutar en PowerShell desde la carpeta del ejecutable usando destinos libres.

```powershell
$comun = @('--inicio',1920,'--qp',30,'--hilos',8,'--flujo')
.\vulkanvvc.exe entrada.mkv perfil51.mkv @comun --segundos 2 --modo cpu --raster-simd
.\vulkanvvc.exe entrada.mkv audit570.mkv @comun --segundos 2 --modo vulkan --sin-perfil --inter --tz-min 512 --tz-imagen 64 --tz-limite 0 --auditar-tz
.\vulkanvvc.exe entrada.mkv audit571.mkv @comun --segundos 2 --modo vulkan --sin-perfil --inter-vram --tz-min 512 --tz-imagen 64 --tz-limite 0 --auditar-tz
.\vulkanvvc.exe entrada.mkv inter571.mkv @comun --segundos 15 --modo comparar --sin-perfil --inter --tz-min 1024 --tz-imagen 32 --tz-limite 0 --repetir 2
```
