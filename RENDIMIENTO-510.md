# VulkanVVC Studio 5.10.0 · Motor de movimiento por fotograma

## Cómo funciona

El motor se integra en VVenC al iniciar el procesamiento de CTU. Solicita el original de luminancia y hasta dos referencias reconstruidas distintas, una por lista. Solo usa imágenes completas y marcadas como reconstruidas. Si faltan referencias vuelve a intentarlo cada 64 CTU. Es un análisis de la imagen completa iniciado durante su codificación. Las primeras CTU pueden terminar antes de disponer del mapa.

El hilo que acepta una tarea copia los planos necesarios a memoria privada. Una cola FIFO de tres trabajos pendientes alimenta un hilo Vulkan con su propio dispositivo, buffers y sincronización. La consulta desde InterSearch nunca espera una valla GPU. Si la cola está ocupada, la referencia no coincide o no hay mapa, VVenC conserva la búsqueda normal. El cierre sí espera a que termine el trabajo. Las copias iniciales consumen tiempo en la CPU. En este equipo el búfer de 128 MiB fue local al dispositivo. Hay dos ranuras de originales y seis de reconstrucciones. El límite es 8.388.608 píxeles por plano. La caché de mapas conserva hasta 32 posiciones de imagen.

El shader usa un grupo de 64 hilos por bloque de 32 × 32 y referencia. Analiza 64 muestras espaciadas cuatro píxeles. Hace tres búsquedas de 49, 25 y 9 posiciones con pasos de 4, 2 y 1 píxel, reducción en memoria compartida y desempate estable. Una sola entrega a Vulkan incluye todas las etapas y referencias de esa imagen. Los vectores aproximados de píxel entero tienen un alcance máximo de ±17 píxeles por eje. VVenC continúa realizando el refinamiento fraccionario, las decisiones de tasa y distorsión y la codificación H.266.

**Exacto.** Se vuelven a calcular en CPU cuatro posiciones legales cercanas con las muestras y el coste de vector efectivos. El mejor coste acota el barrido sin sustituir el orden de desempate. Se compara el SHA-256 del flujo H.266 en modo comparar.

**Turbo.** Para bloques de hasta 32 × 32 con SAD de la predicción de hasta 1024 en 64 muestras, permite acortar el barrido a cuatro posiciones. En zonas de poco error y con una solución válida sin coeficientes residuales puede omitir particiones opcionales de luminancia. Las particiones obligatorias se conservan. La llegada asíncrona del mapa puede cambiar las decisiones y el resultado binario entre ejecuciones. Es una opción experimental.

## Resultado local

Shang-Chi 4K HDR10, segundo 1920, 48 fotogramas por pasada, decodificación CPU, Ryzen 9 8940HX, RTX 5070 Laptop, preset faster, 8 hilos y QP 30. Dos pasadas por modo sin auditoría ni perfilado. Se ejecutaron CPU, exacto, Turbo, Turbo, CPU y exacto. Los tiempos incluyen entrada y codificación y excluyen multiplexado y verificación.

| Motor | Pasada 1 | Pasada 2 | Mediana | Bytes del vídeo | SSIM global | PSNR medio |
|---|---:|---:|---:|---:|---:|---:|
| CPU SIMD | 8,982 s | 9,106 s | 9,044 s | 281994 | 0,998020 | 52,623 dB |
| Campo exacto | 9,206 s | 9,318 s | 9,262 s | 281994 | 0,998020 | 52,623 dB |
| Campo Turbo | 9,173 s | 9,263 s | 9,218 s | 281400 / 281386 | 0,998024 | 52,627 / 52,628 dB |

FFmpeg comparó los 48 fotogramas decodificados contra el AV1 de entrada en YUV 4:2:0 de diez bits. CPU y exacto produjeron el mismo flujo. El resultado de calidad de ese flujo se aplica a ambos. Son métricas sobre valores de señal HDR, sin evaluación perceptual ni demostración de equivalencia visual general. Turbo cambió el flujo en ambas ejecuciones. Las muestras son demasiado breves para demostrar una ventaja sostenida. CPU SIMD continúa como opción inicial.

La primera pasada exacta calculó 92 mapas y 750.720 vectores en 47 envíos. VVenC utilizó 254.275 predicciones y mejoró el límite de búsqueda 4.749 veces. Hubo 58 reutilizaciones de planos y se subieron 1.344 MB. Preparar las copias en CPU tomó 251 ms, la subida 145 ms y los shaders 47 ms. Estos tiempos se solapan. Turbo redujo 38.203 y 38.152 barridos y evitó 9.390 y 9.356 pruebas de partición. La siguiente prioridad es reducir las copias de planos y el coste de comprobar predicciones que rara vez mejoran el límite.

La auditoría independiente mapa510.json comprobó 6.072 vectores, costes y desempates contra la búsqueda CPU de tres etapas sin discrepancias. Comprueba una muestra en 4K y todos los bloques de mapas de hasta 512 posiciones. Campo510.html incluye el mapa con más vectores no nulos de esa ejecución. El visor muestra el bloque, el desplazamiento y el error medio antes y después del movimiento.

## Repetir en PowerShell

Usa un nombre de destino libre en cada ejecución.

```powershell
$opciones = @('--inicio',1920,'--segundos',2,'--hilos',8,'--qp',30,'--flujo','--sin-perfil')
.\vulkanvvc.exe entrada.mkv exacto.mkv @opciones --modo comparar --campo
.\vulkanvvc.exe entrada.mkv turbo.mkv @opciones --modo vulkan --campo-turbo
.\vulkanvvc.exe entrada.mkv mapa.mkv @opciones --modo comparar --auditar-campo
```

Abre el visor local y elige mapa.json para inspeccionar el último ejemplo. El JSON contiene los vectores y los errores, sin imágenes de la película.
