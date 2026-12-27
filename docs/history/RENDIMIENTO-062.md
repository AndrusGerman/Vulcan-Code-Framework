# Comparación de VulkanVVC 0.6.2

Shang-Chi 4K HDR, segundo 1920, QP 30, faster, NVDEC en ambas rutas y perfil desactivado. Mediana de tres pasadas alternadas en segundos.

| Fotogramas | Hilos | CPU | Híbrido MCTF | Control |
|---|---:|---:|---:|---|
| 48 | 8 | 8,46 | 8,31 | CPU anterior |
| 96 | 16 | 24,08 | 24,70 | CPU anterior |
| 96 | 8 | 18,41 | 19,34 | CPU con flujo y raster SIMD |

Los seis flujos coinciden dentro de cada prueba. Cambiar el número de hilos puede cambiar el flujo. La ventaja de 1,8 % en la prueba corta no se generaliza. No se recomienda activar Vulkan por defecto. Las muestras de Windows del proceso con TZ Vulkan alcanzaron 47,29 % en el motor 3D. No se utilizó NVENC.
