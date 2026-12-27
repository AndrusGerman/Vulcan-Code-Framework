# VulkanVVC Studio 17.3.0-rc1

El perfil Lotes adelanta la búsqueda fraccionaria de una referencia MCTF y agrupa búsquedas DMVR de la misma unidad de codificación. La auditoría puede comprobar hasta 2.048 transformadas del mismo tamaño por envío. En la conversión normal cada transformada sigue en la ruta síncrona de decisión de VVenC.

## Comparación con carga fija

Tres ejecuciones de cada configuración sobre los mismos 120 fotogramas de Thunderbolts, desde el segundo 1800. Se usaron una RTX 5070 Laptop, VVenC faster, ocho hilos, QP 30 y Balance N2. Se alternó el orden de las versiones. Se midieron 14.336 trabajos por ejecución en cinco rutas. Solo se incluyen los envíos de esas rutas, sin contar otros motores Vulkan.

| Prueba | Envíos 17.2 | Envíos 17.3 | Cambio | FPS 17.2 | FPS 17.3 | Cambio FPS |
| --- | --- | --- | --- | --- | --- | --- |
| Conversión | 5932 | 3581 | -39,63 % | 36,47 | 38,24 | +4,86 % |
| Auditoría | 6228 | 130 | -97,92 % | 35,36 | 40,50 | +14,52 % |

Los envíos son medias redondeadas por ejecución. Los FPS se calculan dividiendo el total de fotogramas por el tiempo de conversión acumulado sin el arranque. La prueba incluye lectura, vaciado y escritura del vídeo VVC. El empaquetado MKV queda fuera. Los SHA-256 de los doce flujos coinciden. Cada auditoría comparó 2.859.008 valores sin errores.

La cuota de MCTF equivale a 6.144 búsquedas en rejilla de ocho candidatos. En 17.3 se agrupan las tres etapas de cada uno de los 2.048 bloques en un envío con seis despachos de cómputo. La versión anterior tomaba las primeras rejillas disponibles. Las coordenadas elegidas y la distribución CPU/GPU pueden cambiar aunque las cuotas y el vídeo resultante coincidan. DMVR y cada tamaño de transformada tienen una cuota de 2.048 trabajos.

## Tiempo de los hilos de VVenC

| Prueba | Ruta | Envíos 17.2 | Envíos 17.3 | ms de hilo 17.2 | ms de hilo 17.3 |
| --- | --- | --- | --- | --- | --- |
| Conversión | MCTF | 1312 | 1 | 996,94 | 0,19 |
| Conversión | DMVR | 1178 | 122 | 280,03 | 29,34 |
| Conversión | Transformadas | 3442 | 3458 | 1318,45 | 1338,19 |
| Auditoría | MCTF | 1641 | 1 | 949,86 | 0,71 |
| Auditoría | DMVR | 1196 | 126 | 286,21 | 43,48 |
| Auditoría | Transformadas | 3391 | 3 | 1282,58 | 0,00 |

| Prueba | ms de hilo 17.2 | ms de hilo 17.3 | Cambio | Total 17.2 en ms | Total 17.3 en ms |
| --- | --- | --- | --- | --- | --- |
| Conversión | 2595,42 | 1367,72 | -47,30 % | 4482 | 4452 |
| Auditoría | 2518,65 | 44,19 | -98,25 % | 3711 | 3421 |

Los tiempos de hilo suman intervalos que se solapan. En las llamadas síncronas incluyen cola, preparación interna, envío y espera de respuesta. En los paquetes DMVR se cronometra el consumo. En la ruta anticipada MCTF se mide la espera al pedir resultados pendientes. La auditoría diferida de transformadas mide las pausas si se llena la cola. La generación en segundo plano y el vaciado final cuentan en el total de conversión. Los milisegundos de hilo no se pueden restar del tiempo de reloj. La columna total incluye el arranque, que puede variar al crear los recursos.

## Pruebas de los perfiles de Studio

En Studio, elegir Lotes 17.3 · N2 para probar 1.024 bloques por lote en 1080p o Lotes 17.3 · N3 para 2.048 en 4K. Ambos ofrecen 2.048 trabajos DMVR por conversión y ocho por tamaño de transformada. Los perfiles Balance anteriores conservan la cuota pequeña de ocho trabajos por ruta. Aquí se compara el uso habitual de los perfiles, con distintas cantidades de trabajo GPU.

Dos pasadas por versión sin cronometraje interno sobre 10 segundos de Thunderbolts en 1080p y 5 segundos de Shang-Chi en 4K desde el segundo 1920.

| Escena | FPS 17.2 | FPS 17.3 | Cambio |
| --- | --- | --- | --- |
| 1080p N2 | 47,84 | 49,05 | +2,53 % |
| 4K N3 | 10,03 | 10,21 | +1,84 % |

Una pasada de 60 segundos por escena con 1.439 fotogramas. Se usa como referencia la ejecución archivada de 17.2 en la misma máquina. Los tiempos totales incluyen el arranque. Cambios pequeños pueden depender de temperatura, carga o frecuencia.

| Escena | FPS 17.2 | FPS 17.3 | Cambio | Total 17.2 en s | Total 17.3 en s | Arranque 17.3 en s |
| --- | --- | --- | --- | --- | --- | --- |
| 1080p N2 | 52,15 | 51,87 | -0,53 % | 27,90 | 28,18 | 0,439 |
| 4K N3 | 9,90 | 9,88 | -0,24 % | 145,58 | 146,11 | 0,468 |

| Escena | Bloques MCTF | Candidatos | Envíos MCTF | Envíos DMVR | Envíos transformadas | Espera MCTF en ms | Productor en ms |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1080p N2 | 403456 | 9682944 | 394 | 121 | 24 | 181,78 | 841,35 |
| 4K N3 | 602112 | 14450688 | 294 | 132 | 24 | 49,41 | 1156,36 |

Los flujos VVC de las escenas cortas y largas coinciden bit a bit con sus controles de Balance 17.2. No se volvió a calcular VMAF. El resultado cubre las escenas probadas. En los dos cortes de un minuto la versión nueva quedó ligeramente por debajo del control. La reducción de envíos con carga fija no demuestra una aceleración sostenida del conversor. Se mantienen los perfiles anteriores para permitir comparaciones y se conserva la CPU como opción inicial.

## Límites y verificación

El planificador trabaja con bloques completos de la última referencia usando el nivel anterior de la pirámide. Los bloques parciales y las decisiones que necesitan al vecino de arriba o de la izquierda permanecen en el orden original. El productor prepara los datos mientras el grupo de hilos codifica otras regiones. El máximo configurable por lote es de 8.192 bloques. En una prueba 4K con ese tamaño se verificaron 196.608 candidatos MCTF en un único envío. También se validó una cola final de 67 bloques y un lote parcial de transformadas.

Las transformadas de 8×8, 16×16 y 32×32 siguen siendo el principal coste síncrono de las cinco rutas al elevar todas las cuotas. La auditoría conserva las muestras de entrada y el resultado SIMD en memoria propia hasta que se puede verificar el lote. Sus FPS no describen la velocidad de conversión normal.

## Reproducir el banco

PowerShell 7 desde el directorio portátil, con un vídeo propio y un directorio de salida nuevo. Sin el parámetro Anterior se compara el mismo ejecutable con la agrupación desactivada y activada. Para comparar versiones, indicar la ruta del ejecutable 17.2.

`./banco173.ps1 -Entrada clip.mkv -Directorio prueba -Segundos 5 -Bloques 2048 -Rondas 3 -Anterior ../anterior/vulkanvvc.exe`

`./vulkanvvc.exe clip.mkv salida.mkv --modo vulkan --balance17 --nivel17 3 --lotes173 2048 --dmvr 2048 --hilos 8 --qp 30 --segundos 60 --sin-perfil`

Lotes173.csv incluye tiempos, contadores y huellas. Las filas old son controles cortos. Las series C, D y E corresponden a la compilación nueva. El sufijo mix identifica conversión con carga fija y audit su auditoría. Las filas check cubren límites. Las filas final de cada versión cubren un minuto.
