# VulkanVVC Studio 10.1.0 · Investigación regional

## Cómo repetir

Ejecuta desde la carpeta de Studio con un directorio de destino nuevo por prueba.

```powershell
.\investigar.ps1 -Entrada .\clip.mkv -Directorio .\serieA -Inicio 1800
.\investigar.ps1 -Entrada .\clip.mkv -Directorio .\serieB -Inicio 1800 -Invertir
```

Cada serie ejecuta cuatro rondas independientes, cuatro con reutilización y una comparación auditada con CPU SIMD. Invertir cambia el orden de los dos primeros grupos. Ajusta Inicio a la duración del vídeo. El script comprueba el SHA-256 de la secuencia VVC. Cada JSON guarda el desglose por ronda. El banco consume tiempo adicional y genera muestras MKV.

## Inicio de Vulkan

En Thunderbolts a 1080p, 24 fotogramas, QP 30 y ocho hilos, las rondas 2 a 4 de dos series en orden inverso promediaron 1.489,5 ms creando el motor cada vez y 1.436,7 ms con --regional --reusar-vk. Seis observaciones por condición. El tiempo de inicialización pasó de 79,3 ms a cero en las rondas reutilizadas. Los hashes coincidieron en las 16 ejecuciones. La opción conserva recursos de Vulkan hasta cerrar el proceso, reinicia las referencias y solo beneficia rondas sucesivas. El valor wall_ms mide la pasada del codificador, excluye el empaquetado final.

El arranque más lento de estas dos series duró 1.249 ms. La fase de instancia ocupó 1.192 ms y el pipeline 1,2 ms. Hubo 7.525 predicciones disponibles frente a 46.672 en la siguiente ronda. El arranque se solapa con la CPU. En otra pasada auditada (cold) se reprodujo el retardo. De 2.793,7 ms, la fase de instancia consumió 2.748,9 ms, y el pipeline 1,0 ms. Ninguna predicción llegó a tiempo. Se conserva esa pasada en Arranque101.csv y se usa la repetición con predicciones para estudiar las estrategias. La instrumentación identifica fases, sin determinar la causa dentro del controlador.

## Auditoría del buscador

Se corrigió el orden fijo de la auditoría completa anterior. --investigar compara todas las búsquedas con predicción disponible, mantiene un intervalo de ocho cuadros y rota cinco estrategias en una de cada 16 consultas por hilo. Se preservan el orden de desempate y la referencia reconstruida. Solo se usa la salida habitual de 16×16. Los tiempos de búsqueda incluyen instrumentación y excluyen generar y consultar los mapas. El modo de estudio queda fuera de las comparaciones de velocidad total.

## Resultado del experimento

Se usaron 24 fotogramas de Thunderbolts a 1080p desde el segundo 1800 (hd), Shang-Chi a 4K desde 1920 (uhd) y The Fantastic Four a 4K desde 2400 (four). Los tres clips coincidieron con CPU SIMD bit a bit. Se comprobaron 220.320 regiones y 282.979 consultas con predicción, sin discrepancias. La submuestra de 17.698 búsquedas varía ligeramente según los hilos.

| Estrategia | Mejoró el límite | Igualó el mínimo al mejorarlo | Llamadas SIMD de cuatro posiciones |
| --- | ---: | ---: | ---: |
| Sin predicción | 0 | 0 | 3.211.831 |
| Vulkan 16×16 | 180 | 83 | 3.229.529 |
| Vulkan 32×32 | 183 | 86 | 3.229.529 |
| Vector cero | 41 | 19 | 3.229.253 |
| Mejor vector previo de VVenC | 3.924 | 1.848 | 3.228.703 |
| Límite ideal gratuito | 5.823 | 5.823 | 3.209.657 |

El control ideal repite la búsqueda con el mínimo conocido, sin cobrar las cuatro sondas iniciales. Con el descarte actual por precio del vector, apenas se evitan 2.174 llamadas (0,068 %). Cada predictor real agrega una llamada por consulta. El límite teórico se refiere a llamadas completas con esta regla. Las salidas anticipadas dentro de SAD pueden ahorrar filas sin cambiar el contador. El estudio tampoco limita otras estrategias de búsqueda.

La siguiente prueba recomendada es contar filas y píxeles realmente procesados dentro de SAD y evaluar una cota inferior por sumas de subbloques antes de calcular la distorsión completa. Debe incluir el coste de preparar las sumas y preservar los empates. Mantener CPU SIMD como referencia y CPU regional como alternativa hasta repetir ensayos sostenidos.

En Predictores101.csv, age indica distancia en imágenes al mapa de movimiento. tight se exporta como tighter, exact mide igualdad de coste tras mejorar el límite, ns acumula el tiempo local y faster cuenta victorias frente a plain. Las columnas ideal_quartets e improvable aparecen en las filas plain. En Arranque101.csv, fresh y pool identifican las series iniciales y el sufijo B indica orden inverso. Las dos series de arranque se midieron antes de añadir la repetición ideal, que solo se activa en el estudio.
