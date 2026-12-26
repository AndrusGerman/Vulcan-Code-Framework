# VulkanVVC Studio 1.0.1 · Prueba local de H.266

Ryzen 9 8940HX y GeForce RTX 5070 Laptop. Dos cortes de Shang-Chi en AV1 HDR10, 3840 × 2160 a 24 fps. Cada pasada convierte 48 fotogramas a VVC Main 10 con QP 30, preset faster, raster SIMD y lectura en paralelo. La tabla muestra la mediana en segundos de dos pasadas en orden inverso, excluyendo la unión de pistas y la verificación final. Menos es mejor.

| Inicio | Hilos | CPU integral | CPU + NVDEC | Híbrido clásico + NVDEC | Híbrido adaptativo + NVDEC |
|---|---:|---:|---:|---:|---:|
| 32 min | 8 | 7,184 | 7,303 | 7,085 | 6,889 |
| 60 min, primera prueba | 8 | 6,677 | 6,636 | 5,539 | 5,309 |
| 60 min, repetición | 8 | 5,711 | 5,771 | 5,549 | 5,326 |
| 60 min | 16 | 6,609 | 8,568 | 6,693 | 7,448 |

Los cuatro bancos produjeron flujos H.266 idénticos entre las ocho pasadas de cada banco. A 16 hilos la CPU integral ganó en esa ejecución. Mantendría ocho hilos como punto de partida por la variación entre mediciones.

La CPU integral hace también la decodificación. NVDEC lee AV1. El híbrido usa Vulkan Compute para parte del filtrado temporal y otras operaciones elegidas por coste. VVenC sigue codificando en CPU. NVENC no codifica el H.266.

En el minuto 60 la primera prueba de CPU osciló entre 5,73 y 7,63 s. La repetición da una estimación más conservadora. Las mejores pasadas con NVDEC a ocho hilos quedaron a menos de 0,03 s entre CPU e híbrido en ambos cortes. El orden inverso reduce el sesgo, pero las dos pasadas adaptativas quedan juntas. No se controlaron temperatura, potencia ni frecuencias. No extrapolar a una película completa.

El control clásico conserva el sondeo original dentro de la versión nueva. El adaptativo usa contadores por hilo y reduce los sondeos cuando la GPU cuesta más. En el minuto 32 los trabajos de filtros pasaron de 371 a 204 sumando ambas rondas. La auditoría aparte del minuto 60 verificó 5.898.240 valores de interpolación sin diferencias. La nueva gestión del búfer permite superar 1 MiB para filas sin referencias residentes e invalida la caché si se reutiliza su espacio.

## Repetir desde la carpeta del ejecutable

```powershell
.\vulkanvvc.exe entrada.mkv prueba.mkv --modo banco --inicio 3600 --segundos 2 --hilos 8 --qp 30 --repetir 2 --sin-perfil
```

Cambia la ruta de entrada y usa destinos nuevos. Para estudiar el rendimiento sostenido conviene alternar cortes largos con el mismo decodificador, registrar frecuencias y perfilar las etapas internas de VVenC con y sin instrumentación. En estos cortes la llamada al codificador ocupó cerca de nueve décimas del tiempo híbrido a ocho hilos. Las etapas que se ejecutan simultáneamente no se deben sumar.
