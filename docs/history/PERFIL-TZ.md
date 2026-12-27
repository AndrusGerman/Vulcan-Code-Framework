# VulkanVVC 0.3.0 · Perfil de la búsqueda de movimiento

En la RTX 5070 Laptop GPU, activar TZ en Vulkan aumentó el tiempo de conversión un 25,1 %. Sigue siendo una opción experimental. Para repetir la medición se usan los dos comandos del README con el mismo corte de Shang-Chi a partir del segundo 1920.

| Variante con NVDEC y MCTF en CPU | Tiempo total | Fotogramas/s |
| --- | ---: | ---: |
| VVenC CPU | 25,67 s | 3,74 |
| VVenC con TZ en Vulkan | 32,10 s | 2,99 |

Una pasada por variante, 96 fotogramas de 3840 × 2160, VVC Main 10 PQ. Ambas dieron el mismo SHA-256 de vídeo, 483040dd995c6f76c23ae748eebc4322c3bb6948952a47dd27194ca847e6577a. Una auditoría independiente de 24 fotogramas comprobó 1.287.986 costes SAD en 1.024 cuadrículas sin diferencias.

## Dónde se pierde tiempo

Con un mínimo de 1.024 posiciones y sin límite de cuadrículas, 35.621 despachos procesaron 217.080 cuadrículas y 326.314.052 posiciones. Cada despacho reunió unas 6,1 cuadrículas de media, con un máximo de 14.

Se prepararon 25,17 GB de entradas y 1,31 GB de resultados en total. La carga acumuló 4,43 s y la lectura 0,23 s. El envío y la espera acumularon 17,07 s, incluidos 8,87 s de ejecución medidos en GPU. Estos tiempos se solapan con otros trabajos. Sumarlos sobreestimaría el tiempo real.

La siguiente prueba debería reutilizar los fotogramas de referencia en VRAM, enviar coordenadas y devolver solo el mejor candidato válido por cuadrícula. Hay que conservar el coste del vector y el orden de desempate de VVenC. Repetir la auditoría antes de comparar tiempos y alternar el orden de las pasadas para controlar el efecto térmico.
