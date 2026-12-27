# VulkanVVC Studio 5.0.0 · Rendimiento en 4K

Shang-Chi, AV1 HDR10 a 24 fps, Ryzen 9 8940HX y RTX 5070 Laptop. Decodificación por CPU con libdav1d, VVenC faster Main10, QP 30, ocho hilos. Tiempo en segundos, menor es mejor.

| Inicio | Fotogramas | Pasadas por ruta | CPU original | CPU SIMD | Vulkan 5.0 |
|---|---:|---:|---:|---:|---:|
| 32 min | 48 | 3 | 7,058 | 7,022 | 7,129 |
| 60 min | 48 | 3 | 5,686 | 5,642 | 5,681 |
| 32 min | 144 | 1 | 17,648 | 17,465 | 17,768 |

Medianas con orden rotativo ABC, BCA, CAB en las pruebas cortas. Una observación por ruta en la larga. En las 21 conversiones el SHA-256 del flujo H.266 coincidió dentro de cada corte. La comparación excluye diferencias del contenedor MKV.

A. CPU original usa el ejecutable actual con entrada secuencial, barrido de referencia y SIMD nativo de VVenC. No se midió un binario externo ni una CPU escalar.

B. CPU SIMD añade el barrido SIMD propio y solapa la entrada con la codificación. El ahorro observado de 0,51 a 1,04 % incluye ambos cambios.

C. Vulkan 5.0 conserva B y delega franjas de la búsqueda de movimiento del filtro temporal MCTF a Vulkan según ocupación y latencia. La CPU sigue codificando. Los tiempos superaron a B entre 0,69 y 1,74 %. Se recomienda B para estos ajustes. Las diferencias son pequeñas y sensibles al calentamiento, arranque y carga. Falta medir el régimen sostenido con cortes largos.

## Auditoría independiente

La GPU conserva cada ventana durante tres refinamientos, agrupa hasta 32 bloques (768 candidatos por envío), empaqueta tres muestras de 10 bits por palabra y normalmente devuelve solo ganadores. En auditoría devuelve también costes para cotejar con CPU.

| Temporales | Bloques | Candidatos | Errores | Bytes subidos | Bytes estimados con formato previo | Tiempo de envíos (ms) |
|---|---:|---:|---:|---:|---:|---:|
| 32 bits | 1984 | 47616 | 0 | 1874176 | 38211840 | 8,837 |
| 16 bits | 1952 | 46848 | 0 | 1844096 | 37595520 | 8,834 |

El 95,1 % de ahorro se refiere exclusivamente a la subida de datos de esta etapa frente al empaquetado previo para el mismo trabajo. El reparto adaptativo varió entre ejecuciones. No se demostró ventaja de 16 bits. Se mantienen acumuladores de 32 bits en ambas variantes y temporales de 32 por defecto.

## Repetir desde la carpeta del ejecutable

Usar un destino libre en cada prueba. Para el segundo corte cambiar el inicio a 3600. Para 144 fotogramas usar 6 segundos y una repetición. Para la segunda auditoría añadir --i16.

```powershell
.\vulkanvvc.exe entrada.mkv prueba.mkv --inicio 1920 --segundos 2 --qp 30 --sin-perfil --hilos 8 --flujo --raster-simd --modo trio --repetir 3
.\vulkanvvc.exe entrada.mkv auditoria.mkv --inicio 1920 --segundos 2 --qp 30 --sin-perfil --hilos 8 --flujo --raster-simd --modo comparar --franjas 64 --auditar-filtros
```

El modo trio selecciona entrada y barrido por ruta. En Studio, Original / SIMD / GPU ejecuta tres rondas de cuatro segundos con el decodificador elegido. Seleccionar CPU para mantener la misma decodificación de este informe.
