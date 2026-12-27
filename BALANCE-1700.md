# VulkanVVC Studio 17.0.0-rc1

**Balance 17** es un perfil con pérdida para VVC de 10 bits. Usa Vulkan Compute y VVenC en CPU. En Studio se elige al final de la lista de codificación. El nivel predeterminado de --balance17 es N2. Para el ajuste probado en 4K selecciona N3 o usa --nivel17 3. La opción de CPU se conserva como predeterminada.

## Cómo convertir y medir

En PowerShell 7, desde la carpeta portátil, elige un nombre de salida nuevo.

```powershell
.\vulkanvvc.exe entrada.mkv salida.mkv --modo vulkan --balance17 --nivel17 2 --qp 30 --hilos 8 --sin-perfil
.\balance17.ps1 -Entrada entrada.mkv -Directorio prueba17 -Inicio 1800 -Segundos 60 -Rondas 2 -Hilos 8 -Nivel 2 -Auditar
```

El banco alterna el orden CPU/Vulkan. Con -Cola -Rondas 3 -Nivel 2 ejecuta primero los controles CPU y después la serie Vulkan en un solo proceso. Usa un directorio nuevo y deja los MKV, registros, medidas por cuadro y resultados.csv. La medición de calidad va después de cronometrar las conversiones. Se exige una mejora de FPS de al menos el 30 %, pérdida de VMAF estrictamente menor que 1 y cambio de tamaño del vídeo entre −5 % y +5 %. Los tres umbrales se comprueban en cada ronda, sin redondear. Una escena corta solo sirve de diagnóstico.

## Qué cambia

- **16.1 y 16.2**. Se conservan la búsqueda local en bloques difíciles y la pasada con residuo. La poda de mezcla y particiones depende de la capa temporal, el coste inicial y el movimiento de los originales. Se desactiva IBC en Balance tras un fallo de decodificación en una prueba preliminar. No se aisló IBC como causa única.
- **16.3**. Cada grupo de 64 invocaciones evalúa hasta cuatro predicciones de luminancia de 16×16 mediante dieciséis transformadas Hadamard de 4×4 por predicción. Se contabilizan las predicciones válidas, incluidas posiciones repetidas si coinciden el vector central y el vector cero.
- **16.4**. La GPU calcula covarianzas ALF por regiones con hasta 512 bloques por lote y estadísticas SAO de bandas. Se consumen en VVenC. Por conversión hay un cupo de ocho trabajos de cada tipo, ampliado a 64 en auditoría. Los demás se resuelven en CPU. El cupo limita el coste de sincronización.
- **16.5**. Se piden 16 plazas de caché en automático con reducción por presión de memoria. Se comparan la referencia contigua y otra anterior, hasta 12 pares atrás. La cola admite 24 pares en el host. La VRAM mantiene las referencias y pirámides. Una política por antigüedad evita retener la referencia que acaba de agotar su último uso. Los mapas usan parejas de originales y se consultan sin esperar. Si faltan se conserva la búsqueda normal.
- **16.6**. El shader puntúa la opción sin residuo y la opción cuantizada sobre todo el bloque de luminancia, usando error cuadrático y una estimación de bits por niveles. La auditoría escalar contrasta SAD, SATD y coste del candidato elegido en una muestra de bloques. La selección de candidatos es aproximada. La reconstrucción normativa, la crominancia y el coste definitivo dependiente de CABAC siguen en VVenC.

El nivel 1 conserva más decisiones de VVenC. El 2 fija el mínimo QT inter en 8 y desactiva CCALF. El 3 acorta la búsqueda, conserva el detalle intra y fija ese mínimo inter en 16 para anchuras de al menos 3840. En anchuras menores desactiva DMVR. Las diferencias de velocidad incluyen estos cambios de herramientas. No se puede atribuir toda la ganancia a los shaders.

## Pruebas locales

RTX 5070 Laptop. VVenC faster, ocho hilos, QP 30 y libdav1d en todas las variantes. Los controles regionales con SIMD y Sprint corresponden a v16.0.0-rc3. Se volvió a medir la calidad en los 1.439 fotogramas de cada salida. Thunderbolts comienza en 1800 s y Shang-Chi en 1920 s. Se comparan bytes del flujo VVC, sin otras pistas ni contenedor. Los FPS cubren inicialización, lectura, conversión y codificación, antes del multiplexado. VMAF usa vmaf_v0.6.1 en HD y vmaf_4k_v0.6.1 en 4K. La medida sobre señal HDR sin conversión de tono es orientativa.

| Escena | FPS CPU → Balance | Ganancia | Pérdida VMAF | Tamaño | Cumple |
|---|---:|---:|---:|---:|---:|
| Thunderbolts · 1080p · N2 · 1 | 37,85 → 50,39 | +33,13 % | 0,618 | -3,45 % | Sí |
| Thunderbolts · 1080p · N2 · 2 | 37,85 → 46,50 | +22,86 % | 0,618 | -3,45 % | No |
| Shang-Chi · 4K · N3 · 1 | 6,35 → 8,23 | +29,62 % | 0,821 | -1,24 % | No |
| Shang-Chi · 4K · N3 · 2 | 6,35 → 8,33 | +31,23 % | 0,821 | -1,24 % | Sí |

En una misma cola de tres trabajos de 1080p el nivel 2 alcanzó 50,71 FPS (+33,98 %), contando la primera inicialización. Las tres salidas tienen el mismo SHA-256 de vídeo que las dos pasadas individuales. El dispositivo se reutilizó en el segundo y tercer trabajo. Los FPS fueron 50,45, 50,78 y 50,90 respectivamente.

En 1080p se repitió también el control con el ejecutable 17. Dio 37,64 FPS y produjo el mismo vídeo que CPU 16. En 4K se comparan dos arranques, el segundo tras una auditoría sintética fuera del cronómetro. La media conjunta de ambas ejecuciones es +30,42 %. En 1080p las dos pasadas independientes promedian +27,79 %. El perfil de cada resolución se eligió con estas escenas. La prueba no demuestra el mismo resultado en otras películas.

Sprint 16 produjo 4.686.627 bytes en 1080p y 16.919.961 bytes en 4K. Balance produjo 2.277.981 y 10.443.839 bytes con los ajustes de la tabla. El nivel 3 en 1080p llegó a 52,04 FPS pero perdió 1,037 puntos VMAF y se descartó para esa escena.

La auditoría con 48 fotogramas sintéticos comprobó 329 resultados de movimiento, 1.188.352 valores de covarianza y 4.096 valores SAO sin diferencias. Activar la auditoría no cambió el hash del vídeo de prueba. El informe Balance17.html y el CSV incluyen controles, pasadas individuales y la cola. Se mantiene la etiqueta de candidata porque el objetivo no se alcanza en todas las ejecuciones.
