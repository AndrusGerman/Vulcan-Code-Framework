# VulkanVVC Studio 17.2.0-rc1

Balance 17 conserva el flujo de vídeo de 17.1 en las dos escenas medidas. La comparación con la CPU regional incluye los cambios de decisiones del codificador introducidos en Balance. La diferencia con 17.1 mide esta iteración.

## Velocidad en 60 segundos de vídeo

Cada escena contiene 1.439 fotogramas. Las cifras en FPS descuentan una vez el tiempo de preparación de cada ejecución. Incluyen la lectura, el vaciado del codificador y la escritura del flujo VVC. El empaquetado MKV se mide aparte. Las referencias de CPU SIMD regional y Balance 17.1 proceden del banco anterior con los mismos cortes y parámetros. Hay una pasada por motor y escena. Las diferencias pequeñas pueden deberse a variaciones de carga y temperatura.

| Escena | CPU SIMD | 17.1 | 17.2 | Frente a 17.1 | Frente a CPU |
| --- | --- | --- | --- | --- | --- |
| 1080p N2 | 37,92 | 51,53 | 52,15 | +1,21 % | +37,53 % |
| 4K N3 | 6,35 | 9,86 | 9,90 | +0,48 % | +55,99 % |

| Escena | FPS con inicio | Inicio en s | Conversión sin inicio en s | Vídeo en MB | Tamaño frente a CPU |
| --- | --- | --- | --- | --- | --- |
| 1080p N2 | 51,59 | 0,304 | 27,59 | 2,28 | -3,45 % |
| 4K N3 | 9,88 | 0,291 | 145,29 | 10,44 | -1,24 % |

## Comprobación de calidad

Los SHA-256 del vídeo VVC coinciden con Balance 17.0 y 17.1. Por eso se reutilizan los resultados VMAF anteriores. Los archivos MKV pueden diferir en metadatos. El HDR de 4K se midió sin conversión de tono y su puntuación es orientativa. Estas pruebas no cubren una película entera.

| Escena | VMAF CPU | VMAF Balance | Diferencia |
| --- | --- | --- | --- |
| 1080p N2 | 94,361 | 93,743 | −0,618 |
| 4K N3 | 92,724 | 91,903 | −0,821 |

## Pruebas cortas

Dos ejecuciones por versión sin instrumentación. La variación se calcula con los fotogramas totales divididos por el tiempo acumulado sin inicio. Los cortes fueron de 20 s en 1080p y 10 s en 4K. Las cuatro salidas de cada escena coincidieron bit a bit.

| Escena | 17.1 A | 17.1 B | 17.2 A | 17.2 B | Variación |
| --- | --- | --- | --- | --- | --- |
| 1080p N2 | 52,36 | 50,53 | 51,65 | 51,00 | -0,21 % |
| 4K N3 | 10,42 | 10,19 | 10,49 | 10,28 | +0,78 % |

## Tiempo por función

Milisegundos acumulados de los hilos en 17.1 y 17.2. Una pasada instrumentada por versión en los cortes cortos, con el perfil de 17.1 guardado en el banco anterior. Los tiempos de hilos pueden solaparse. DMVR incluye todas sus etapas y MCTF solo la búsqueda subpíxel.

| Escena | DMVR | MCTF subpíxel | Transformadas |
| --- | --- | --- | --- |
| 1080p N2 | 5822 → 5799 (-0,39 %) | 2776 → 2866 (+3,25 %) | 3066 → 3085 (+0,62 %) |
| 4K N3 | 14670 → 14551 (-0,81 %) | 6372 → 6241 (-2,06 %) | 7212 → 7223 (+0,14 %) |

## Trabajo ejecutado

Contadores combinados de las rutas de Balance para cada escena de 60 s. Las cuadrículas interiores permiten aplicar el ajuste fraccionario, que a veces da cero. En MCTF, cero indica las búsquedas que ya tenían error nulo. Las columnas son grupos filtrados por SIMD. Las inversas DC son bloques DCT-II reconstruidos mediante un valor constante.

| Escena | Cuadrículas | Interiores | MCTF cero | Columnas | Inversas DC |
| --- | --- | --- | --- | --- | --- |
| 1080p N2 | 7632529 | 4193410 | 5518441 | 38230746 | 1474039 |
| 4K N3 | 58964279 | 33216469 | 5625937 | 157739738 | 7266861 |

DMVR calcula el desplazamiento de 1/16 de píxel en el mismo shader que selecciona el mínimo de 5×5. En modo normal devuelve 16 bytes por cuadrícula frente a 104 en 17.1. La auditoría devuelve además los costes de todos los candidatos. El camino de CPU conserva la prioridad del centro y el primer mínimo en orden de lectura.

MCTF comparte una ventana de referencia entre los candidatos cuando el margen lo permite. Conserva la copia por candidato en los bordes que requieren extensión. La ruta SIMD especializa el patrón de 3×3 y termina si el error ya es cero.

Las transformadas directas de 8×8, 16×16 y 32×32 comparten una matriz en Vulkan cuando usan la misma base en ambos ejes. La inversa simplificada de CPU se limita a DCT-II bidimensional de 10 bits sin transformada secundaria y con solo el coeficiente DC. Conserva los dos redondeos y recortes de VVenC.

## Carga de Vulkan

Prueba de tres segundos en 1080p. La cuota se aplica por conversión a cada una de las cinco rutas medidas, DMVR, MCTF y tres tamaños de transformada. El resto de estos bloques se resuelve en CPU. Otros trabajos Vulkan de Balance, como los mapas por fotograma, quedan fuera de estos contadores. La auditoría repite cálculos en CPU.

| Modo | Trabajos GPU | Envíos | Valores verificados | FPS sin inicio |
| --- | --- | --- | --- | --- |
| Balance | 40 | 34 | 0 | 36,34 |
| Cuota 2048 | 10240 | 5032 | 0 | 32,39 |
| Auditoría 2048 | 10240 | 5395 | 2826240 | 31,71 |

Los tres flujos coinciden. El cambio de 8 a 2.048 trabajos por ruta en esa muestra supuso -10,87 % de rendimiento. La cuota ordinaria se mantiene en ocho. Con la cuota ampliada se registraron 5.032 envíos para 10.240 trabajos. Antes de aumentar la cuota conviene agrupar más bloques independientes por envío. Esta prueba incluye el vaciado de un corte corto y no permite extrapolar ese porcentaje a una película entera. Los bytes evitados en el archivo CSV son estimaciones del contenido de entrada antes del alineamiento, sin incluir encabezados externos ni tráfico de otros motores.

## Reproducción

Se usaron una RTX 5070 Laptop, ocho hilos, libdav1d, VVenC faster y QP 30. Thunderbolts empieza en el segundo 1800 y Shang-Chi en el 1920. En Studio se selecciona Balance N2 para 1080p y N3 para 4K. El modo inicial de la interfaz sigue siendo CPU.

En PowerShell 7, ejecutar desde el directorio portátil con un vídeo propio y directorios de salida nuevos.

`./validar172.ps1 -Entrada clip.mkv -Directorio prueba -Segundos 3 -Cuota 2048`

`./comparar171.ps1 -Anterior ../anterior/vulkanvvc.exe -Entrada clip.mkv -Directorio comparacion -Segundos 60 -Rondas 2 -Perfilar`

Rendimiento172.csv contiene los tiempos y las huellas de los flujos. Validacion172.csv desglosa la prueba de cuota por filtro. La prueba de cuota se hizo tras permitir esos parámetros en la línea de comandos. Ese último cambio solo afectó a la validación de argumentos. Las pruebas largas usaron la misma biblioteca y los mismos shaders con los parámetros predeterminados de Balance. Los identificadores base y old pertenecen a 17.1. Los identificadores newB y backB pertenecen a 17.2. Las filas diag son las pasadas con perfil. La referencia CPU regional corresponde al ejecutable 16.0.0-rc3.
