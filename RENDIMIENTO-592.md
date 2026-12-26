# VulkanVVC Studio 5.9.2 · Planificación de la búsqueda inter

## Qué se midió

Shang-Chi, inicio 1920 s, 3840 × 2160, AV1 HDR10, salida H.266 QP 30, preset faster, 8 hilos y decodificación por CPU. Ryzen 9 8940HX y GeForce RTX 5070 Laptop. El tiempo de entrada y codificación excluye el multiplexado y la verificación. Dos rondas en orden CPU, híbrido, híbrido, CPU. Cada pasada abarca 360 fotogramas, 15 segundos de contenido. Los tiempos de la versión anterior pertenecen a otra sesión. La comparación de velocidad usa únicamente la CPU de esta sesión.

## Planificador

- 5.8 agrupa solicitudes de CTU activas, con un objetivo de seis por lote y una ventana de hasta 165 microsegundos de espera activa. El envío puede incluir menos solicitudes al expirar la ventana. Se evitan peticiones aisladas al principio de la imagen. El histograma de intentos se desactiva al cronometrar el modo denso. A diferencia de los contadores de trabajo ejecutado, durante la auditoría puede contar varios intentos por barrido.
- 5.8.1 aplica una política de frecuencia a los cuatro planos completos de luminancia por cola. Divide los contadores por dos cada 512 ventanas interiores y usa la caché de filas hasta alcanzar 96 accesos. Una colisión del contador afecta a la prioridad. La identidad del plano se valida por separado con pasada, POC y dirección.
- 5.8.2 adelanta solicitudes mientras se completan otros radios del diamante. Vuelve a comprobar el rango y el espaciado antes de consumir el resultado. En 5.9.2 también se anticipan los casos del segundo diamante y el refinamiento de dos puntos.
- 5.9 delega a Vulkan todas las filas salvo el primer octavo redondeado hacia abajo en retículas de al menos 8 × 8. Al comparar con 5.7.1 se redujo el presupuesto de 32 a 20 barridos por imagen y aumentó la fracción GPU de cada barrido. Los candidatos son posiciones, no una medida ponderada de píxeles ni de operaciones. El rendimiento observado combina todos estos cambios.
- 5.9.1 explora los cuatro vecinos axiales con el kernel SIMD de VVenC en auditoría. Es una medición en paralelo a la decisión original, sin alterar el ganador. No se trasladaron diamante y estrella completos a GPU.
- 5.9.2 consulta las estadísticas del ejecutable de Vulkan mediante VK_KHR_pipeline_executable_properties cuando VV_PIPELINE_STATS está presente al crear el motor. El controlador informó de 39 registros, 13.824 bytes de binario, 0 bytes de pila y 0 bytes de memoria compartida. El dato de memoria local por hilo fue inverosímil y se excluyó del análisis. La API no informó de la ocupación efectiva. Los registros por sí solos no permiten medirla.

## Auditorías de 48 fotogramas

| Ruta | Barridos | Candidatos | Anticipados y usados | Entrada MB | Errores |
|---|---:|---:|---:|---:|---:|
| Densa | 3008 | 3998120 | 2998 | 332,72 | 0 |
| Densa con VRAM y jerarquía | 3008 | 3997770 | 2998 | 314,97 | 0 |

Ambas coincidieron con el SHA-256 del flujo H.266 de CPU. La auditoría jerárquica comprueba el ganador global con el coste CPU de los candidatos podados. En VRAM se cargaron 3 planos completos y se atendieron 599 barridos desde esos planos. La auditoría histórica 5.7.1 cargó 55 planos y atendió 2602 barridos. Las posiciones seleccionadas, su reparto y el tamaño de la región cambiaron entre versiones. Las cifras de transferencia incluyen las filas usadas cuando no se admite un plano completo.

| Patrón | Pruebas interiores | Predicciones que mejoraron el centro | Coincidencias con el ganador de radio uno entre esas mejoras |
|---|---:|---:|---:|
| Diamante | 405482 | 317892 | 136105 (42,81 %) |
| Estrella | 569599 | 294727 | 188478 (63,95 %) |

Los aciertos son coincidencias de coordenadas con la decisión de VVenC, incluyendo sus desempates. La predicción no sustituye la evaluación completa.

## Resultado de velocidad

| Ronda | CPU SIMD | Inter denso | Tiempo adicional | Envíos | Candidatos GPU |
|---|---:|---:|---:|---:|---:|
| 1 | 58,820 s | 61,587 s | 4,70 % | 1535 | 4131219 |
| 2 | 57,473 s | 58,429 s | 1,66 % | 1508 | 4129816 |
| Mediana | 58,147 s | 60,008 s | 3,20 % | | |

Las dos pasadas híbridas juntas hicieron 3043 envíos frente a los 4635 históricos (−34,35 %), con 8261035 posiciones frente a 7556379 (+9,33 %). La media de candidatos por envío pasó de 1630 a 2715 (+66,52 %). Se consumieron los 5994 barridos anticipados. Los cuatro flujos H.266 coincidieron con el SHA-256 de la prueba anterior.

El tiempo de GPU medido por marcas de tiempo fue 36,86 y 36,89 ms. Desde el host, los envíos y esperas acumularon 623,70 y 777,37 ms. La preparación de entradas consumió 251,19 y 270,66 ms. Los tiempos de espera de los hilos sumaron 2838 y 3386 ms. Estas métricas se solapan. No deben sumarse ni descontarse del tiempo total como si fueran secuenciales.

Para estas condiciones se recomienda CPU SIMD. El híbrido tardó más en ambas rondas. El objetivo de 6.0 de demostrar una ventaja sostenida sigue pendiente. Las pruebas cubren un solo corte. No se extrapolan a una película completa.

## Reproducción

En Studio elegir **Comparar inter denso**, CPU para decodificación, inicio 1920, 15 segundos, QP 30, preset faster y ocho hilos. En PowerShell desde la carpeta del ejecutable usar destinos nuevos.

```powershell
$comun = @('--inicio',1920,'--qp',30,'--hilos',8,'--flujo','--sin-perfil','--inter-denso','--tz-limite',0)
.\vulkanvvc.exe entrada.mkv inter592.mkv @comun --segundos 15 --modo comparar --tz-min 1024 --tz-imagen 20 --repetir 2
$env:VV_PIPELINE_STATS='1'
try {
    .\vulkanvvc.exe entrada.mkv final592-0.mkv @comun --segundos 2 --modo vulkan --tz-min 512 --tz-imagen 64 --auditar-tz
    .\vulkanvvc.exe entrada.mkv final592-1.mkv @comun --segundos 2 --modo vulkan --tz-min 512 --tz-imagen 64 --auditar-tz --inter-vram
} finally {
    Remove-Item Env:VV_PIPELINE_STATS
}
.\comparar-inter.ps1 inter571.json inter592.json
```

El comparador de informes requiere igual número de rondas, decodificador, hilos, flujo H.266 y preset. Rechaza informes con auditoría TZ o perfilado activos y pares sin envíos Vulkan.
