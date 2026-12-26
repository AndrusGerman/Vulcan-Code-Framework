# VulkanVVC Studio 3.0.0 · Planificador continuo

## Rendimiento en la RTX 5070 Laptop

Se compararon dos cortes de 48 imágenes de Shang-Chi AV1 4K HDR10 con el mismo decodificador NVDEC, VVenC a QP 30, preset faster, 8 hilos y búsqueda SIMD. Cada corte tuvo dos rondas en orden inverso, con instrumentación interna y auditoría desactivadas para cronometrar. El tiempo de conversión excluye el multiplexado y la verificación final.

| Inicio | CPU SIMD | Vulkan TZ 3.0 | Tiempo adicional de TZ | Envíos medios 2.0 → 3.0 | Barridos por pasada |
|---|---:|---:|---:|---:|---:|
| 32 min | 8,870 s | 9,020 s | 1,69 % | 1.473 → 647,5 | 1.504 |
| 60 min | 6,487 s | 6,566 s | 1,21 % | 1.365 → 1.219,5 | 1.372 |

Los envíos se redujeron un 56,0 % y un 10,7 % frente a las ejecuciones de Studio 2.0 con el mismo umbral. En el primer corte la política nueva priorizó regiones grandes, con 2,19 millones de candidatos de media frente a 1,30 millones. El segundo mantuvo 231.868. Las ejecuciones de ambas versiones ocurrieron en momentos diferentes. No se controlaron potencia ni temperatura. Las diferencias de tiempo frente a CPU son pequeñas y no demuestran una mejora sostenida. Para conversiones normales se mantiene CPU optimizada como opción inicial.

## Qué se comprobó

Los flujos H.266 de cada corte coincidieron con la CPU y con la referencia anterior. La auditoría adicional del minuto 32 usó un mínimo de 1.024 candidatos. Con el shader de subgrupos y el semáforo de línea temporal se comprobaron 2.259.894 candidatos sin errores. Se procesaron 47 imágenes inter, 1.504 barridos en 598 envíos y hasta seis regiones juntas. La caché reutilizó 8.684.046 bytes. La poda omitió 312.703 candidatos por cota estricta. La auditoría calcula en CPU los omitidos y verifica el ganador y los empates.

Con dos colas, el shader portable y fences, se comprobaron otros 2.256.735 candidatos sin errores. De 899 lotes, 759 empezaron mientras la otra cola estaba ocupada. El contador mide solapamiento de trabajo en el host. No demuestra que ambos shaders se ejecutaran físicamente al mismo tiempo.

## Implementación

- **2.1** reúne solicitudes con una ventana breve. En la versión final el objetivo es de 52 microsegundos o cuatro solicitudes listas. La planificación del sistema operativo puede alargar la espera.
- **2.2** conserva filas y ventanas solapadas en un búfer que el equipo identificó como local al dispositivo. Cada coincidencia se confirma contra una copia de los píxeles en CPU. La caché es acotada y no requiere conservar todas las imágenes completas.
- **2.3** usa un contador de semáforo por cola en Vulkan 1.2 donde esté disponible. Cada trabajador espera su valor antes de leer los resultados y reutilizar su memoria. Hay una alternativa con fences.
- **2.4** los grupos de trabajo de la dimensión Y procesan regiones independientes, incluso de distintas imágenes.
- **2.5** la CPU prueba cuatro hipótesis con SIMD en barridos jerárquicos de más de 64 muestras. Solo adelanta una cota. La decisión se toma después de la búsqueda y respeta el orden de desempate.
- **3.0** mantiene un trabajador por cola durante cada pasada y asigna el resto a SIMD. En imágenes densas cede el arranque a CPU para reunir más regiones independientes. El codificador espera las decisiones de las que depende cada refinamiento. La codificación H.266 sigue siendo híbrida.

## Reproducción

En PowerShell, desde el directorio del ejecutable, usa una fuente compatible y destinos nuevos. Para el segundo corte cambia el inicio a 3600.

```powershell
.\vulkanvvc.exe entrada.mkv prueba.mkv --modo comparar --inicio 1920 --segundos 2 --nvdec --qp 30 --hilos 8 --flujo --sin-perfil --tz-jerarquia --tz-min 128 --tz-imagen 32 --tz-limite 0 --repetir 2
.\vulkanvvc.exe entrada.mkv auditoria.mkv --modo vulkan --inicio 1920 --segundos 2 --nvdec --qp 30 --hilos 8 --flujo --sin-perfil --tz-jerarquia --tz-min 1024 --tz-imagen 32 --tz-limite 0 --auditar-tz
```

Para la prueba de compatibilidad define VV_TZ_FENCE=1 y VV_TZ_PORTABLE=1 solo en el entorno del proceso y añade `--tz-lotes 2` a la auditoría. La mejora pendiente es reducir las esperas de las regiones pequeñas. En el minuto 60 se acumularon 338 ms de envío y espera por pasada, frente a 189 ms en la medición histórica.
