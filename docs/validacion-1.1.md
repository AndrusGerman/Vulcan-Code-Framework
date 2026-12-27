# Validación de 1.1.0-rc1

Se procesaron dos veces los mismos 1.439 fotogramas de Shang-Chi desde el segundo 1920, y una vez por cada control. La velocidad sostenida de 1.1 fue de 12,01 y 12,05 fps. La media ponderada por tiempo fue de 12,03 fps. Frente a CPU SIMD dio +100,50 % y frente a VKCF 0.2 dio -0,46 %. Se alcanzó la referencia relativa del +98,70 %.

En la sesión anterior VKCF 0.2 alcanzó 15,30 fps y CPU 7,70 fps. La nueva 1.1 quedó a -21,39 % de aquella velocidad absoluta. Ambos controles también rindieron menos al repetirlos. Durante el control de CPU el equipo usaba Silent y estaba conectado. No se modificó el plan energético. Los datos no permiten aislar la causa de la variación.

VMAF 4K de 92,036665 y 92,036665. Promedio de 92,0367 frente a 92,7237 en CPU (-0,6870 puntos). La variación media del tamaño de la pista fue -3,17 % frente a CPU. El modo rotativo produjo pistas con hashes distintos en las dos rondas. La puntuación de CPU proviene de la pista histórica con SHA-256 idéntico. Para cada hash nuevo se midió libvmaf sobre los 1.439 fotogramas.

Pasaron las seis pruebas de CTest. El cliente consumió 72 fotogramas CPU y 72 RD30 en sesiones simultáneas. Se validaron todas las muestras de ocho imágenes NV12 y P010. El paquete portátil se extrajo y verificó contra su manifiesto de 41 archivos. Se decodificaron 24 fotogramas AV2 de la consola y 24 de FFmpeg con AVM. Se comprobó la salida VVC de FFmpeg y Studio. Las capas core, sync y gpu informaron cero errores en los patrones VVC de 96 cuadros. El validador ajustó dos opciones del dispositivo y el cargador avisó de un manifiesto externo de Epic ausente.

La importación directa procesó 96 de 96 fotogramas 4K. El SHA-256 coincidió con el de la transferencia convencional de Vulkan Video.

Windows x64, RTX 5070 Laptop, 3840 × 2160, diez bits, VVenC, ocho hilos, cuatro fotogramas en paralelo, QP 30, faster, flujo continuo y un segmento. Orden de prueba 1.1, CPU SIMD original, 0.2 y 1.1. Los FPS sostenidos excluyen arranque, montaje y verificación. La columna con arranque incluye la inicialización del codificador. El perfil híbrido combina GPU y decisiones de CPU. El resultado corresponde a esta escena y a la ruta de archivos, sin activar --vk-direct.
