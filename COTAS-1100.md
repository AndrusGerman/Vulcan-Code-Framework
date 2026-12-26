# VulkanVVC Studio 11.0.0 · Descarte por cotas

La interfaz ofrece Comparar cotas y Vulkan cotas. Son modos experimentales con QP fijo. CPU regional sigue siendo la opción más rápida en las muestras de película de esta serie.

## Repetición de las pruebas

Desde la carpeta del programa, usa un directorio nuevo y ajusta Inicio a la escena.

```powershell
.\cotas.ps1 -Entrada .\clip.mkv -Directorio .\medicion -Inicio 1800 -Segundos 1 -Auditar
.\cotas.ps1 -Entrada .\clip.mkv -Directorio .\segunda -Inicio 1800 -Segundos 4 -Invertir
```

El script compara SHA-256 del flujo VVC en CPU regional, CPU con cotas, SIMD y Vulkan con cotas. Invertir cambia el orden de las pruebas. Auditar añade un control independiente del tiempo de producción. El primer arranque puede dominar un clip corto. Cada prueba escribe el MKV y un informe JSON.

| Opción CLI | Uso |
| --- | --- |
| --regional-cpu --pixeles | Perfil del barrido regional en modo cpu |
| --cotas-cpu | Integral y cotas en CPU en modo cpu |
| --cotas | Buscador híbrido en modo vulkan o comparar |
| --verificar-cotas | Recalcula las cotas Vulkan en CPU y repite cada búsqueda sin descarte |
| --pixeles | Añade contadores al modo regional o de cotas |

## Implementación

- v10.2 cuenta las comparaciones de píxeles en las cuatro posiciones AVX2 del barrido rectangular regional, incluidas las sondas y las posiciones duplicadas de la última tanda. Cuenta las filas muestreadas hasta la salida real. No cubre otras funciones SAD de VVenC. full supone que todas esas llamadas terminan sus filas. pairs mide las comparaciones ejecutadas. Los contadores se desactivan en las mediciones de tiempo.
- v10.3 divide el bloque en cuatro cuadrantes disjuntos. Para cada uno, el valor absoluto de la diferencia de sumas es como máximo la suma de diferencias absolutas. Se suman las cuatro cotas antes de aplicar el escalado de SAD. Los prefijos verticales separan las fases del submuestreo.
- v10.4 reutiliza un búfer Vulkan persistente y mapeado. En la RTX se confirmó memoria local del dispositivo. Se construye la integral de cada ventana reconstruida por filas y columnas con barreras entre etapas. Cada ventana nueva reemplaza la anterior. Todavía se copian regiones solapadas.
- v10.5 evalúa todos los candidatos de una cuadrícula en paralelo con grupos de 64 invocaciones. El motor de cotas tiene su propio contexto. Una entrega incluye tres despachos. El hilo que envía espera el resultado. Si está ocupado los demás continúan con SIMD.
- v11.0 combina la cota de distorsión con el precio exacto del vector en CPU. Se omite un grupo completo si ninguna posición puede ganar. El empate con el límite especulativo sigue siendo admisible y el orden de recorrido conserva el primer mínimo. Se usa el barrido original para ventanas no aptas, entre ellas bloques menores de 32×16 o cuadrículas de menos de 512 candidatos. Ante un fallo del motor de cotas se registra failed y se continúa en SIMD. La auditoría exige cálculos de GPU válidos.

## Resultados en la RTX 5070 Laptop

Ocho hilos, QP 30, sin perfil general. Una medición por condición en segundos de pared del codificador, sin empaquetado final. Las filas auditadas del CSV se excluyen de estos tiempos.

| Escena | Cuadros | SIMD | Regional | Cotas CPU | Híbrido |
| --- | ---: | ---: | ---: | ---: | ---: |
| Thunderbolts 1080p desde 1800 s | 24 | 1,512 | 1,437 | 1,714 | 4,375 |
| Shang-Chi 4K desde 1920 s | 24 | 5,248 | 5,009 | 6,015 | 5,576 |
| Fantastic Four 4K desde 2400 s | 24 | 5,549 | 5,453 | 6,034 | 5,798 |
| Thunderbolts 1080p desde 1800 s | 96 | 3,963 | 3,893 | 4,803 | 4,215 |

Se verificaron 51.833.531 cotas en tres pasadas auditadas de 24 cuadros. Las comparaciones SAD bajaron de 159.207.194.624 a 130.373.740.544 con los mismos predictores. El ahorro agregado del 18,11 % mide exclusivamente el barrido instrumentado. El reparto de trabajo por hilo y la cantidad de cuadrículas que acepta la GPU varían de una pasada a otra. Los hashes coincidieron en cada escena y en la muestra sintética de 48 cuadros con cuatro hilos.

En 96 cuadros se entregaron 14.005 cuadrículas y se escribieron 1,63 GB en el búfer de entrada. La siguiente prueba debería reutilizar regiones reconstruidas con identidad y vigencia comprobadas y agrupar varias cuadrículas por entrega. Falta medir secuencias sostenidas. En el CSV init_field_ms corresponde al motor de predicción regional, no incluye la inicialización del motor de cotas. Los ceros de píxeles fuera de auditoría indican contadores apagados.
