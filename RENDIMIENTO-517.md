# VulkanVVC Studio 5.17.0 · Campo de movimiento y calidad

## Cambios comprobados

- 5.11. Los hilos de VVenC pueden subir cada plano directamente al búfer Vulkan persistente de 128 MiB. Se mantienen contadores de uso por ranura hasta la señal de fin de trabajo. Durante el arranque, ante un conflicto de ranura o en auditoría se usan copias privadas. La memoria sigue recibiendo datos de CPU. La escritura directa elimina una copia intermedia.
- 5.12. interop.ps1 ensaya cinco rutas. Sobre cuatro fotogramas 4K de Shang-Chi, NVDEC, el puente CUDA → RAM → Vulkan y Vulkan Video entregaron el mismo SHA-256 de P010. El mapeo directo solicitando hwmap devolvió −40 y la importación CUDA → Vulkan mediante hwupload devolvió CUDA_ERROR_INVALID_VALUE. Es un resultado local de estas rutas de FFmpeg. El motor de campo sigue leyendo muestras de VVenC en CPU.
- 5.13. Se reservan dos planos de entrada y cinco referencias. Un primer despacho calcula promedios a 1/4 y 1/8 de las dimensiones de los planos nuevos. Una barrera de memoria precede a la búsqueda en la misma entrega a Vulkan. Las etapas prueban 49, 25, 25 y 9 candidatos con pasos de 8, 4, 2 y 1 píxel, con un alcance máximo de 37 píxeles por eje. Se replican los bordes. Se admite hasta 8.388.608 píxeles por plano. Si no hay mapa aplicable se mantiene SIMD.
- 5.14. Se consultan los últimos ocho mapas de imagen terminados. Se exige igual distancia con signo entre imagen y referencia, las mismas dimensiones y una separación máxima de ocho imágenes. Una predicción que mejoró el coste estático y tiene error bajo se redondea hacia cero a múltiplos de cuatro. El shader vuelve a medirla en el nivel de cuarto de resolución.
- 5.15. Gradiente medio absoluto entre vecinos horizontales y verticales de las 64 muestras. En los JSON, classes da en orden los recuentos de zonas tranquilas, movimiento predecible, textura alta y casos ambiguos. La referencia CPU independiente compara desplazamiento, costes y textura.
- 5.16. Turbo recorta más barridos de baja textura y exige un error menor para los detalles. Puede saltar subdivisiones opcionales en zonas tranquilas con una solución válida. La rama exacta conserva el barrido original con un límite obtenido al recalcular cuatro candidatos sobre los datos efectivos de VVenC. Turbo modifica decisiones y puede variar entre pasadas según la disponibilidad de mapas.
- 5.17. Banco automático en PowerShell y FFmpeg. Crea una carpeta nueva, ejecuta primero las conversiones y después mide VMAF 4K, PSNR y SSIM por fotograma. Usa la misma secuencia decodificada para CPU y exacto tras verificar que sus flujos H.266 son idénticos. Verifica el número de fotogramas y genera CSV, JSON e informe HTML. No envía vídeos a servicios externos.

## Medición en la RTX 5070 Laptop y Ryzen 9 8940HX

Shang-Chi 3840 × 2160 HDR10 a partir de 1920 s, 360 fotogramas por pasada, 24 fps, VVenC faster, QP 30, ocho hilos y decodificación AV1 por CPU. Se ejecutaron SIMD, exacto, exacto, SIMD y dos pasadas de Turbo. La comparación de Turbo está más expuesta a la variación térmica y de carga. El cronómetro cubre entrada y codificación, excluye el multiplexado, la verificación y las métricas posteriores.

Las cuatro pasadas de control coincidieron en los 2.498.692 bytes del flujo H.266. Las dos exactas generaron 705 mapas cada una en 356 envíos. Se hicieron 1.395 escrituras directas de 1.401 subidas. El tiempo acumulado de los hilos para preparar y escribir los planos fue de 1.681 y 1.562 ms. Los shaders ocuparon 2.609 y 2.878 ms medidos en el dispositivo. La inicialización fue de 2.786 ms en la primera y 84 ms en la segunda. Estas etapas se solapan.

En una ejecución separada de 48 fotogramas se cotejaron 6.072 vectores, sus costes y sus gradientes sin errores. En la misma auditoría se probaron 510.690 predicciones temporales en 750.720 bloques. El visor Campo517.html muestra un mapa de esa auditoría y permite abrir otros JSON creados con --auditar-campo.

## Resultados de 360 fotogramas

| Motor | Ronda 1 | Ronda 2 | Mediana | VMAF medio | PSNR medio | SSIM global |
|---|---:|---:|---:|---:|---:|---:|
| CPU SIMD | 57,129 s | 57,700 s | 57,414 s | 92,5362 | 50,2547 dB | 0,995285 |
| Campo exacto | 60,678 s | 58,257 s | 59,467 s | 92,5362 | 50,2547 dB | 0,995285 |
| Turbo | 57,900 s | 58,008 s | 57,954 s | 92,5372 | 50,2508 dB | 0,995281 |

Turbo acortó 308.410 y 308.474 barridos y omitió 73.218 y 73.488 decisiones de partición. Sus flujos fueron distintos entre pasadas y midieron 2.499.618 y 2.498.538 bytes. El tiempo adicional frente a SIMD fue del 0,94 % en Turbo y del 3,58 % en exacto. No se demostró una ventaja sostenida.

## Reproducir

Desde la carpeta de Studio en PowerShell, el siguiente comando crea las muestras 4K si el vídeo de entrada es 4K. El destino debe ser nuevo. Usa entradas de frecuencia constante y un inicio alineado con un fotograma. Las métricas se alinean por número de fotograma desde el corte.

```powershell
.\banco-calidad.ps1 -Video .\entrada.mkv -Destino .\prueba517 -Inicio 1920 -Segundos 15 -Hilos 8 -QP 30 -Rondas 2
.\vulkanvvc.exe entrada.mkv mapa.mkv --inicio 1920 --segundos 2 --qp 30 --hilos 8 --flujo --sin-perfil --modo comparar --auditar-campo
```

El parámetro opcional -ExactoExistente permite usar un MKV de comparación y su informe adyacente para evitar recalcularlo. Debe proceder de la misma fuente, tramo y ajustes. En esta prueba se utilizó long517.mkv, generado con --modo comparar --campo --repetir 2. La referencia exacta y la prueba de interoperabilidad se guardan por separado.

VMAF usa vmaf_4k_v0.6.1 de libvmaf sobre la señal decodificada. La puntuación en HDR10 es orientativa. No es una evaluación perceptual HDR validada. Tampoco se puede inferir el rendimiento de otras películas a partir de un solo corte.
