# VulkanVVC Studio 24.0.0-rc1 · Anticipación de MCTF

## Qué cambia

VVenC identifica la primera imagen elegible de su cola que ya tiene las referencias iniciales. Envía el lote a la GPU y continúa procesando imágenes. Al llegar al consumidor comprueba posición temporal, tamaño, patrón de búsqueda, orden de referencias e identidad de los planos. Si ha cambiado el plan, espera a que termine el lote anterior antes de reutilizar los búferes y vuelve a calcular.

Cuando el filtrado está habilitado, el mismo envío calcula también una mezcla provisional. Los vectores y las muestras filtradas ocupan zonas separadas. La CPU conserva el descarte adaptativo de referencias. Si cambian los pesos, las referencias o la corrección de plano, la GPU vuelve a filtrar mientras VVenC procesa las estadísticas de bloque. Se completa la lectura antes de entregar la imagen al siguiente paso. La ruta de análisis de grano de película mantiene las dependencias síncronas.

Hay un lote pendiente como máximo. El hilo principal consulta la cola de VVenC entre esperas de hasta 1,5 ms, respetando sus condiciones de control de tasa y paralelismo. El contador de espera mide tiempo de CPU dentro de las esperas de la valla. No incluye preparación, consultas del planificador, trabajo de GPU solapado ni lectura de resultados.

## Velocidad de conversión

| Perfil | Thunderbolts FPS | Shang-Chi FPS |
|---|---:|---:|
| CPU SIMD | 35,14 | 6,94 |
| MCTF 23 | 32,60 | 7,22 |
| MCTF 24 | 34,23 | 7,37 |
| RD22 | 49,74 | — |
| RD22 + MCTF 23 | 50,77 | — |
| RD22 + MCTF 24 | 42,11 | — |

| Tramo | MCTF 24 frente a 23 | RD22 + 24 frente a RD22 + 23 | RD22 + 24 frente a RD22 solo | RD22 + 24 frente a CPU |
|---|---:|---:|---:|---:|
| Thunderbolts · 1080p | +4,99 % | -17,07 % | -15,34 % | +19,83 % |
| Shang-Chi · 4K | +2,11 % | — | — | — |

En 4K el perfil RD22 de control también falló con ErrorDeviceLost antes de ejecutar las combinaciones en la nueva compilación. Se excluyeron todos los resultados RD22 de esa resolución y se repitieron las dos rondas completas con CPU y los dos filtros. El guion indica que no hay medición válida. Studio ofrece el nuevo perfil combinado para 1080p. En 4K se recomienda la ruta MCTF 24 sin RD22. La causa del error de reconstrucción sigue sin confirmarse.

La última columna combina los efectos de RD22 y del filtro. RD22 modifica decisiones del codificador. El efecto de esta versión se aprecia comparando 24 con 23 dentro del mismo perfil. Las pruebas son cortas y el rendimiento del portátil varió entre rondas. Un cambio pequeño de FPS puede deberse a esa variabilidad.

## Sincronización

| Tramo | Perfil | Espera 23 ms | Espera 24 ms | Cambio | Envíos 23 → 24 | Mezclas reutilizadas / filtradas |
|---|---|---:|---:|---:|---:|---:|
| Thunderbolts · 1080p | MCTF | 92,60 | 9,54 | -89,69 % | 13 → 9 | 4 / 4 |
| Thunderbolts · 1080p | RD22 + MCTF | 126,81 | 21,99 | -82,66 % | 13 → 9 | 4 / 4 |
| Shang-Chi · 4K | MCTF | 639,10 | 194,40 | -69,58 % | 26 → 15 | 11 / 12 |

## Calidad y tamaño

| Tramo | VMAF CPU y MCTF | VMAF con RD22 | Δ VMAF | Tamaño con RD22 frente a CPU |
|---|---:|---:|---:|---:|
| Thunderbolts · 1080p | 92,398 | 91,221 | -1,177 | -5,91 % |
| Shang-Chi · 4K | 93,798 | — | — | — |

Se verificó el SHA-256 del flujo elemental en cada grupo. CPU SIMD, MCTF 23 y MCTF 24 produjeron el mismo vídeo. En 1080p, RD22 y sus combinaciones con 23 y 24 coincidieron entre sí. Las diferencias de calidad y tamaño entre grupos proceden de RD22. VMAF se calculó contra las fuentes decodificadas con FFmpeg usando el modelo 0.6.1 para la resolución correspondiente. En HDR sin conversión de tono el resultado es orientativo.

En cuatro auditorías separadas de la medición de velocidad se compararon 2287680 bloques y 211507200 muestras YUV. No hubo diferencias de vectores, métricas ni píxeles. Se incluyeron las tres películas en faster y Thunderbolts en fast.

## Reproducción

La primera comparación con el ejecutable anterior se interrumpió en el perfil combinado 4K de MCTF 23. La cola de reconstrucción devolvió ErrorDeviceLost. No se incluyeron esos datos preliminares. La nueva compilación comparte el dispositivo y la cola entre RD22 y el filtro, con un bloqueo común solo durante el envío. Se verifica la propiedad shared_queue en el informe de los perfiles combinados. Un ensayo completado no permite garantizar que el fallo no reaparezca.

Se usaron la RTX 5070 Laptop, QP 30, ocho hilos, preset faster, flujo paralelo, decodificación CPU, 10 bits y un segmento. Thunderbolts empieza en 1800 s y dura 6 s (144 fotogramas). Shang-Chi empieza en 1920 s y dura 4 s (96 fotogramas). Las dos rutas del filtro se midieron en el mismo ejecutable v24. MCTF 23 corresponde al control síncrono. MCTF 24 activa el cálculo anticipado. Se alternó el orden de las seis configuraciones de 1080p y de las tres de 4K en dos rondas. Los FPS dividen los cuadros por la mediana de los tiempos totales, con inicio y escritura del vídeo elemental, sin multiplexado ni control de calidad. Los datos de ambas rondas están en Sincronia24.csv.

En Studio usa **MCTF 24 · Anticipado** para conservar la configuración de CPU o los perfiles combinados si aceptas los ajustes RD22. El perfil inicial sigue siendo CPU. Se mantienen los límites de formato, tamaño y dispositivo de MCTF 23. El banco requiere PowerShell 7 y un directorio nuevo.

```powershell
./banco24.ps1 -Entrada entrada.mkv -Directorio prueba24 -Inicio 1800 -Segundos 6 -Rondas 2 -Nivel 2 -RD22 -Auditar
./vulkanvvc.exe entrada.mkv salida.mkv --modo vulkan --mctf24 --flujo --segundos 0 --qp 30 --hilos 8
```

Se recomienda usar los dos controles del binario actual. El perfil combinado probado usa RD22 N2 intensivo en 1080p. El objetivo histórico exige más del 30 % sostenido, menos de un punto de pérdida VMAF y tamaño dentro del 5 %. Estos tramos no bastan para demostrarlo.
