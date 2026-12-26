# VulkanVVC Studio 5.29.0 · Validación de 60 segundos

## Comparación principal

Se usaron los mismos archivos locales AV1 y los mismos puntos de inicio en ambas rutas. Cada salida contiene 1.439 fotogramas. Conversión con VVenC faster, QP 30, 8 hilos, libdav1d, alimentación en flujo, telemetría activada y perfil detallado desactivado. Equipo Ryzen 9 8940HX con GeForce RTX 5070 Laptop. El reloj interno incluye preparación, decodificación y codificación del corte. La multiplexación, verificación y las métricas posteriores se contabilizan aparte.

| Corte | CPU SIMD 5.29 | Escenas 5.29 | Ahorro de tiempo | Δ vídeo | Pérdida VMAF media | Peor ventana de 24 |
|---|---:|---:|---:|---:|---:|---:|
| Shang-Chi 4K · 32:00 | 234,98 s | 225,03 s | 4,23 % | -0,16 % | -0,001 | 0,139 |
| Thunderbolts 1080p · 30:00 | 40,88 s | 36,41 s | 10,92 % | -0,32 % | 0,015 | 0,249 |

Tiempo combinado para 2.878 imágenes por motor. SIMD tardó 275,86 s y Escenas 261,45 s. Ahorro de tiempo del 5,22 % y cambio de rendimiento del 5,51 %. Una pérdida VMAF negativa indica que la puntuación de Escenas fue ligeramente mayor.

La serie se ejecutó en este orden para evitar temporizaciones simultáneas. Primero se generaron controles SIMD 5.23 en 4K y 1080p. Se compiló el nuevo motor y se ejecutó Escenas en 1080p y 4K. Tras medir calidad y ejecutar las regresiones, se repitió SIMD 5.29 en 1080p y 4K. Los flujos elementales de ambas versiones SIMD coincidieron por SHA-256 para cada fuente. Se reutilizaron las métricas de ese vídeo idéntico. Las tablas comparan únicamente tiempos de la 5.29. Los tiempos de control de la 5.23 fueron 234,47 s y 40,45 s. El tiempo de CPU es acumulado en los hilos del proceso. No se ha medido el consumo total del portátil.

## Medición de calidad

El banco decodifica cada variante y la alinea por índice con la misma fuente AV1 de 10 bits. Se verifican los recuentos PSNR, SSIM y VMAF de FFmpeg. Para UHD usa vmaf_4k_v0.6.1 y para 1080p vmaf_v0.6.1. La medición sobre HDR sin transformación perceptual es orientativa. Las puntuaciones se comparan dentro de cada corte.

| Corte | Motor | VMAF | PSNR (dB) | SSIM |
|---|---|---:|---:|---:|
| Shang-Chi 4K · 32:00 | SIMD | 92,7237 | 49,8979 | 0,995449 |
| Shang-Chi 4K · 32:00 | Vulkan | 92,7247 | 49,8899 | 0,995440 |
| Thunderbolts 1080p · 30:00 | SIMD | 94,3610 | 52,3962 | 0,996541 |
| Thunderbolts 1080p · 30:00 | Vulkan | 94,3459 | 52,3787 | 0,996528 |

Los límites elegidos para este ensayo admiten hasta 0,5 puntos VMAF de pérdida media y 1,5 en la peor de las 1.416 ventanas móviles de 24 imágenes por corte. Se comparan las puntuaciones de las dos versiones respecto a la fuente. Superar cualquiera de los límites selecciona el archivo SIMD en el informe. Los dos archivos se conservan. Este control requiere las dos codificaciones y solo se ejecuta en el banco. No garantiza un límite perceptual durante la conversión normal.

## Qué cambió

- **5.24** calcula una predicción de árbol cuaternario completo entre 128 y 8 píxeles sobre luma muestreada. Se usa como veto de recortes en cuadrados de entre 8 y 64. La búsqueda de divisiones binarias y ternarias sigue en VVenC.
- **5.25** evalúa nueve candidatos por bloque y referencia en el último nivel Vulkan. El coste aproximado suma SAD muestreado y ocho veces una estimación de bits del vector. Este precio interviene en la fiabilidad de la predicción. VVenC conserva el coste RD final y la codificación de entropía.
- **5.26** prepara árboles en el hilo de decodificación con un historial circular de hasta 256 imágenes. Las imágenes sin plan compatible se analizan al consumirlas. Se anticipa el análisis espacial y el movimiento espera a que haya referencias reconstruidas disponibles.
- **5.27** selecciona la reducción de dos subgrupos en RTX 50 con subgrupos de 32 y aritmética compatible. Existe una ruta portátil en memoria compartida. En dos auditorías independientes de 48 imágenes de Thunderbolts ambas rutas coincidieron con el flujo SIMD y verificaron 2.142 resultados cada una sin errores. Esta comprobación no mide una ventaja aislada del shader específico.
- **5.28** si más de una cuarta parte del mapa primario presenta un coste superior a 1.280 o textura superior a 40, se desactivan recortes adaptativos en esa imagen y en los dos siguientes trabajos. El banco añade la selección por VMAF.
- **5.29** automatiza las comparaciones por corte, CSV, JSON y gráfico de calidad. INICIO.md contiene los comandos. Para reproducir estos cortes usa -Desde 1920,1800 en el orden de la tabla. El banco ordinario alterna el orden de motores entre fuentes.

## Actividad y límites

| Corte | Árboles anticipados | Adelanto máximo en imágenes | Costes Vulkan | Imágenes protegidas | Tiempo de shader |
|---|---:|---:|---:|---:|---:|
| Shang-Chi | 1.420 | 132 | 104.284.800 | 447 | 7,58 s |
| Thunderbolts | 1.420 | 133 | 26.107.920 | 220 | 0,39 s |

Los tiempos de shader están incluidos en un proceso asíncrono y no se suman al tiempo de pared. El efecto medido combina los recortes de búsqueda con la ayuda de la GPU. No permite atribuir el ahorro al hardware por sí solo. Una pasada por motor en dos cortes no caracteriza la variación entre repeticiones, las películas completas ni el rendimiento de un modo bit a bit idéntico. Se mantiene la versión 5.29 y CPU optimizada como opción inicial.
