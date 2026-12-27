# VulkanVVC Studio 12.0.0 · Búsqueda persistente

Elige Comparar persistente o Vulkan persistente en Studio. CPU regional sigue siendo la opción más rápida en las pruebas de esta versión. Los modos de cotas de la v11 permanecen disponibles.

## Qué cambió

En 96 fotogramas de Thunderbolts hubo 68 envíos de preanálisis frente a 14.005 envíos de cotas de la v11, una reducción del 99,51 %. El algoritmo cambió. La v11 calculaba límites para ventanas solicitadas por VVenC. La v12 adelanta búsquedas auxiliares sobre una cuadrícula regular y entrega una predicción al buscador exacto. Las demás decisiones siguen en CPU. Los 68 envíos cubren 546.720 bloques de 16×16. La v12 no ejecuta en paralelo el motor de cotas ni el campo de la v10.

- v11.1 reutiliza la imagen integral de la referencia. El shader usa aritmética modular de 32 bits y recupera sumas acotadas de 8×8 por diferencias.
- v11.2 mantiene dos planos completos de luminancia reconstruida y sus integrales en un búfer Vulkan mapeado de 128 MiB. Se verificó memoria local en la RTX 5070 Laptop. La caché se reinicia entre pasadas y reemplaza la entrada usada menos recientemente.
- v11.3 agrupa los bloques completos de la imagen en un envío. Hubo 8.040 bloques por envío en 1080p y 32.400 en 4K. Los bordes parciales siguen en CPU. En un fallo de caché se despachan filas, columnas y búsqueda en el mismo envío.
- v11.4 un hilo dedicado procesa una cola de hasta tres trabajos. Los hilos del codificador copian los planos necesarios al admitir la tarea. Nunca esperan la respuesta GPU para decidir una búsqueda. Al acabar se espera el cierre de la cola. El modo de auditoría también espera al controlador antes de codificar.
- v11.5 cada grupo de 64 hilos compara hasta 64 desplazamientos de paso 5, desde −20 hasta +15 por eje. Descarta posiciones cuya cota por cuadrantes supera el SAD central y evalúa SAD para el resto. Conserva el primer mínimo. El contador pruned excluye posiciones exteriores.
- v12.0 reutiliza dispositivo, pipeline y memoria entre rondas del proceso. El primer acceso elegible a una referencia reconstruida por imagen solicita el mapa. Si el mapa o la referencia no coinciden, VVenC continúa con SIMD. Si coinciden, comprueba cuatro posiciones de la rejilla real antes de aplicar un límite. No se reutiliza el coste auxiliar como coste final.

## Medición

| Clip | Cuadros | CPU SIMD | CPU regional | Vulkan v12 |
| --- | ---: | ---: | ---: | ---: |
| Thunderbolts 1080p | 96 | 4,046 s | 3,879 s | 4,044 s |
| Thunderbolts 1080p | 288 | 9,533 s | 9,100 s | 9,444 s |
| Shang-Chi 4K | 48 | 9,499 s | 8,851 s | 9,206 s |

Ocho hilos, QP 30, sin perfil ni auditoría. Se usaron los segundos 1800 y 1920 respectivamente. Son tiempos de pared del codificador, incluyendo arranque y cierre de cola. La fila de 96 usa las medianas de tres rondas alternadas por motor (final) y dos controles regionales (regA y regB). Las demás filas son pasadas individuales. No demuestran ventaja sostenida. Una medición previa de 96 cuadros con inicialización lenta de 2,996 s tardó 6,396 s en total (probeB). La serie exploratoria paired y las auditorías de películas precedieron al ajuste de telemetría y espera inicial exclusiva de auditoría.

En las tres rondas finales se reutilizaron entre 21 y 23 integrales por ronda, con 50.554 a 50.744 predicciones consumidas. Solo 1.095 a 1.109 mejoraron el límite. En 288 fotogramas, 204.608 consultas correspondían a otra referencia o al borde y 5.288 no tenían mapa listo. La siguiente optimización a probar es elegir la referencia por demanda y medir el coste de las sondas.

## Verificación

Los flujos VVC coincidieron por SHA-256 dentro de cada escena y duración, incluido el control de la v11 de 96 cuadros. En las auditorías de 24 fotogramas de Thunderbolts, Shang-Chi y Fantastic Four (segundo 2400), la CPU recalculó exhaustivamente los candidatos válidos de 42.391 bloques muestreados. Las 119.194 búsquedas que usaron una predicción se repitieron sin ella. No se detectaron discrepancias. La auditoría incluye las esquinas inicial y final y una muestra rotativa de uno de cada 31 bloques. La prueba sintética adicional usa 48 cuadros. El CSV separa auditorías, controles y tiempos de producción.

## Repetición

Desde Studio, usa un directorio de salida nuevo. El script guarda informes y verifica hashes. Las pasadas sin predicciones a tiempo se identifican y el banco exige uso efectivo en al menos una ronda.

```powershell
.\persistente.ps1 -Entrada .\clip.mkv -Directorio .\serie12 -Inicio 1800 -Segundos 4 -Rondas 3 -Auditar -IncluirV11
```

En la CLI se admiten --persistente y --verificar-persistente con --modo comparar o vulkan. En el JSON, persistent.submissions cuenta envíos, built y reused distinguen construcción y reutilización, used mide las consultas atendidas y checked los bloques contrastados. gpu.init_ms incluye la creación del motor. La primera ronda puede perder todas las predicciones si la inicialización supera el tiempo de un clip corto.
