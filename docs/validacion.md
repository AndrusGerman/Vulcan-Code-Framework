# Control de migración · 0.2.0-rc1

Referencia original c7c1fb1. Windows x64, RTX 5070 Laptop GPU, VVenC, QP 30, faster, ocho hilos, cuatro fotogramas paralelos, un segmento, flujo a 10 bits, sin perfilador. Se compara el perfil completo RD30 con la ruta CPU SIMD. Incluye las heurísticas y optimizaciones híbridas de v30.

## 4K

Dos pasadas de 60 segundos por motor, mismo fragmento desde 1920 s de Shang-Chi, 1.439 fotogramas por pasada. Velocidad agregada por fotogramas / tiempo. La columna con arranque emplea fps del informe. El montaje y la verificación final de Matroska quedan fuera.

| Motor | Ronda 1 | Ronda 2 | FPS sostenidos | Con arranque |
| --- | ---: | ---: | ---: | ---: |
| CPU SIMD | 7,66 | 7,74 | 7,70 | 7,70 |
| VulkanVVC v30 | 15,29 | 15,09 | 15,19 | 14,89 |
| VKCF · RD30 | 15,27 | 15,34 | 15,30 | 15,11 |

VKCF supera CPU en +98,70 % y v30 en +0,77 %. El criterio del +92,56 % se cumple en esta escena. Con arranque se obtiene +96,31 % respecto a SIMD. En la primera ronda se usó CPU del binario original y en la segunda el de VKCF. Sus pistas CPU coinciden por SHA-256.

La primera pista modular es idéntica a la de referencia v30 del banco histórico. Se reutilizan VMAF 4K de esa pista y de CPU por coincidencia de hash. La segunda pista cambió en dos paquetes y se midió de nuevo. El VMAF por fotograma coincidió con la referencia v30 en los 1.439 casos. VKCF obtuvo 92,036665 en ambas rondas frente a 92,72368 en CPU. Vídeo de 10.240.348 bytes en ambas rondas, -3,17 % frente a CPU. La prioridad rotativa de v30 tampoco reprodujo siempre el mismo hash. La ruta RD29 reproduce el SHA-256 de su referencia completa de un minuto.

## 1080p

Mismo fragmento de Thunderbolts desde 1800 s, dos rondas de 60 segundos por motor. V30 dio 72,40 y VKCF 71,72 fps sostenidos (-0,94 %). Las cuatro pistas coinciden por SHA-256. Los resultados sólo describen estas escenas y este equipo.

## Pruebas y experimento

- CTest, cliente externo C++, cliente C con tres conversiones consecutivas, ffprobe, rutas Unicode, modo AV2 rechazado y Studio comprobados. Patrón sintético de 96 fotogramas.
- Capas core, sync y gpu sin errores de validación. El cargador indicó un manifiesto externo de Epic ausente. La instrumentación GPU ajustó dos opciones de dispositivo.
- Dos pasadas 4K de seis segundos en modo estricto. Las seis pistas GPU dieron el mismo SHA-256. VKCF alcanzó 13,45 fps frente a 7,92 CPU (+69,82 %). Reiniciar el grupo de comandos obtuvo 13,38 fps (-0,54 %). Se mantiene desactivado. La prueba adicional con sincronización comprobó 60 reinicios sin errores.
- Para repetir la comparación y revisar la procedencia de las técnicas, ver el [manual](../README.md) y el [análisis](arquitectura.md).
