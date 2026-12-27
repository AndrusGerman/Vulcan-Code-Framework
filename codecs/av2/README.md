# AV2 · ranura reservada

El registro de `core/registry.cpp` publica `av2` sin función de entrada. `vkcf_has_codec("av2")` devuelve cero y ambas rutas de ejecución devuelven `VKCF_UNSUPPORTED` antes de abrir archivos. Esta versión no enlaza SVT-AV2.

## Contrato para incorporar un segundo motor

1. Crear un adaptador propio en este directorio. Debe aceptar entradas UTF-8, exponer las capacidades realmente disponibles y definir sus contenedores, profundidad de bits y política de calidad.
2. Separar la traducción de `vkcf_job_v1` a opciones del backend actual antes de registrar un segundo motor. QP, RD30 y la política de fotogramas de VVenC son específicos de VVC. Versionar cualquier nuevo campo sin cambiar la disposición binaria de la estructura existente.
3. Enlazar sus fuentes sólo cuando estén configuradas sus dependencias. Evitar que los consumidores de la cabecera pública necesiten cabeceras de ningún códec.
4. Reutilizar la capa de dispositivo y los kernels cuyas pruebas escalares confirmen la misma semántica. Comprobar por separado referencias, precisión fraccionaria, árboles, costes, cuantización y sintaxis del nuevo estándar.
5. Exigir decodificación independiente, validación Vulkan y perfiles de calidad y velocidad por códec. Habilitar Studio al terminar esas pruebas. Mantener las regresiones VVC en la misma máquina.
