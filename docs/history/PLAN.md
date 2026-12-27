# VulkanVVC · Plan de implementación

Objetivo para 1.0. Convertir a H.266 de forma reproducible, proteger los archivos de origen y elegir CPU cuando la GPU no aporte una mejora medible. Las versiones 0.x son experimentales.

| Versión | Trabajo | Prueba para aceptar la etapa |
|---|---|---|
| 0.4 | Cachear regiones de luminancia reconstruida en memoria persistente. Reducir SAD y coste de vector en Vulkan con desempate por orden de búsqueda. | Verificar reutilización, comparar todos los costes y el ganador frente a SIMD. Leer 8 bytes por barrido en ejecución normal. |
| 0.5 | Separar preparación, envío y espera con dos lotes en vuelo, buffers independientes y fences. Mantener la ruta de un lote para comparar. | Medir concurrencia real, repetir con un hilo y varios, comprobar ausencia de bloqueos y vídeo idéntico. |
| 0.6 | Buscar primero en una cuadrícula gruesa, usar el ganador como cota y refinar el resto conservando el óptimo. | Contar descartes, verificar el ganador con búsqueda exhaustiva, comprobar el flujo completo y medir tiempo total. |
| 0.7 | Instrumentar interpolación fraccionaria y DMVR por separado. Implementar filtros con redondeo exacto, halos y bordes en GLSL. | Comparar muestras de 10 bits y bloques extremos con SIMD. Activar solo donde mejore el tiempo. |
| 0.8 | Probar DCT/DST enteras por tamaño y filtros SAO/ALF por mosaicos. Separar pruebas de cada kernel y dependencias entre filas. | Identidad de coeficientes y reconstrucción, control de desbordamientos y consumo de VRAM. |
| 0.9 | Ajustar umbral de despacho y tamaño de lote por GPU. Comparar CPU, GPU y selección automática. | Tres o más repeticiones alternando orden en escenas estáticas, acción y grano, 1080p y 4K. Comparar mediana, dispersión, memoria, bitrate y calidad. |
| 1.0 | Congelar CLI y esquema de informes. Empaquetar dependencias, licencias y procedimiento de restauración. Probar fallos, cancelación y clips largos autorizados. | Construcción limpia, decodificación independiente completa, sincronía, metadatos HDR y pistas. Sin sobrescrituras. Mantener CPU por defecto si no hay ventaja demostrada. |

## Protocolo

Usar el mismo tramo, QP, preset, decodificador e hilos. Separar medición sin auditoría de la validación exhaustiva. Los tiempos de los hilos y los de GPU se solapan. Decidir con el tiempo de pared. Si cambia el flujo en una ruta exacta, bloquear la publicación y conservar el último punto estable. Cualquier heurística con pérdida requiere un modo separado y curvas de calidad frente a bitrate.

Las referencias válidas para búsqueda son las reconstruidas por VVenC, que pueden cambiar mientras se codifica. No reutilizar una dirección de memoria sin verificar el contenido o la generación. Para futuras pruebas de pirámides filtradas, comprobar primero la ganancia de una jerarquía exacta de posiciones.

## Corte de validación de v0.6.0

En la RTX 5070 Laptop, sobre 96 fotogramas de Shang-Chi 4K HDR desde el segundo 1920 con NVDEC, umbral 1024 y sin límite de barridos, el modo de dos lotes con jerarquía produjo el mismo flujo que la CPU. Tiempo de pared de 29,71 s frente a 27,73 s en CPU, un 7,1 % adicional. Una sola pasada por ruta. La auditoría separada de 24 fotogramas verificó 4.096 ganadores contra 5.331.003 candidatos sin diferencias.

| Indicador | v0.3 | v0.6 |
|---|---:|---:|
| Candidatos considerados | 326.314.052 | 326.314.052 |
| Descartes por cota | 0 | 40.742.373 |
| Bytes de entrada contabilizados | 25.167.639.912 | 24.316.951.538 |
| Bytes de resultados leídos por CPU | 1.305.256.208 | 2.604.960 |
| Lotes enviados | 35.621 | 69.901 |

Estos volúmenes son contadores del programa, no mediciones del bus PCIe. Cada lote de la nueva ruta usa tres despachos de cómputo con jerarquía, dos sin ella. Solo el 5,1 % de las filas solicitadas se reutilizó en este corte. Antes de ampliar los shaders en 0.7, comparar uno y dos lotes con y sin jerarquía, medir el coste de verificar filas y probar mosaicos identificados por la generación de la referencia reconstruida. Mantener esta ruta opcional.
