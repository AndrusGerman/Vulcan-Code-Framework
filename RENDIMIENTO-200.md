# Studio 2.0.0 · Búsqueda de movimiento en RTX

## Resultado

Ryzen 9 8940HX y RTX 5070 Laptop. Se usaron dos fragmentos de Shang-Chi 4K HDR10 AV1 a 24 fps. Cada pasada convirtió 48 imágenes a H.266 con 8 hilos, preset faster, QP 30, NVDEC y raster SIMD. Medianas de dos rondas en orden inverso sin instrumentación de funciones, excluyendo la unión de pistas y la verificación. Una diferencia negativa indica menos tiempo con Vulkan.

| Corte | Mínimo de candidatos por barrido | CPU SIMD | Vulkan TZ | Diferencia |
|---|---:|---:|---:|---:|
| 32 min, umbral alto | 1024 | 6,898 s | 6,975 s | +1,12 % |
| 32 min, umbral de Studio | 128 | 7,773 s | 8,482 s | +9,13 % |
| 60 min, primera serie | 128 | 7,547 s | 6,348 s | −15,88 % |
| 60 min, repetición | 128 | 5,564 s | 5,304 s | −4,68 % |

En el minuto 60 la mejor pasada de CPU de la repetición fue 5,178 s frente a 5,303 s de Vulkan. La variabilidad entre rondas supera varias diferencias de mediana. No se controlaron potencia ni temperatura. No hay evidencia de una mejora sostenida ni de un ahorro del 20 %. En cada corte el vídeo H.266 fue idéntico en las rutas comparadas.

## Dónde se gasta el tiempo

El perfil CPU del minuto 32 registró 416.360.511 candidatos. El barrido rectangular sumó el 21,44 % de los tiempos exclusivos instrumentados, el refinamiento en estrella el 4,54 %, el diamante el 4,28 % y el resto de TZ el 2,03 %. Estos tiempos suman hilos concurrentes.

La primera pasada híbrida de la repetición del minuto 60 procesó 1.372 barridos en 1.366 envíos. Las marcas de tiempo del dispositivo midieron 3,22 ms y el envío con espera consumió 185,88 ms, incluyendo la ejecución en GPU. Se solapan con trabajo de otros hilos. El siguiente paso es acumular más barridos independientes por envío y medir si compensa diferir el consumo de resultados en VVenC.

La auditoría del minuto 32 con umbral 1024 y presupuesto de 32 barridos por imagen cubrió las 47 imágenes con búsquedas elegibles. La versión de subgrupos verificó 2.203.929 candidatos y la portable 2.202.213 sin diferencias. El orden multihilo cambia qué barridos entran en el presupuesto. Los shaders tardaron 49,27 y 44,22 ms respectivamente. La ruta de subgrupos no mostró ventaja de cálculo en esta prueba. Para forzar la versión portable, define VV_TZ_PORTABLE=1 en el entorno del proceso.

## Reproducir en PowerShell

Desde la carpeta del ejecutable, con rutas de salida nuevas y un archivo compatible, ejecuta una orden por prueba.

```powershell
.\vulkanvvc.exe entrada.mkv comparacion.mkv --modo comparar --inicio 1920 --segundos 2 --nvdec --qp 30 --hilos 8 --flujo --sin-perfil --tz-jerarquia --tz-min 128 --tz-imagen 32 --tz-limite 0 --repetir 2
.\vulkanvvc.exe entrada.mkv auditoria.mkv --modo comparar --inicio 1920 --segundos 2 --nvdec --qp 30 --hilos 8 --flujo --sin-perfil --tz-jerarquia --tz-min 1024 --tz-imagen 32 --tz-limite 0 --auditar-tz
.\vulkanvvc.exe entrada.mkv ajuste.mkv --modo auto --ajustar-rtx --dinamico --inicio 3600 --segundos 2 --nvdec --hilos 8 --qp 30 --repetir 2 --sin-perfil
```

Para el segundo corte cambia el inicio a 3600. En el ajuste automático se exploran perfiles combinados de hilos, búferes y tamaño máximo de lote. La selección valida el hash del vídeo de la muestra. El coste de calibrar seis perfiles se amortiza mejor en conversiones largas.

## Alcance

VVenC resuelve la predicción dependiente y el resto del flujo en CPU. La agrupación TZ reúne trabajo disponible del mismo fotograma. Los barridos aún requieren esperar al ganador antes de continuar cada refinamiento. La inicialización se solapa con el arranque del decodificador y los demás trabajadores pueden usar SIMD mientras la cola está ocupada. La entrada de cada cola TZ se redujo de 112 a 32 MiB. El límite de filas simultáneas es 16 × 768, inferior a las 16.384 entradas de caché disponibles.
