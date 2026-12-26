# VulkanVVC Studio 5.23.0

## Rendimiento con recortes experimentales

En un Ryzen 9 8940HX con RTX 5070 Laptop, Escenas usó un 9,73 % menos de tiempo acumulado para los mismos 576 fotogramas por motor. El caudal agregado subió un 10,78 %. El tiempo de CPU del proceso cayó un 10,04 % y el vídeo elemental ocupó un 0,46 % menos. El efecto combina preanálisis Vulkan, menos pruebas de partición y menos búsquedas de VVenC. No se ha aislado cuánto aporta cada cambio.

| Fuente y posición | SIMD (s) | Escenas (s) | Ahorro (%) | Δ bytes (%) | Δ VMAF | Δ PSNR (dB) | Δ SSIM |
|---|---:|---:|---:|---:|---:|---:|---:|
| Shang-Chi 4K 32:00 | 13,531 | 12,092 | 10,632 | -0,682 | -0,193 | -0,092 | -0,000040 |
| The Fantastic Four 4K 40:00 | 14,250 | 12,794 | 10,218 | -0,083 | -0,036 | -0,032 | -0,000013 |
| Thunderbolts 1080p 30:00 | 3,093 | 2,746 | 11,233 | 0,224 | -0,165 | -0,070 | -0,000030 |
| Shang-Chi 4K 60:00 | 9,841 | 9,121 | 7,317 | -0,904 | -0,187 | -0,103 | -0,000064 |

Se muestran medias de dos pasadas. Los cambios son de Escenas respecto a SIMD. En cada corte, la pasada más lenta de Escenas terminó antes que la más rápida de SIMD. Los dos flujos SIMD de cada corte coincidieron. Los de Escenas variaron por la llegada asíncrona de los mapas. La trama de salida puede cambiar con la carga del equipo.

Fuentes AV1 locales, 72 fotogramas por corte. VVenC faster, QP 30, ocho hilos, libdav1d y procesamiento en flujo. Orden fijo SIMD, Escenas, Escenas, SIMD. Perfil detallado desactivado y telemetría en ambas rutas. El cronómetro interno de conversión excluye la evaluación posterior y el empaquetado final. El banco verifica fotogramas y compara las salidas con la fuente a 10 bits por índice de imagen. Usa VMAF 4K para UHD y VMAF estándar para 1080p. En HDR es un indicador sobre valores de señal sin adaptación perceptual HDR. No se comparan puntuaciones absolutas entre modelos.

## Auditoría exacta independiente

Shang-Chi, segundo 1920, 48 imágenes 4K, con instrumentación. El vídeo elemental coincidió con SIMD. CPU tardó 9,86 s y Vulkan con auditoría 10,22 s. El coste de auditar impide usar este par para estimar el rendimiento normal. Se verificaron 9.834 resultados sin discrepancias. Hubo 149 mapas en 47 envíos, con 2, 7, 19 y 19 envíos de una a cuatro referencias y 105 aciertos de caché. El modo exacto conserva las decisiones de VVenC.

La ejecución Vulkan registró 97.920 CTU. En 96.286 el primer bloqueo observado fue la izquierda, en 1.582 la fila anterior y en dos la diagonal superior derecha. La comprobación se hace en orden. Las esperas se solapan, incluyen tiempo en cola y no equivalen a inactividad de CPU. El visor CTU523.html muestra las 100 mayores esperas entre las primeras 131.072 muestras. Los totales cubren todas las CTU.

## Cambios y límites

- 5.18 añade dependencias, rechazos y tiempos por CTU. El visor también acepta otros JSON con perfil activo.
- 5.19 evalúa hasta cuatro referencias reconstruidas por envío y conserva cinco posiciones para reutilizarlas.
- 5.20 acorta las pruebas inter cuando hay una fusión admisible sin residuo en una región uniforme. Fusion cuenta oportunidades, no el número de operaciones ahorradas.
- 5.21 predice hojas y ejes de división. En la serie se omitieron pruebas de división por hoja. El contador de ejes quedó en cero, por lo que falta validar esa rama con otras escenas.
- 5.22 elige por imagen una política tranquila, mixta o conservadora a partir del primer mapa. No detecta límites de planos completos.
- 5.23 añade --energia. Con --escenas empieza con dos referencias y baja a una si la carga del proceso supera el 84 % de los hilos solicitados o la potencia supera 40 W. Recupera dos por debajo o al alcanzar el 63 % y 28 W. Sin telemetría válida no ajusta el presupuesto. Sin --energia permite hasta cuatro.

La potencia es la de la GPU NVIDIA de índice cero, incluye otros procesos y se consulta entre llamadas al codificador. Se descartan valores inválidos y se integra solo entre muestras válidas. El CSV omite julios si se cubrió menos del 99 % del intervalo. Se descartó una serie preliminar con lecturas anómalas. No se midieron vatios de CPU ni ahorro energético conjunto. No se alteraron límites de potencia.

## Repetición

Sigue los comandos de INICIO.md con las fuentes en el orden de la tabla, -Inicio 1920,2400,1800,3600 y -Segundos 3. Usa -SinEnergia en banco-escenas.ps1 para explorar cuatro referencias sin el controlador. Para la auditoría usa una salida nueva.

```powershell
.\vulkanvvc.exe .\entrada.mkv .\auditoria.mkv --inicio 1920 --segundos 2 --qp 30 --hilos 8 --flujo --modo comparar --auditar-campo
```

La ventaja comprobada se limita a cortes cortos en modo con pérdida. Para v6.0 quedan secuencias largas de acción, medición térmica sostenida y validación a calidad comparable en más contenidos. Se conserva CPU optimizada como modo inicial.
