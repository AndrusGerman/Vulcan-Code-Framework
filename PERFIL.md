# Primera medición del conversor nativo

Se midió un tramo de 96 fotogramas de Shang-Chi a partir del segundo 1920. El equipo usa una RTX 5070 Laptop y un Ryzen 9 8940HX. Las cuatro pasadas usaron NVDEC, 3840 × 2160, 10 bits, 16 hilos, preset faster y QP base 30. Solo varió la búsqueda gruesa del filtro temporal de VVenC.

| Pasada | Búsqueda gruesa | Tiempo real | Búsqueda TZ | Refinamiento DMVR |
|---|---|---:|---:|---:|
| 1 | CPU | 25,77 s | 25,04 % | 8,57 % |
| 2 | Vulkan | 27,61 s | 26,23 % | 7,85 % |
| 3 | Vulkan | 25,56 s | 26,58 % | 7,95 % |
| 4 | CPU | 26,05 s | 26,37 % | 7,97 % |

Los cuatro flujos H.266 coincidieron byte por byte. La CPU promedió 25,91 s y el modo híbrido 26,58 s. La diferencia observada es pequeña y la muestra corta. Los porcentajes de las etapas miden tiempo exclusivo acumulado entre hilos. Pueden incluir esperas.

El shader actual procesó 4590 bloques en 14 despachos por pasada. Los tiempos del dispositivo sumaron aproximadamente 0,35 ms. El envío y la espera en el anfitrión ocuparon 18,38 y 23,25 ms, incluido el trabajo del dispositivo. En la primera pasada con Vulkan se invirtieron otros 222 ms en crear los recursos. Estas cifras no explican por sí solas toda la variabilidad del tiempo real.

## Próximo experimento

1. Medir los candidatos SAD de la búsqueda TZ en grupos de varias unidades de codificación independientes. Se registraron 139 023 601 llamadas de cuatro posiciones y 8 430 088 individuales por pasada. La búsqueda adapta los candidatos al resultado anterior. Conviene conservar esa decisión y el desempate en CPU mientras se prueba la evaluación por lotes en GPU.
2. Instrumentar los bytes de transferencia, el tamaño de los lotes y la espera de cada ronda. Comparar contra la función SIMD de cuatro posiciones con referencias ya residentes en la GPU. Un despacho por llamada tendría un coste excesivo.
3. Si las dependencias impiden agrupar suficiente trabajo, medir el refinamiento DMVR y las estadísticas del filtro SAO por separado. Comprobar las fronteras entre bloques antes de paralelizar.
4. Validar con varios fragmentos y alternar los modos con y sin instrumentación. Mantener el QP y el orden de los candidatos para comparar el flujo exacto. Medir la ganancia total antes de activar el nuevo cálculo por defecto.

