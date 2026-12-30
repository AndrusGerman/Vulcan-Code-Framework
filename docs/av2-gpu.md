# AV2 en Vulkan · rama experimental 2.12

El ejecutable de la CLI, la DLL, la biblioteca SVT y la compilación personalizada de FFmpeg se versionan juntos. Recompila con `build.ps1` y `build-ffmpeg.ps1` antes de usar estos perfiles. Los primeros cuatro modos y los controles actuales de Studio siguen disponibles.

## Perfiles

| Opción de la CLI | Trabajo en Vulkan | Uso del resultado |
| --- | --- | --- |
| `auditar-campo` | SAD, movimiento, gradientes y tamaños de partición | Compara cada celda con una implementación escalar. SVT decide en CPU |
| `campo`, `sprint` | 64 desplazamientos por celda de 16×16 y mapa de detalle | Detienen subdivisiones opcionales si ya existe un ganador sin división |
| `arbol`, `arbol-rapido` | Árbol inicial de 64×64, 32×32 y 16×16 | Sustituyen PD0 en superbloques inter completos. La variante rápida acorta la lista de candidatos. Perfiles de investigación con riesgo de aumentar el tamaño |
| `auditar-gdf` | Clasificación, inferencia y cinco errores cuadráticos por unidad del filtro GDF | Contrasta cada resultado con la ruta de SVT y conserva la decisión de CPU |
| `gdf` | El mismo cálculo de GDF | Usa los errores de GPU en la decisión de coste de SVT. Busca paridad binaria con CPU |
| `fusion` | Campo y GDF | Combina las decisiones de Sprint con GDF en un dispositivo de la sesión |
| `ritmo`, `turbo` | Campo y GDF con selección adaptativa | Reservan más trabajo de SVT para referencias importantes y movimiento complejo. Pueden cambiar el tamaño y la calidad |
| `temporal`, `auditar-temporal` | Búsqueda y mezcla temporal de hasta cuatro referencias | La auditoría contrasta vectores y muestras con el algoritmo escalar y conserva el filtro original |
| `macro`, `macro-inter` | Una tercera etapa en el mismo envío detecta zonas uniformes de 128×128 | Amplían el mapa PD0. La variante inter omite candidatos intra opcionales en bloques de la capa superior si ya existen alternativas inter |

El modo experimental `temporal` añade al perfil Turbo un filtro temporal propio para 4:2:0 de 10 bits. En una sola entrega por imagen filtrada, el shader busca vectores en 64 posiciones por bloque de 16×16 y referencia, conserva los costes en el dispositivo y mezcla las predicciones en función de la diferencia local. Usa hasta cuatro referencias de la ventana que eligió SVT. Lee los ocho bits altos y los dos bajos de cada plano sin expandir las referencias en CPU. Los fotogramas sin referencias compatibles, con escalado o de baja latencia mantienen el filtro original. Este algoritmo modifica la señal de entrada. Su admisión para películas depende de verificar velocidad, tamaño y calidad. Las muestras de color se procesan cuando SVT activa el filtrado de croma.

El contador `tf_gpu` incluye preparación, envío, espera y lectura. Los campos `calls`, `references` y `pixels` indican fotogramas filtrados, referencias examinadas y píxeles de luma respectivamente. Las medidas de tiempo de los trabajadores de SVT también incluyen sus esperas por el bloqueo de preparación. No se suman al tiempo total.
La GPU recibe los coeficientes del modelo GDF que seleccionó SVT. Se validan la profundidad de diez bits, las unidades de 64×64 y la configuración con un solo modelo de cuantización. En las demás configuraciones SVT conserva la ruta SIMD. La CLI rechaza un perfil GDF solicitado si no se procesó ninguna unidad. La selección final del filtro, su aplicación, parte de la búsqueda de movimiento, las transformadas definitivas y la escritura del flujo siguen en CPU.

El shader de GDF procesa unidades con borde de seis píxeles y reduce errores en grupos de 16×16. Los resultados parciales caben en 32 bits sin signo para muestras de diez bits. La acumulación por región usa 64 bits en CPU. El búfer persistente admite 2.048 unidades, suficientes para un fotograma 3840×2160 con la división habitual. Una cerca protege la reutilización. El preanálisis y GDF comparten la cola y los descriptores en los modos combinados. Los costes acumulados de los hilos se solapan.

Los perfiles `vector` y `vector-rapido` contrastan en GPU el error de movimiento nulo y el de la mejor posición entera en grupos de 64×64. Las marcas de estabilidad limitan algunos refinamientos inter en la capa temporal superior. Son experimentales. Comparar siempre sus resultados con `macro` y CPU.

### Comprobación del filtro temporal

`--modo auditar-temporal` conserva el filtrado de SVT y ejecuta en paralelo lógico la versión experimental. Compara los vectores, costes y píxeles producidos por el shader con una implementación escalar del mismo algoritmo. Revisa todos los bloques en imágenes de hasta 262.144 píxeles. En imágenes mayores revisa el perímetro y un bloque de cada 61 del interior. El contador `tf_gpu.checked` incluye las comparaciones de vectores y muestras. El banco exige además que el IVF de auditoría coincida byte por byte con CPU. Esta comprobación valida la implementación del shader. La calidad del algoritmo alternativo se mide por separado con `--modo temporal`.

En entradas de una sola vista el productor de imágenes genera el campo antes de distribuir el trabajo a los hilos de análisis. Esto mantiene el orden de las referencias. En las pruebas con un clip de N imágenes se exigen N−1 pares consecutivos y una única ejecución del preanálisis por fotograma.

## Repetir las pruebas

Usa un clip de duración conocida y una carpeta de resultados nueva por ejecución. El banco alterna el orden, mantiene preset, CRF y paralelismo, registra el tiempo completo de cada proceso y mide la calidad después de las pruebas de velocidad.

```powershell
./benchmarks/av2-loop.ps1 -Source ./clip.mkv -OutputDir ./build/ciclo01 -Decoder C:/tools/avmdec.exe -Lp 0 -Crf 130 -PQ -Nvidia -Rounds 3 -Modes @('gdf','fusion','ritmo','turbo')
```

Con `-PQ` el PSNR se mide a resolución nativa. Para VMAF el banco convierte ambos vídeos a SDR 1080p con la misma curva. Este resultado es una aproximación a la calidad perceptual y no valida la reproducción HDR. El registro de NVIDIA corresponde al dispositivo 0 completo, incluidas otras aplicaciones. La velocidad se calcula con el total de fotogramas entre el total de segundos. Una mejora del 100 % requiere un cociente de al menos 2.

La CLI admite vídeo SDR o PQ BT.2020 de rango limitado. La salida IVF contiene solo vídeo. La integración de FFmpeg añade los metadatos estáticos de color a la salida PQ de SVT. Conserva el original hasta verificar el contenedor, las pistas, los metadatos y la reproducción.

## Búsqueda de movimiento sobre referencias de SVT

La versión 2.12 añade una búsqueda de píxel entero por fotograma, preparada durante la decisión de imágenes de SVT antes de repartir los segmentos de movimiento. Se utilizan las referencias originales de preanálisis que SVT ha seleccionado, hasta siete por imagen. La caché de ocho planos compara la identidad y los bytes de luma antes de reutilizar una entrada. El plano de trabajo de la imagen actual es independiente. El dispositivo y la cola se comparten con GDF.

* `auditar-me` contrasta el algoritmo Vulkan con un cálculo escalar y mantiene la selección de movimiento de SVT. El IVF debe coincidir con el de CPU. Se contrastan las 85 parejas de coste y vector por referencia en cada región completa para imágenes de hasta 262.144 píxeles. En imágenes mayores se toma una muestra regular que incluye bordes.
* `me` sustituye la búsqueda jerárquica y entera con la tabla calculada en GPU cuando la mejor referencia presenta un error absoluto medio de hasta cuatro niveles de luma de 8 bits. Los bloques de borde incompletos y las regiones de mayor error conservan la búsqueda original. SVT sigue haciendo el refinamiento fraccionario y la decisión final. El algoritmo de búsqueda es distinto al de CPU.
* `macro-me` combina esta ruta con las predicciones de Macro. La información de `open_me` incluye el coste de copiar, buscar y leer la tabla. `accepted` y `fallback` cuentan regiones de 64×64 solicitadas por los trabajadores de SVT. `regions` cuenta solo las regiones completas evaluadas en GPU. `pending` debe ser cero al cerrar la sesión.

### Árbol de partición y movimiento en un solo envío

En 2.13, `unificado` prescinde del análisis del fotograma adyacente. Un segundo despacho de cómputo en el mismo búfer de comandos lee las distorsiones por referencia tras una barrera de escritura a lectura. Estima la ganancia de dividir cada zona de 64×64, comprueba la coherencia de los vectores y propone bloques de hasta 128×128 a PD0. `unificado-rapido` admite errores mayores para fusionar regiones. En ambos perfiles, SVT conserva la decisión final y su búsqueda habitual en las capas de referencia bajas y los bordes incompletos. La referencia aquí es el plano de luma del preanálisis de SVT, previo a la reconstrucción.

El modo `auditar-me` comprueba además todas las celdas de partición de la variante conservadora sobre la tabla obtenida. `tree_checked` cuenta celdas de 16×16 y `tree_differences` las discrepancias. El patrón de muestreo del cálculo de movimiento es independiente. Ambos modos unificados deben registrar cero envíos de campo adyacente y una propuesta por fotograma con búsqueda en GPU. El total de envíos incluye GDF.

En 2.14 cada registro de la tabla de búsqueda ocupa 32 bits. El SAD máximo es 1.044.480 sobre luma de 8 bits y cabe en 20 bits. Los desplazamientos posibles están entre −19 y 15 por eje y caben en seis bits con signo. Si se amplía la distancia de búsqueda o la profundidad de luma habrá que revisar esta codificación. SVT recibe las dos componentes originales de 16 bits y el coste de 32 bits únicamente en regiones aceptadas. `open_me.table_bytes` cuenta los bytes que lee la CPU de la tabla de movimiento, sin incluir el mapa de partición, las referencias ni los filtros.

Los perfiles unificados anuncian su política de filtrado antes de que SVT elija las referencias. Inicializan los tamaños de partición a cero para que SVT calcule PD0 cuando aún no existe una propuesta. Los perfiles `me`, `unificado` y `unificado-rapido` ya no reservan los dos planos de fotogramas adyacentes. El banco de pruebas comprueba el tamaño exacto de las tablas para clips de resolución fija y registra por separado el tiempo acumulado de PD0, PD1, movimiento y filtro temporal entre hilos. Los tiempos acumulados pueden solaparse.

### Preselección de referencias y candidatos en PD1

Desde 2.15, `guiado` y `guiado-rapido` calculan en Vulkan una estimación de las predicciones horizontal, vertical y continua (DC) a partir de muestras de luma del preanálisis cada cuatro píxeles. Comparan la suma de las mejores distorsiones espaciales de 16×16 con el SAD de movimiento y la mejora que obtendrían bloques hijos independientes. La GPU entrega una máscara de referencias por región de 64×64 y dos niveles de confianza junto con las dimensiones propuestas.

SVT combina las máscaras de todas las regiones cubiertas por un bloque. Si una región carece de decisión, mantiene su búsqueda habitual. Conserva las dos primeras referencias elegibles y evita dejar a un grupo sin ninguna referencia. Omite la evaluación de candidatos intra ordinarios solo cuando ya tiene candidatos inter seleccionables. El perfil conservador restringe el descarte a la última capa temporal y mantiene el refinamiento fraccionario. El rápido también admite capas desde el índice dos y puede omitir el refinamiento en regiones casi estáticas. La salida sigue siendo experimental.

`auditar-guia` comprueba las máscaras, la confianza y los tamaños de partición de cada celda con una implementación escalar. No aplica estas decisiones. El vídeo debe coincidir con el control CPU. Los contadores de la fase de decisión son `guided_blocks` (bloques que recibieron una recomendación), `refs_pruned` (pares de bloque y referencia descartados en al menos un grupo) e `intra_skipped` (bloques con candidatos intra ordinarios que se evitaron). La preselección estima costes a partir de las imágenes originales. SVT calcula el coste final de los candidatos restantes sobre referencias reconstruidas.

### Sincronización por segmentos

En 2.16 cada segmento no vacío consulta la tabla de movimiento una sola vez. La CPU lee esa vista inmutable hasta terminar su región rectangular. El contador de bloques se actualiza bajo el mutex de SVT una vez por segmento en ambas rutas, incluida la de CPU. Cuando se han contabilizado todos los bloques, SVT libera la tabla y puede calcular el movimiento global. La ruta de filtro temporal recibe una vista nula. El contador `open_me.segments` cuenta las consultas con tabla disponible.

### Filtrado temporal a medio píxel

En 2.17, `flujo` combina la búsqueda de `macro-me` con filtrado temporal en GPU. `flujo-rapido` hace lo mismo con `guiado-rapido`. En ambos casos se usan hasta cuatro referencias. Tras la búsqueda inicial en pasos de dos píxeles, Vulkan evalúa 25 posiciones con precisión de medio píxel, sobre luma de 10 bits. El vector elegido se aplica con interpolación bilineal de medio píxel en luma y cuarto de muestra en croma 4:2:0. El peso disminuye al aumentar el error y las diferencias locales para limitar las mezclas entre regiones con movimiento distinto. El estimador es propio y puede cambiar la calidad y el tamaño respecto al filtro de SVT.

La memoria de trabajo de GDF y del filtro temporal se reutiliza bajo la misma exclusión mutua. La caché de referencias comienza después del mayor de los dos espacios. `tf_gpu.half_pel_vectors` cuenta vectores seleccionados con alguna componente fraccionaria cuando se aplica el filtro. En `auditar-flujo` el valor es cero porque no se sustituyen los píxeles de SVT. Se contrasta con C++ cada vector y muestra filtrada de las regiones auditadas, además de auditar la guía de movimiento. Para imágenes mayores de 512×512 píxeles de área se verifica el perímetro y una muestra regular del interior. Se exige coincidencia del flujo de vídeo con CPU.

### Predicciones con dos referencias

La versión 2.18 evalúa las combinaciones de dos referencias al terminar la búsqueda de píxel entero. El tercer despacho comparte el envío y la barrera de lectura con la propuesta de particiones. Cada grupo de 128 invocaciones reúne una cuadrícula de 16×16 muestras en una región de 64×64 para la fuente y cada referencia desplazada según su vector de región. Se calculan en paralelo hasta siete errores individuales y los 21 errores de las medias redondeadas de dos referencias distintas. Son costes aproximados de preanálisis. La decisión final de SVT puede usar vectores, filtros y pesos diferentes.

* `pares` aplica la selección de combinaciones en la primera lista de candidatos de PD1 sobre el perfil guiado rápido.
* `pares-rapido` filtra además referencias individuales si todas las regiones implicadas tienen un error bajo.
* `auditar-pares` calcula en C++ las mismas propuestas a partir de los planos originales y verifica las máscaras de las regiones completas e incompletas. En 4K cubre el perímetro y una muestra regular del interior. El modo mantiene las decisiones de CPU. Se exige coincidencia de los archivos IVF con el control.

La CPU combina las propuestas por unión. Un borde incompleto o una región poco fiable anula el descarte. Se conservan las primeras referencias, los candidatos especiales y un representante de cada familia inter presente. Las estadísticas `open_me.pair_costs` cuentan parejas evaluadas, `pairs_checked` cuenta máscaras verificadas y `pairs_rejected` y `singles_rejected` cuentan candidatos retirados antes de la evaluación rápida. Una pareja puede aparecer en varios candidatos.

### Predicciones direccionales

Los perfiles de 2.19 usan la ruta de movimiento de `guiado-rapido` sin el filtro de parejas. Para cada región completa de 64×64, Vulkan examina ocho direcciones en una cuadrícula de 16×16 muestras de la imagen fuente y normaliza las diferencias según la longitud del desplazamiento. Envía las dos orientaciones de menor variación y una indicación de baja actividad. Los bloques que abarcan varias regiones conservan la unión de las orientaciones. Si una zona de borde carece de clasificación, SVT utiliza su lista habitual.

`angulos` conserva los modos básicos y evita generar algunas desviaciones angulares. `angulos-rapido` también limita diagonales y elimina desviaciones en regiones de baja actividad. Ambas variantes respetan las dos primeras entradas de la lista original y las decisiones ya almacenadas en caché. Se aplican en la etapa final de elección de modos de fotogramas inter. `auditar-angulos` comprueba con C++ todas las máscaras, incluidas las de borde, y mantiene el flujo de CPU. Los campos `angular_blocks` y `angular_rejected` cuentan bloques consultados y variantes que se omitieron antes de generar candidatos.

## Color en AV2

La ruta de la CLI para PQ genera una unidad de interpretación de contenido con primarias BT.2020, transferencia PQ, matriz BT.2020 no constante y rango limitado. El adaptador de FFmpeg la inserta después de la cabecera de secuencia y antes de la imagen clave cerrada. Cuando existen datos de pista completos añade los valores estáticos de masterización y nivel de luz mediante unidades de metadatos cortas. Se utiliza el orden verde, azul y rojo y las escalas que define la [especificación AV2, sección 6.16.6](https://av2.aomedia.org/v1.0.0/index.html#metadata-high-dynamic-range-mastering-display-color-volume-semantics). No se transfieren Dolby Vision ni metadatos dinámicos. El soporte se limita a imágenes progresivas de una sola capa. Los clips de prueba solo contienen vídeo.

Para validar la salida, compila `benchmarks/av2-color.cpp` con las cabeceras y la biblioteca estática del decodificador AVM. Ejecuta `av2-color.exe archivo.ivf [mdcv_hex]`. El valor opcional contiene los 24 bytes de la pantalla de masterización que se esperan de la fuente en hexadecimal minúsculo. El comprobador recorre las imágenes mostradas, valida la profundidad de bits, el rango y la terna CICP 9/16/9. Si se indica el valor de masterización, también exige su presencia y coincidencia. Compara el recuento de salida con el original y verifica los píxeles con `avmdec --rawvideo --md5 --output-bit-depth=10`.

## Calibración de tamaño

`benchmarks/av2-rate.ps1 -ControlDir ./build/ciclo -OutputDir ./build/tasa -Decoder ./avmdec.exe -Mode guiado-rapido -Crfs 132,134,136` reutiliza un control de dos o más rondas del mismo modo y las mismas versiones binarias. Verifica las huellas de la fuente y de los vídeos de control, conserva el preset 5 y el paralelismo, y mide el tamaño, PSNR y VMAF para cada CRF. El campo `withinSizeQuality` solo indica si el incremento de tamaño es como máximo del 5 % y la pérdida es inferior a un punto VMAF en ese clip. La calibración carece de mediciones de velocidad y se registra por separado. Elegir un ajuste con este fragmento exige validarlo en escenas independientes.

## Comparación entre escenas

`./benchmarks/av2-compare.ps1 -Directories ./build/ciclo01,./build/ciclo02 -Mode macro` contrasta los CSV, perfiles, huellas y mediciones de calidad de dos o más clips distintos de la misma compilación. Los valores de cribado iniciales se pueden configurar. Se exige repetibilidad binaria dentro de cada modo, al menos dos rondas por clip, 60 segundos de reloj por proceso, velocidad de al menos 2× en cada par, un máximo de 5 % extra en bytes de vídeo y pérdida de menos de un punto en el VMAF utilizado. Las pruebas cortas se conservan como diagnóstico. El resultado `screenPassed` solo evalúa estos criterios. La validación final necesita además clips 4K variados, referencia SIMD ajustada, verificación HDR y compatibilidad del contenedor.

## Perfil de decisiones

Con la variable de entorno `VKCF_AV2_DETAIL=1` y `--perfil` se registran las dos pasadas de decisión de bloques de luma y de árbol compartido. Los grupos por área son mutuamente excluyentes. Por ejemplo, `le_64x64` agrupa bloques de más de 1.024 y hasta 4.096 píxeles, incluidos los rectangulares. Los contadores distinguen candidatos generados y finalistas. Los tiempos de preparación de movimiento, lista inicial, refinamiento, coste RD final y guardado del ganador se acumulan entre hilos y quedan incluidos en los totales de PD0 y PD1. Se desactiva la variable en las medidas de velocidad para evitar que el coste del muestreo afecte a la comparación.

## 2.20 · Tiempos de la cola Vulkan y de la tubería

Con `--perfil` el informe incluye `host_timing`. El intervalo `span_ms` va del lanzamiento de FFmpeg al retorno de su proceso. `decode_ms` incluye la preparación de entrada. `feed_ms` incluye las escrituras y su posible bloqueo. `drain_ms` mide lo que falta tras entregar el último fotograma, incluido el trabajo de codificación pendiente. El trabajo del hijo se solapa con el del padre. En Windows, cuando están disponibles, `child_cpu_ms` y `child_cores` representan el tiempo de usuario y núcleo de FFmpeg y su relación con la duración de ese proceso. El cociente incluye todos los hilos del hijo y excluye el decodificador del padre.

Para perfilar los modos con dispositivo de fotograma compartido, activa `$env:VKCF_AV2_TIMELINE='1'` antes de ejecutar la CLI o el banco. `queue_timing` usa dos marcas Vulkan por envío y lee los resultados después de la valla existente. Se reutilizan las consultas y se aplica la máscara de bits válidos de la cola. Cada grupo informa de muestras, milisegundos de cola, máximo por envío y tiempo del hilo entre envío y retorno de la valla. Los intervalos de GPU incluyen las barreras internas. No se pueden sumar al tiempo del hilo. Tampoco indican ocupación de los núcleos de la RTX. El modo GDF aislado y la búsqueda HME independiente quedan fuera de esta medición. El banco comprueba los recuentos de los cuatro grupos para los modos con campo de fotograma.

Desactiva las marcas con `Remove-Item Env:VKCF_AV2_TIMELINE` antes de medir el rendimiento definitivo. Usa los tiempos de reloj de las rondas emparejadas y compara siempre los hashes de los vídeos. La suma de tiempos de los trabajadores de SVT puede superar el tiempo de reloj.

## 2.21 · Particiones de referencia

`equilibrio` consulta las decisiones Vulkan de todas las regiones de 64 × 64 que cubren un superbloque de referencia. Si falta una máscara válida de referencias o una región tiene poca confianza en la predicción inter, SVT ejecuta su búsqueda inicial de particiones para todo el superbloque. `equilibrio-rapido` solo comprueba las máscaras. Los dos conservan el comportamiento de guiado-rapido en la capa temporal más alta. El contador `field.restored_trees` registra las búsquedas recuperadas. Son perfiles con pérdida, adecuados para medir la relación entre tiempo, tamaño y calidad.

## 2.22 · Sondeo de precisión antes de la segunda pasada

El shader vuelve a usar el vector entero de cada región de 64 × 64 y cada referencia del preanálisis. Compara 256 muestras de luma de 8 bits en el centro y en ocho desplazamientos de medio píxel por interpolación bilineal. Devuelve dos máscaras de siete bits con los casos donde la ganancia observada es pequeña. Los bloques incompletos de los bordes no autorizan descartes. La máscara aprovecha el mismo espacio que las propuestas de pares y de orientaciones. Esos perfiles son mutuamente excluyentes.

- `precision` usa los criterios de partición de equilibrio. Solo propone conservar el coste entero en la capa temporal más alta.
- `precision-rapida` usa equilibrio-rapido, relaja los umbrales y permite la propuesta en capas temporales desde la segunda.
- `auditar-precision` mantiene las decisiones de CPU y compara las dos máscaras con un cálculo escalar independiente. Comprueba todas las regiones en entradas de hasta 262.144 píxeles. En imágenes mayores incluye el perímetro y una muestra del interior.

En la búsqueda inmediata se limita el refinamiento a píxel entero. En la diferida se reutiliza el coste entero ya calculado cuando está disponible. Ambas rutas requieren un bloque de al menos 32 × 32 en PD1 y el acuerdo de todas las regiones solapadas para esa referencia. La interpolación final y la reconstrucción siguen a cargo de SVT. Las muestras del preanálisis pertenecen a las entradas originales. La clasificación puede diferir de una búsqueda sobre las referencias reconstruidas, por lo que la auditoría del cálculo no garantiza equivalencia del vídeo en los modos de producción. Compara `open_me.probe_costs`, `probe_checked`, `probe_errors` y `refinements_saved` en el JSON.

## 2.23 · Cierre temprano de particiones

`hojas` y `hojas-rapido` parten de precision-rapida. Solo cierran ramas opcionales si SVT ya evaluó un ganador inter sin coeficientes, la partición es válida y todas las regiones cubiertas lo permiten. La variante conservadora comprueba también la confianza y el sondeo de precisión. Los contadores son `field.leaves` y `field.leaf_pixels`. En una escena 4K de 48 fotogramas solo se cerraron una y tres ramas respectivamente. Son experimentos de cobertura reducida.

## 2.24 · CDEF sobre reconstrucciones AV2

`cdef` sustituye el cálculo de dirección y varianza en la búsqueda CDEF para luma reconstruida de 10 bits alineada a 8. Usa un único envío para toda la imagen. El mapa pertenece a la copia de reconstrucción de cada imagen y los segmentos lo leen de forma concurrente. Las regiones no elegibles conservan la ruta normal de SVT. `auditar-cdef` compara cada resultado utilizado con el cálculo nativo y mantiene los valores de CPU. `precision-cdef` comparte el dispositivo y el espacio de trabajo con precision. No se modifica la aplicación final del filtro.

Los informes separan los bloques calculados y los utilizados. El banco exige igualdad binaria con CPU en los modos aislados. En una prueba combinada con precision contrasta además los dos archivos híbridos. Las marcas de cola incluyen el grupo cdef.

## 2.25 · Evaluación de luminancia CDEF

`cdef-luma` usa los valores de dirección y varianza de la primera etapa para evaluar las intensidades activas de CDEF_FAST_SEARCH_LVL3 en imágenes de 10 bits. Cada grupo de trabajo comparte los píxeles circundantes a un bloque de 8 × 8. El shader calcula el error cuadrático frente a los originales. La CPU solo suma los bloques de la lista de SVT y normaliza una vez por región para conservar el redondeo del codificador. Los dos despachos comparten un envío con una barrera de lectura. El croma, la selección final de intensidades y la aplicación del filtro siguen en SVT.

`auditar-luma` contrasta cada agregado de luminancia y cada dirección utilizada con la ejecución normal. `precision-luma` incorpora esta operación a precision. El banco exige igualdad binaria entre las variantes de cada familia cuando se prueban juntas. Los campos `luma_trials` y `luma_scores` cuentan cosas distintas. El primero cuenta bloques de ocho por ocho por intensidad activa. El segundo cuenta los costes agregados utilizados en la búsqueda. Para comprobar la corrección se exige además que `luma_errors` sea cero en modo de auditoría. Los perfiles experimentales que exigen estos costes devuelven error si el preset o las dimensiones no permiten aplicar la ruta.

Con el preset 5 se probaron una entrada de 642 × 362 y otra de 3840 × 2160, ambas a diez bits. El conjunto pequeño se usó para probar dimensiones y modos. La evaluación de rendimiento requiere rondas alternadas más largas y comparación de la conversión completa.

## 2.26 · Escrituras consecutivas de los costes CDEF

Para una máscara dispersa de intensidades, escribir solo las posiciones activas encareció las transferencias a memoria visible desde el host en la RTX 5070 Laptop. Ahora cada grupo de trabajo escribe una fila completa de diez costes. Los campos inactivos valen cero y SVT continúa consultando exclusivamente su máscara. Las dos variaciones de cada intensidad comparten el cálculo primario. El shader reutiliza los vecinos secundarios entre niveles no nulos.

En una consola de desarrollo x64 de Visual Studio con el proyecto configurado, ejecuta `./benchmarks/av2-cdef.ps1`. Se usa el shader del commit local 2eebd52 como referencia. El programa contrasta cada coste activo con patrones deterministas de 10 bits, todas las orientaciones y cuatro niveles de amortiguación en una imagen pequeña. También contrasta tres máscaras en 4K. Luego toma doce muestras en orden alternado con marcas de tiempo Vulkan. Las máscaras 1023, 341 y 5 representan diez intensidades, las cinco alternas y las posiciones 0 y 2. Los resultados miden el shader aislado. La validación de vídeo exige además auditar-luma, decodificación y pruebas de extremo a extremo.

## 2.27 · CDEF de los tres planos

Para AV2 4:2:0 a diez bits con el preset 5, `auditar-yuv` contrasta las direcciones y los costes de Y, U y V usados por SVT. `cdef-yuv` reutiliza esos resultados directamente. Cada envío agrupa la dirección, la evaluación de luminancia y un tercer despacho que procesa los dos planos de color a la vez. En croma se usa la dirección de la luminancia con amortiguación reducida. Para bloques sin pérdidas se consulta el coste sin filtrar. La suma y el redondeo se hacen por plano antes de combinar U y V. La selección final de intensidades y la aplicación del filtro continúan en SVT.

`precision-yuv` debe producir el mismo IVF que `precision`. `flujo-yuv` añade el filtro temporal a medio píxel y comparte el área de trabajo Vulkan entre etapas de la misma sesión. Este perfil cambia las imágenes de entrada al codificador y requiere medir la calidad por escena.

En la muestra 4K de 48 cuadros del laboratorio, la auditoría verificó 6 197 568 direcciones, 163 755 costes de luminancia y 327 510 de croma sin discrepancias. El SHA-256 de la ruta CDEF de tres canales coincidió con CPU. Se comprobó también una entrada de 642 × 362. Para repetir la comparación en una copia de prueba, usa el banco de rondas alternadas con `-Lp 0 -PQ -Nvidia -Rounds 2 -Modes @('precision','precision-yuv','flujo-yuv')`. El aumento de rendimiento se evalúa sobre toda la codificación. La actividad de la GPU medida con nvidia-smi corresponde al equipo entero.

## 2.28 · Perfil de candidatos antes de la decisión final

Activa `$env:VKCF_AV2_DETAIL='1'` y `--perfil` para medir una codificación de diagnóstico. Lee el resultado con `./benchmarks/av2-shortlist.ps1 ruta.json pd1 | Format-Table`, o usa pd0 para la primera pasada. Desactiva la variable en las comparaciones de velocidad.

El objeto `shortlist` separa el tipo de imagen, el tipo de predicción y la etapa. Cuenta las evaluaciones normales de fast_loop_core en md_stage_0, una vez superados los filtros de candidatos. Excluye una llamada de recuperación de SVT fuera de esa rutina. Acumula los tiempos de preparación y predicción, distorsión y decisión en milisegundos entre hilos. La última etapa incluye la comprobación de poda y el cálculo del coste cuando procede. `pruned_ms` es el subconjunto del total dedicado a candidatos que fast_loop_core descartó. No se debe sumar de nuevo al total. Los contadores se acumulan por clase localmente antes de incorporarlos a la sesión.

En la prueba de diagnóstico de 48 imágenes 4K con flujo-yuv, PD1 probó 2 003 819 candidatos inter de una referencia sobre cuadros inter. SVT descartó 1 591 382 de ellos tras calcular la predicción. Construir las predicciones de ese grupo acumuló 5 571 ms y calcular su distorsión 320 ms. El coste de candidatos descartados no representa un ahorro alcanzable garantizado. Para evitarlos hay que decidir antes y comprobar que la selección conserve la calidad. Los vídeos de diagnóstico de CPU y flujo-yuv coincidieron byte a byte con sus referencias de 2.27.

## 2.29 · Descarte antes de la predicción inter

Los perfiles experimentales `ranking` y `ranking-flujo` activan la clasificación en precision-yuv y flujo-yuv, respectivamente. Tras medir las nueve posiciones de medio píxel, el shader conserva en los 16 bits altos de cada región la máscara de referencias cercanas al menor error, las estáticas y dos indicadores de confianza. No se necesita otro envío. La pasada PD1 comprueba todas las regiones de 64 × 64 que intersecta el bloque. Conserva la unión de referencias y exige unanimidad para la predicción estática. No descarta predicciones compuestas. Antes de omitir una candidata, al menos otra de la misma clase debe haber superado el filtro rápido del codificador.

Usa `auditar-precision` para comparar la máscara con el cálculo escalar. Se contrastaron 990 regiones en 642 × 362 y 12 502 regiones de una muestra 4K HDR10 de 48 cuadros, sin diferencias. Ambos flujos de auditoría coincidieron con SIMD. Los campos `rank_groups`, `rank_weak`, `rank_stationary` y `rank_pixels` cuentan grupos con recomendación, predicciones descartadas por referencia, descartes por inmovilidad y suma de las áreas respectivas.

En la muestra 4K, ranking-flujo omitió 60 949 predicciones. El recuento final observado en PD1 bajó de 2 003 819 a 1 973 162 predicciones inter simples sobre cuadros inter. La diferencia neta es menor porque las decisiones modifican la búsqueda posterior. El vídeo midió 371 649 bytes frente a 349 252 de CPU, con una diferencia de −0,62 VMAF. El perfil no supera el control de tamaño. Los tiempos de los diagnósticos se excluyen del banco de rendimiento.

## 2.30 · Selección según el desplazamiento de cada candidato

`anclas` y `anclas-flujo` usan el vector entero y las nueve muestras de posición del preanálisis para proponer un desplazamiento a medio píxel por referencia y región de 64 × 64. Cada propuesta ocupa una palabra de 32 bits. Dos campos de nueve bits representan las componentes en octavos de píxel con sesgo de 256. Los 14 bits altos contienen el SAD muestreado y saturado. El valor 0xffffffff identifica una referencia ausente o una región incompleta. La tabla usa siete entradas por región más la máscara previa. Se copia al área reservada del mapa de la imagen si cabe. En 3840 × 2160 ocupa 65 280 bytes por imagen, incluida la máscara.

SVT consulta estas propuestas antes de generar una predicción simple en PD1 para bloques de al menos 32 × 32. Conserva la primera candidata que supera el filtro rápido de la clase. Si cualquier región atravesada está incompleta, tiene alto error o respalda el movimiento de la candidata, conserva la evaluación normal. Las imágenes de referencia exigen además que se haya evaluado la referencia antes y usan umbrales de error más restrictivos en las capas bajas. Los costes se basan en originales y pueden afectar a la calidad.

En el perfil `auditar-precision` se contrastan tanto las máscaras como las siete entradas de cada región auditada. La prueba pequeña verificó 6 930 posiciones y la muestra de 48 imágenes 4K verificó 87 514, incluidas entradas de borde. Los contadores de error fueron cero y ambos vídeos coincidieron con sus controles CPU. En 4K se comprobaron también los parámetros de color y masterización y se decodificaron las imágenes mostradas. Con anclas-flujo se descartaron 198 823 predicciones en esta escena. La superficie total del grupo inter simple en PD1 bajó de 7 555 889 088 a 6 032 507 584 muestras frente a flujo-yuv. El vídeo aumentó un 7,89 % sobre CPU y perdió 0,76 VMAF. Las pruebas de velocidad se realizan aparte, sin el perfilador detallado.

El resumen del banco incluye los extremos de aceleración por ronda y `times.csv` informa de las lecturas válidas y descartadas de nvidia-smi. Las ausencias de telemetría no se contabilizan como utilización cero.

## 2.31 · Codificación simultánea por segmentos

La CLI AV2 admite `--lote N --sesiones P`. N indica cuadros por segmento (mínimo 16) y P limita las sesiones independientes de SVT-AV2 a un valor entre 1 y 4. Sin `--lote`, la ruta de una sola secuencia mantiene el comportamiento previo. El ensamblado genera vídeo IVF. Los puntos de corte introducen nuevos cuadros clave y pueden aumentar el tamaño.

Un solo decodificador entrega los cuadros en orden. El coordinador cierra la entrada de cada proceso en cuanto dispone de 16 cuadros para el siguiente. Un tramo final más corto se envía al proceso anterior. Si falta memoria disponible para iniciar otra sesión, recoge primero la más antigua. Cada proceso tiene un estado de codificación propio, con un dispositivo y búferes Vulkan propios en los perfiles acelerados. La espera que aparece en el perfil incluye el trabajo que están terminando los codificadores.

El ensamblador comprueba las cabeceras, la secuencia de marcas de tiempo, la longitud de los paquetes, las salidas de los procesos y las comprobaciones habituales de cada perfil. Al combinar los segmentos incrementa la marca de presentación por el número de cuadros de entrada anteriores. El campo de recuento IVF suma los paquetes reales emitidos. Un paquete puede producir más de un cuadro. La salida se publica al terminar la secuencia. Con `--perfil` el informe de segmentos usa el esquema 3, con los perfiles del esquema 2 bajo `segments[].metrics`.

Ejemplo de comparación en PowerShell desde la raíz de la copia compilada, con una muestra 4K de al menos 96 cuadros HDR10 y las rutas de AVM y FFmpeg configuradas.

```powershell
./benchmarks/av2-segments.ps1 -Source ./action96.mkv -OutputDir ./bench231 -Decoder $decoder -FFmpeg $ffmpeg -Mode anclas -Crf 130 -CandidateCrf 132 -Lp 0 -Chunk 48 -Workers @(1,2) -Rounds 2 -PQ -Nvidia
```

El banco confirma el solapamiento de los intervalos de vida de los procesos, los mismos cortes y la igualdad de SHA-256 para cada perfil al cambiar el número de sesiones. Se decodifica un archivo de cada perfil para medir la calidad. `speedupVsSameWorkers` compara con CPU SIMD usando el mismo número de sesiones. `speedupVsOwnSerial` mide cuánto gana el mismo modo al paralelizarlo. Para evaluar la meta final se necesita comparar también con la mejor configuración CPU y con la calidad y tamaño de una única secuencia sin cortes.

En una muestra de dimensiones no múltiplo de 64, tres segmentos de 16 cuadros, procesados con una y dos sesiones, produjeron un IVF idéntico al ensamblado de referencia y 48 cuadros decodificados. Con 55 cuadros se validaron cortes de 16, 16 y 23. Pasaron los ensayos con una, dos y tres sesiones y las siete pruebas CTest. El cambio de sesiones conservó los bytes por perfil, aunque la diferencia de VMAF entre CPU a CRF 130 y anclas a CRF 132 en esa prueba de dimensiones fue de −3,64.

## 2.32 · Costes reales de movimiento nulo

Los perfiles `centro` y `auditar-centro` se basan en `anclas`. El cálculo de esta etapa utiliza la imagen que SVT va a codificar, ya empaquetada a diez bits, y hasta dos referencias reconstruidas. La preparación se ejecuta después de tener listas las referencias y antes de publicar las tareas de decisión de modos. Un envío Vulkan calcula sumas de diferencias y sumas de cuadrados por bloques completos de 32 × 32 en las dos referencias. La aplicación reserva una palabra adicional por celda de 16 × 16 para los dos pares de acumuladores de 32 bits por bloque de 32 × 32 y una palabra de estado por imagen.

Cuando la búsqueda de movimiento inicia el refinamiento en el vector cero, SVT comprueba la profundidad de bits, las vistas de fuente y referencia, los tamaños y la alineación del bloque. En los casos compatibles combina las sumas en 64 bits y aplica el redondeo una sola vez antes de calcular la varianza. La estimación del coste de señalizar el vector y el resto de la búsqueda subpíxel se mantienen en SVT. Las zonas parciales, el movimiento distinto de cero y las predicciones dobles continúan por la ruta normal.

`auditar-centro` compara la suma de errores cuadrados y la varianza con el resultado del buscador interno en cada coincidencia. `centro` evita generar el predictor y medir su distorsión para ese punto inicial. El banco compara los SHA-256 con anclas y valida los recuentos de consumos y envíos. Con `VKCF_AV2_TIMELINE=1` se registran por separado el tiempo de GPU y el tiempo hasta la señal de finalización en `queue_timing.center`. En `center_gpu` el campo `compute.ms` incluye preparación y espera. El tiempo de `pack.ms` forma parte de ese total.

En la muestra de 642 × 362 se contrastaron 362 centros. En los 48 cuadros 4K se contrastaron 9 744 centros, que abarcaron 80 086 016 píxeles de las consultas. Hubo 47 envíos, 93 referencias y 747 720 bloques calculados. No se observaron discrepancias. El vídeo de ambos perfiles coincidió con anclas. Se comprobó el color HDR10 de los 48 cuadros. Muchos bloques de 32 × 32 no llegan a consultarse y las transferencias tienen un coste. Estos resultados prueban equivalencia en las entradas ensayadas. Para evaluar velocidad hay que medir la codificación completa.

## 2.33 · Búsqueda a medio píxel con referencias reconstruidas

`medio` y `auditar-medio` amplían la búsqueda de centro nulo de `anclas`. Por cada tesela de 32 × 32, el shader guarda la suma de diferencias y la suma de cuadrados para el centro y ocho vecinos por filtro. Usa los filtros de cuatro y ocho coeficientes de SVT a fase 8/16. Cada pasada separable redondea y limita el predictor a diez bits. Los cuatro vecinos axiales y la diagonal que pide el árbol consumen los momentos precalculados. SVT conserva los límites, los costes de señalización del vector, los desempates y los pasos más finos. Las consultas con extensión de borde conservan el filtro de CPU.

En la prueba de 642 × 362 se auditaron 795 posiciones de medio píxel. En los 48 cuadros 4K se usaron 17 395 posiciones con cuatro coeficientes y 8 935 con ocho, incluidas 5 266 diagonales. Ninguna de estas consultas ni los 9 744 centros tuvieron diferencias. Ambos perfiles generaron el mismo IVF que `anclas` y conservaron los metadatos HDR10 del fragmento 4K. Las 47 llamadas de la pasada sin auditoría tardaron 604 ms, incluidos 252 ms de copia y 277 ms de GPU. Los 70 251 520 píxeles de medio píxel consumidos equivalen a solo un 0,57 % de los 747 720 × 1024 × 16 evaluados anticipadamente, con posibles consultas repetidas.

La medición anterior de `centro` en 4K fue de 1,87 fps frente a 1,97 de `anclas` y 1,69 de CPU en dos rondas cortas. La igualdad con `anclas` permite medir el coste de migrar operaciones de forma aislada. La calidad y el tamaño frente a CPU se evalúan aparte.

## 2.34 · Referencias reconstruidas persistentes y demanda reciente

Los dos perfiles de medio píxel mantienen seis referencias reconstruidas de luminancia en el búfer de la sesión, tras el espacio temporal y las imágenes de preanálisis. La clave incluye el número de imagen de SVT, la vista, el puntero y el paso de fila. Cuando cambia la geometría se invalida la caché. El productor copia el original actual y las referencias ausentes. El orden de uso evita sustituir entradas ya seleccionadas para el mismo envío.

Durante los dos primeros envíos se calculan todas las teselas. Después, los hilos de decisión publican mediante bits atómicos las consultas elegibles, incluidas las que fallaron. El siguiente envío agrupa las zonas consultadas en los últimos tres intervalos del productor. La GPU solo evalúa los pares de posición y referencia de esa lista. Si falta una tesela del bloque, SVT resuelve el bloque entero en CPU. La cobertura puede cambiar según el orden de ejecución de los hilos. La verificación exige que el vídeo sea idéntico a `anclas`. Con `VKCF_AV2_DENSE=1` se desactiva el recorte por demanda y se conserva la caché de reconstrucciones.

En la prueba de 48 cuadros 4K, el espacio adicional reservado fue de 99 597 120 bytes. De 93 solicitudes de referencia se atendieron 66 desde la caché y se hicieron 27 subidas. La pasada sin auditoría calculó 128 464 de 747 720 teselas. Se atendieron 5 901 de 9 744 centros y 10 810 posiciones de medio píxel. La etapa tardó 209 ms, con 130 ms de preparación y 26 ms de GPU. En la pasada auditada se contrastaron 5 897 centros y 10 815 posiciones de medio píxel sin diferencias. Ambos archivos conservaron el SHA-256 de `anclas` y los metadatos HDR10. La reducción del tiempo de esta etapa debe evaluarse junto con la mayor carga de CPU por las consultas que quedaron fuera.

## 2.35 · Descarte de predicciones en la primera selección de modos

`criba` y `auditar-criba` parten de `anclas`. `criba-flujo` parte de `anclas-flujo`, que ya aplica el filtrado temporal en Vulkan. El shader calcula momentos de luminancia sobre teselas de 16 × 16 con desplazamiento nulo y hasta seis referencias reconstruidas por imagen. La caché de seis planos persiste entre envíos. SVT acumula la suma con signo y la suma de cuadrados en 64 bits antes de aplicar una sola normalización a diez bits por bloque.

La primera selección de modos de SVT (MDS0) consulta la tabla para candidatos de traslación simple con una referencia, vector nulo y sin herramientas adicionales de predicción. Se comprueban la identidad de los planos, las dimensiones, el origen y la alineación. Se mantienen los umbrales, el orden de evaluación y los costes de señalización de SVT. Si la distorsión basta para descartar el candidato se omite la generación de su predictor. Si sobrevive se produce su predictor en CPU antes de calcular la tasa y de pasar a las rondas siguientes. La auditoría calcula ambas varianzas y mantiene la ruta original.

En 642 × 362 se verificaron 339 candidatos sin diferencia. En 48 cuadros 4K se verificaron 55 916 sin diferencia. La ruta normal evitó 47 289 predicciones que cubrían 166 256 640 píxeles. La variante con filtro temporal evitó 44 580 predicciones. Cada variante mantuvo el SHA-256 de la secuencia de su respectivo perfil base y el color HDR10. Hubo 203 aciertos de caché en 267 solicitudes de referencia. El preprocesamiento de la criba normal costó 776 ms. La tabla abarca muchos más píxeles que los usados, por lo que es necesario comparar el tiempo global con cada perfil base. El campo `screen` del JSON separa los candidatos evaluados, los rechazados, los píxeles evitados y la cobertura de auditoría.

## 2.36 · Coste de predicción por herramienta y precisión

Con `VKCF_AV2_DETAIL=1` y `--perfil`, el informe incluye `single_motion`. Ejecuta `benchmarks/av2-motion.ps1 -Profile informe.json -Pass pd1` para comprobar la suma contra el total de candidatos inter de una referencia. Se separan las herramientas especiales antes de clasificar las traslaciones por precisión. Las filas marcadas como subconjunto miden coincidencias exactas de vectores no nulos con todas las anclas del bloque y desplazamientos a un píxel del origen en ambos ejes. Esas dos filas pueden solaparse. Los tiempos se acumulan entre hilos y no representan segundos de reloj de la conversión.

En 48 cuadros 4K, el grupo de WARPMV o movimiento distinto de la traslación simple, tras separar TIP, BAWP e interintra, consumió el 90,32 % de la predicción de una referencia en PD1 inter de `anclas`. De 1 089 909 candidatos del grupo, 913 197 se descartaron en la primera selección. En CPU el grupo ocupó el 89,67 %. Solo 2 415 traslaciones no nulas de `anclas` coincidieron con todos los vectores de preanálisis de sus teselas. El porcentaje del grupo de deformación se refiere a esa función y familia de candidatos, no al codificador completo. La clasificación conservó los archivos de referencia de la prueba pequeña y de los perfiles CPU y anclas 4K.

En el banco 2.35, las dos rondas a CRF 130 dieron 1,732 fps para CPU, 1,989 para anclas, 1,887 para criba, 1,960 para anclas-flujo y 1,911 para criba-flujo. Los dos perfiles de criba conservaron el vídeo de su base, pero no aceleraron la conversión frente a ella.

## 2.37 · Selección anticipada de candidatos de deformación

En `afin`, `afin-flujo` y `afin-rapido`, el preanálisis Vulkan compara el SAD de un bloque de 64 × 64 con la suma de los cuatro costes de 32 × 32 y de los dieciséis de 16 × 16 para la mejor referencia de ese bloque. Si subdividir aporta poco y el error es bajo, el shader marca la región. El umbral para capas de referencia es más estricto. El cálculo reutiliza la tabla y dos bits disponibles de la máscara por tesela. No añade envíos ni transferencias.

Si todas las regiones que toca el bloque coinciden, hay un candidato de traslación simple válido y se cumplen las condiciones de tamaño y capa temporal, SVT omite las dos llamadas principales que generan candidatos de deformación en PD1. Se conserva la generación de candidatos causales derivados de predicciones compuestas. Esta decisión es heurística y puede cambiar el vídeo. El contador `warp.skipped` cuenta bloques que omiten la búsqueda, no candidatos individuales. `afin-flujo` incorpora el filtrado temporal de GPU y `afin-rapido` admite mayor error y ganancia de subdivisión.

`auditar-afin` calcula en CPU las dos marcas del umbral normal a partir de la misma tabla de SAD, sin aplicar el descarte. En 48 cuadros 4K, las 95 880 clasificaciones coincidieron y el vídeo de auditoría fue idéntico a `anclas`. En 642 × 362 coincidieron 990. Las variantes normal, rápida y temporal omitieron la búsqueda en 7 156, 15 788 y 7 028 bloques 4K respectivamente. Los tres archivos conservaron los metadatos HDR10 del fragmento. Frente a CPU SIMD a CRF 130, la variante rápida perdió 0,25 puntos VMAF tras conversión a SDR 1080p y aumentó un 8,57 % de tamaño. Queda pendiente calibrar la tasa y medir la ganancia en distintas escenas.

## 2.38 · Selección Vulkan por referencia y comprobación a dos CRF

Los perfiles `dual` y `dual-flujo` extienden el criterio amplio de `afin-rapido` a las búsquedas por referencia. En el mismo envío de Vulkan se comparan los costes de traslación de cada referencia con los de sus 16 subbloques y el error de la mejor referencia. El shader devuelve tres máscaras en una palabra adicional por región de 64 × 64. Las dos primeras distinguen las capas altas de las intermedias. La tercera solo admite traslaciones estables para candidatos compuestos.

SVT exige que las regiones cubiertas concuerden y que ya exista una traslación disponible. Las predicciones compuestas requieren una marca de estabilidad para ambas referencias. Las zonas parciales y las capas bajas conservan la búsqueda completa. El informe `warp` cuenta por separado bloques omitidos, propuestas sobre la lista de vectores, intentos de refinamiento y oportunidades de búsqueda compuesta. Estas cifras se refieren a puntos de decisión de SVT y no equivalen a un número fijo de predictores o píxeles distintos.

En `auditar-dual` la CPU vuelve a calcular las marcas a partir de la tabla de costes. En 48 cuadros 4K coincidieron las 95 880 decisiones de región y las 95 880 máscaras por referencia. El vídeo auditado coincidió con `anclas`. El perfil activo omitió la búsqueda general en 14 037 bloques y 27 535 intentos por referencia en otras rutas, incluidos 5 783 compuestos. A CRF 130, frente al control SIMD de la misma muestra, `dual` perdió 0,38 puntos VMAF y aumentó un 9,35 % de tamaño. `dual-flujo` perdió 0,65 puntos y aumentó un 8,28 %. Se verificaron los metadatos HDR10 y la decodificación de las 48 imágenes de cada perfil.

Para comparar a igual CRF y también con un objetivo de tamaño distinto, añade por ejemplo `-Crf 131 -ReferenceCrf 130` a `benchmarks/av2-loop.ps1`. La fila `cpu` mantiene el mismo CRF de los perfiles Vulkan. `cpu-reference` es otra ejecución SIMD. Las columnas `speedupVsReference`, `sizeVsReference` y `vmafVsReference` se calculan contra esta última. El verificador de pruebas sostenidas sigue evaluando los controles del mismo CRF.

## 2.39 · Solapamiento de etapas y control de alimentación

Activa `VKCF_AV2_ACTIVITY=1` para registrar intervalos y usa `benchmarks/av2-activity.ps1 -Directory <serie>` después de av2-loop. El perfil admite hasta 1 048 576 intervalos y descarta la medición si falta alguno o si las sumas por etapa difieren de los contadores de SVT. `span_ms` abarca desde el primer inicio hasta el último final instrumentado. `worker_ms` suma intervalos por hilo, `wall_ms` mide su unión y `alone_ms` mide el intervalo sin otra categoría de SVT activa. Un intervalo puede incluir esperas. Los huecos también pueden incluir trabajo sin instrumentar. Las esperas miden contención del mutex del campo y tiempo desde envío hasta señalización en los motores observados. Un porcentaje exclusivo sirve para priorizar experimentos y no garantiza una reducción equivalente del tiempo total.

El banco para Windows compara el reloj de pared con el reloj activo y registra la fuente de alimentación y las pausas del muestreador. Descarta los tiempos si cambia la fuente, si la diferencia de relojes alcanza 1 s o si el muestreador queda sin ejecutarse durante 5 s. Conserva archivos y métricas de calidad. El comparador exige alimentación conocida y estable en todas las escenas. Para invalidar una serie antigua que sufrió una interrupción, conserva la evidencia en `timing-invalid.json`. Pruebas en `tests/av2_clock.ps1` y CTest.

En 48 fotogramas 4K HDR de prueba, CRF 131, una ronda a red eléctrica, CPU tardó 28,89 s y dual 25,12 s (+15,02 % de rendimiento). En dual, de los 23,37 s instrumentados, 10,08 s correspondieron solo a decisión de modos, 3,56 s a restauración, 2,79 s a CDEF y 2,13 s a deblock. Las esperas Vulkan observadas ocuparon el 1,88 % del intervalo. La salida de cada modo coincidió byte por byte con la anterior a la instrumentación. Dual creció 7,35 % y perdió 0,765 puntos VMAF con conversión común a SDR 1080p. La muestra es exploratoria y no supera el criterio sostenido.

## 2.40 · Selección conjunta de intensidades CDEF en Vulkan

`VKCF_AV2_JOINT=2` audita contra SVT y conserva su elección. `VKCF_AV2_JOINT=1` consume los resultados Vulkan de forma directa en perfiles combinados como `dual`. Por defecto sigue desactivado. SVT conserva el coste contextual de señalización, la comparación final de modos y los casos fuera de dominio. El nuevo objeto `filters` separa 14 operaciones internas. Estos tiempos están incluidos en los de las etapas principales.

Por fotograma elegible se envía un solo comando con 40 rondas de evaluación y selección. Cada grupo evalúa una pareja Y/UV para uno de los ocho tamaños de lista. El segundo paso reduce los costes y conserva el orden original en los empates. Las rondas posteriores leen las decisiones directamente en el mismo búfer. Se reutilizan el dispositivo, los búferes y el bloqueo del motor de movimiento. Los totales de 64 bits se acumulan en dos palabras. Las tablas de más de 4 096 unidades, más de 10 candidatos por plano o una suma por bloque que pueda desbordar 32 bits vuelven a SVT. El ensayo sintético `av2_joint` comprueba límites, empate, candidatos discontinuos y desbordamiento.

La auditoría 4K comparó las ocho listas y sus costes en 19 fotogramas, 20 361 unidades y 152 decisiones sin diferencias. Las 32 decisiones de la muestra de 642 × 362 también coincidieron. Al consumir la salida, ambas muestras mantuvieron el mismo vídeo binario que dual con selección en CPU. Se verificaron 48 fotogramas HDR10 con el decodificador AVM. El banco descartó la primera serie para velocidad por suspensión. En una segunda serie sin interrupciones, dos rondas de 48 fotogramas a CRF 131 dieron 2,07 fps en CPU y 2,24 fps en dual (+8,55 % en el total, 1,00× en la ronda más lenta). Tamaño +7,35 % y VMAF −0,765. Estas cifras comparan el perfil completo con CPU y no aíslan la ganancia del shader. El resultado no cumple los umbrales sostenidos.

## 2.41 · Reinicio de CDEF por unidad de filtro

En el camino que consume las listas Vulkan, el reinicio de la intensidad usa la esquina superior izquierda de cada unidad de 64 × 64. Es la posición leída por el filtro, el cálculo de contextos y la codificación de entropía de esta versión de SVT. En 4K la inicialización baja de 518 400 a 2 040 escrituras por fotograma elegible. Se conserva el reinicio completo si hay retorno a CPU, auditoría, selección por QP o distinta geometría de unidad.

En dos pasadas de 48 cuadros a CRF 131, preset 5 y LP 0, el rendimiento conjunto fue de 1,510 fps en CPU y 1,834 fps en dual (+21,47 %). Las salidas de cada perfil coincidieron con las correspondientes de 2.40. En 24 cuadros 4K de otra escena, 7 búsquedas Vulkan adicionales cubrieron 4 728 unidades y generaron idéntico vídeo que dual con selección en CPU. Se validó la decodificación y la señalización HDR10. La variación del propio control entre series impide atribuir una ganancia precisa al reinicio. La pérdida de 0,765 puntos VMAF y el exceso de tamaño del 7,35 % son del perfil dual completo en la primera escena.

## 2.42 · Decisiones locales del buscador Vulkan

`VKCF_AV2_LOCAL=1` habilita decisiones locales en dual y dual-flujo. El valor 3 amplía los umbrales. Los valores 2 y 4 auditan cada variante y borran los indicadores antes de que SVT los consuma. Para probar las cuatro configuraciones con el mismo ejecutable, av2-loop admite nombres como `dual-local1` y `dual-flujo-local3`. Las auditorías no son perfiles de rendimiento válidos para el comparador.

En el mismo envío de la búsqueda de movimiento, el shader compara cada error de 16 × 16 con los cuatro hijos de 8 × 8 de la misma referencia, y con predicciones espaciales sobre el original. Seis bits del mapa existente indican qué cuadrantes permiten descartar deformaciones y cuándo favorecer predicción inter o reducir finalistas. Las regiones parciales vetan la decisión. SVT conserva la primera predicción aceptada de cada clase y la evaluación final con señalización real. Este descarte es aproximado.

La variante 4 reprodujo las 1 522 800 decisiones del control C++ en 48 fotogramas 4K y conservó el vídeo de 2.41 byte a byte. En la muestra de 642 × 362 ambas auditorías coincidieron en 14 145 celdas cada una. En una ronda exploratoria de 4K a CRF 131, dual-local3 evitó 129 801 predicciones deformables y 5 555 candidatas compuestas. Frente a CPU mejoró el rendimiento un 25,21 %, aumentó el vídeo un 8,56 % y perdió 0,80 puntos de VMAF. Dual-local1 dio +21,55 %, +7,89 % de tamaño y −0,69 puntos. Ambos siguen fuera del umbral y requieren mediciones sostenidas.

## 2.43 · Reconstrucción GDF de 10 bits en Vulkan

`VKCF_AV2_GDF_REUSE=1` activa la aplicación directa del filtro de detalle en dual y dual-flujo. El valor 2 compara cada muestra seleccionada con el filtro de SVT sobre la misma reconstrucción. En la primera pasada Vulkan conserva un error firmado de 8 bits por píxel. Una vez elegidas las intensidades del fotograma se vuelve a usar la entrada residente para reconstruir las unidades activas. El búfer de errores ocupa 8 MiB. La segunda pasada entrega dos muestras de 10 bits por palabra de 32 bits. El motor conserva la exclusión sobre su espacio de trabajo hasta que termina el consumo. Si se necesitan varios lotes, hay segmentos sin pérdida, múltiples teselas o condiciones no cubiertas, SVT aplica el filtro original.

La auditoría de dos escenas 4K comparó 113 036 288 y 35 165 184 píxeles con el filtro de SVT, más 971 392 en la prueba pequeña. Hubo cero diferencias. En modo directo, los archivos de vídeo de las dos escenas coincidieron con las referencias anteriores. La prueba av2_gdf cubre errores positivos y negativos, saturación, cuatro intensidades, anchuras parciales, indicadores compartidos y el retorno a CPU tras varios lotes. Las diez pruebas de CTest pasaron. La capa de validación de Khronos estuvo activa en la prueba sintética de GDF, sin errores de validación ni de sincronización registrados.

Dos rondas sobre 48 fotogramas, CRF 131, dieron 2,031 fps en CPU SIMD, 2,461 fps en dual (+21,14 %) y 2,475 fps en dual-local3 (+21,86 %). Tamaño +7,35 % y +8,56 % respectivamente. En dual, la publicación de los 113 millones de píxeles ocupó entre 26 y 28 ms y su aplicación en Vulkan entre 29 y 34 ms incluyendo el envío. Son tiempos de esta parte del filtro. La decisión de modos y los demás filtros siguen en el camino crítico.

## 2.44 · Selección conjunta de CDEF de hasta 32 × 32 y control de tasa

El selector Vulkan procesa hasta 1024 pares de intensidades de luma y croma en las imágenes de referencia. Para más de 128 pares reutiliza mínimos por unidad de filtro. Conserva las sumas de 64 bits y el orden de desempate de SVT. En 48 fotogramas 4K, VKCF_AV2_JOINT=2 verificó 192 decisiones sobre 27 531 unidades, incluidas las cinco imágenes que antes volvían a CPU. Se analizaron 5456 pares en 24 imágenes. El modo directo (=1) reprodujo el SHA-256 del vídeo previo a la migración. La finalización CDEF pasó de 1066–1114 a 215 ms en estas ejecuciones. El tiempo corresponde únicamente a esa fase. Pasaron las diez pruebas de CTest y el shader pasó spirv-val y la prueba sintética con validación de sincronización.

En action96, preset 5, LP 0, dual-flujo-local3, GDF_REUSE y JOINT activos, una ronda a CRF 132 dio 2,220 fps frente a 1,851 de CPU SIMD (+19,94 %), +5,86 % de bytes de vídeo y −0,488 VMAF. Frente al control adicional CPU a CRF 131 se observó +50,35 %, +3,40 % y −0,233. El tiempo del control CRF 131 varió de 54,49 s en 2.43 a 65,01 s en 2.44 para los mismos 457 909 bytes. No se atribuye esa diferencia a Vulkan. El decodificador AVM recuperó 96 imágenes de 10 bits con CICP 9/16/9 y MDCV. La GPU registró 2,27 % medio, 31 % pico y 168 MiB de memoria máxima en 85 muestras del dispositivo.

av2-compare.ps1 -ReferenceCrf 131 comprueba y muestra el control adicional sin sustituir el criterio principal al mismo CRF. Rechaza controles ausentes o de CRF inesperado. av2-rate.ps1 reproduce las opciones de GPU del control, valida el perfil obtenido y restaura las variables del proceso. La calibración de prueba sobre 642 × 362 reprodujo el hash del control, pero la pérdida de 2,87 VMAF descarta habilitar esa configuración de manera universal. El umbral de 2× sostenido sigue pendiente.

## 2.45 · Tiempo de preparación de modos y predicción temporal

El perfil de actividad añade coordinación de recursos, análisis de imagen, decisión de fotogramas, control inicial de tasa, gestor de imágenes, control de tasa, configuración de modos y empaquetado. Son intervalos después de retirar trabajo de la cola, con posibles esperas internas. En el perfil de 96 fotogramas a CRF 132, el tiempo sin atribuir fue de 0,545 s en CPU y de 0,002 s en dual-flujo-local3. Los dos archivos coincidieron con los hashes de 2.44. La pasada dio +13,72 % en rendimiento al mismo CRF (67,03 y 58,94 s). La variación entre rondas exige controles emparejados adicionales.

En el híbrido hubo 12,03 s exclusivos de preparación frente a 12,76 s de decisión de modos. Una segunda medición con subdivisiones del hilo de preparación encontró 15,03 s de interpolación temporal TIP bidireccional en 87 imágenes y 3,20 s con ambas referencias del mismo lado en cinco. Las otras cuatro no usaron TIP. Estos tiempos incluyen solapamiento con otros hilos. El SHA-256 siguió coincidiendo. La consulta de actividad comprueba los recuentos de las subdivisiones cuando están presentes.

## 2.46 · Selección de predicción temporal TIP con referencias reconstruidas

Se activa en dual y dual-flujo con VKCF_AV2_TIP. El valor 0 conserva el comportamiento previo. El 1 aplica un descarte selectivo y el 3 usa umbrales más agresivos. El 2 comprueba los costes de cada bloque en CPU y deja a SVT continuar con la predicción completa. El banco de pruebas admite sufijos como dual-flujo-local3-tip1. El comparador excluye el modo de auditoría de las comparaciones de rendimiento.

La decisión ocurre después del control de elegibilidad de SVT y antes de modificar su campo de vectores temporales. SVT proyecta los vectores de cada unidad de 8×8 hacia las dos referencias. Vulkan genera dos predicciones con interpolación bilineal de octavo de píxel sobre la luma de 10 bits y calcula el SAD de cada una, el de su promedio y la distancia entre ambas. El host suma la ganancia positiva del promedio sobre la mejor referencia de cada bloque. El modo 1 exige más de 1/24 del coste individual agregado y más de 1/12 por píxel. El modo 3 eleva los límites a 1/10 y 1/4. Se conserva la implementación completa de SVT cuando se supera el umbral o cuando la geometría y las referencias quedan fuera de la cobertura del shader. La estimación omite el refinamiento de movimiento, el relleno de huecos y el filtrado final de TIP. Estas decisiones pueden cambiar el vídeo.

La ruta admite luma de 10 bits y dimensiones múltiplo de 8 hasta 4096 × 2160. El sondeo usa un envío por fotograma elegible y el espacio temporal compartido del dispositivo. A 3840 × 2160 carga 50 803 200 bytes y devuelve 2 073 600 bytes de costes por envío. Esta versión aún copia las tres superficies de luma en cada sondeo. La prueba av2_tip cubre referencias iguales, interpolación favorable, pasos de fila distintos del ancho, vectores negativos y extremos y entradas inválidas.

En 96 fotogramas 4K HDR de acción, preset 5, LP 0 y CRF 132, una ronda dio 63,76 s en CPU SIMD. El perfil dual-flujo-local3-tip1 conservó 45 de 92 predicciones y tardó 42,34 s (+50,57 %, +6,62 % de bytes, −0,523 VMAF). El perfil tip3 descartó las 92 y tardó 39,45 s (+61,60 %, +7,44 %, −0,564 VMAF). Los dos superan el límite de tamaño del 5 %. En el segundo, el sondeo completo consumió 1314 ms, de los cuales 418 ms correspondieron a ejecución de GPU. NVIDIA registró 4,24 % medio, 28 % máximo y 168 MiB como máximo en 76 muestras del dispositivo. El descarte de todas las predicciones en esta escena no prueba una ventaja frente a desactivar TIP en ella.

La auditoría con tip2 comparó 11 923 200 bloques con cero diferencias y reprodujo el hash anterior sin descarte. Ambas salidas directas se decodificaron con AVM, 96 fotogramas de 10 bits, CICP 9/16/9 y MDCV coincidente. Pasaron spirv-val y las 11 pruebas de CTest, y la prueba sintética av2_tip con validación de sincronización de Khronos no produjo errores. Las comparaciones son exploratorias. El objetivo sostenido y la migración completa siguen abiertos.

## 2.47 · Menos copias, control sin TIP y calidad por fotograma

VKCF_AV2_PLANES=1 en dual y dual-flujo omite las superficies de búsqueda y de fuente del filtro de desbloqueo cuando SVT deriva sus parámetros directamente del cuantizador. Se conserva la copia usada para filtrar la reconstrucción final. Si la restauración de bucle está desactivada, se omiten los planos que GDF no lee. El informe planes_saved contabiliza los bytes de destino que se dejan de copiar y el volumen de asignaciones evitadas durante toda la secuencia. No mide memoria simultánea ni tráfico del bus PCIe.

En 642 × 362 se obtuvo el mismo hash al activar y desactivar la optimización. En la muestra HDR de 48 fotogramas 4K se evitaron 4 068 679 680 bytes de copias y se reprodujo el hash de 2.43. En la de 96 se evitaron 8 300 344 320 bytes y el resultado de dual-flujo-local3-tip3 coincidió con 2.46. La preparación de desbloqueo y restauración sumó 831 ms frente a 2742 ms en la medición previa, con distintas condiciones de carga. Las 11 pruebas de CTest pasaron.

Se añadió tip4 como control experimental que omite TIP sin consultar el shader. No es elegible para la validación final. En la prueba de 96 fotogramas, CRF 132, una ronda dio 50,23 s en CPU, 29,65 s en tip3 y 28,09 s en tip4. Al descartarse las 92 oportunidades, los archivos de ambos perfiles híbridos fueron idénticos. El perfil con sondeo alcanzó +69,41 % de rendimiento en esta ronda corta, +7,44 % de tamaño y −0,564 VMAF. La diferencia de tiempos de CPU entre pruebas impide atribuir el cambio total a la reducción de copias.

benchmarks/av2-loss.ps1 compara cada fotograma con la misma posición del control. Los informes guardan el nombre y el hash del registro VMAF. Los informes históricos solo se aceptan con una coincidencia única de recuento y promedio. En la segunda escena de 2.46 (240 imágenes), tip3 conservó 74 de 200 oportunidades. Tardó 100,40 s frente a 160,18 s en CPU (+59,54 %), tamaño +6,68 % y pérdida media de 0,534. Hubo 50 fotogramas con pérdida de al menos un punto y una racha máxima de siete. tip1 conservó 120 oportunidades, +54,79 %, tamaño +6,02 %, pérdida media de 0,492 y 38 fotogramas con pérdida de al menos uno. Ambos se decodificaron con 240 fotogramas, CICP 9/16/9 de 10 bits y MDCV coincidente. Son medidas de una sola ronda.

## 2.48 · Sesiones simultáneas y límites de memoria en Windows

av2-segments.ps1 acepta dual y dual-flujo, con verificación de perfil por proceso, medidas de memoria y detección de pausas. La comparación de rendimiento requiere que las sesiones previstas se solapen y que la codificación conserve los bytes con los mismos cortes. Un ensayo limitado por memoria conserva la calidad y las mediciones, pero no publica un factor de aceleración.

Antes de activar la nueva protección, con LP automático, dos segmentos de 48 imágenes de acción y CRF 132, una sesión tardó 61,72 s en CPU y 45,37 s en dual-flujo con local3, tip3, selección CDEF conjunta, reutilización GDF y reducción de copias. Con dos sesiones fueron 42,33 y 25,36 s (+66,91 % frente a CPU con igual número de sesiones). Se conservaron los mismos bytes dentro de cada perfil. Tamaño +7,58 % frente al control segmentado y VMAF −0,273. El corte incrementó los bytes frente al vídeo continuo y la memoria comprometida disponible en el sistema cayó a 19 MiB en CPU y 109 MiB en el híbrido. Se descarta esta configuración para la película. Una sesión con LP 3 conservó los mismos archivos y dejó más de 13 000 MiB de margen durante el ensayo.

El planificador estima la memoria física y el compromiso de cada hijo desde el tamaño de imagen y el nivel de paralelismo. Actualiza ambos presupuestos con los máximos observados en los procesos. Antes de admitir otro reserva su coste estimado, el crecimiento pendiente de los activos y 2 GiB de margen en cada recurso. Son estimaciones y no garantizan que otras aplicaciones no consuman la memoria libre. Si falta margen espera a que termine el proceso más antiguo. No modifica el archivo de paginación ni la configuración del sistema.

Prueba con la protección activa en 3840 × 2160, tres segmentos de 16 cuadros y dos sesiones solicitadas. Se aplazaron dos aperturas, el máximo simultáneo fue uno y AVM decodificó 48 cuadros con CICP 9/16/9 de 10 bits, cero errores y tres indicaciones de masterización. La prueba pequeña de tres segmentos permitió dos sesiones sin aplazamientos y conservó los bytes al cambiar la concurrencia. Pasaron las 12 pruebas de CTest.

## 2.49 · Decisiones por bloque con referencias reconstruidas

En dual y dual-flujo con TIP 1 o 3, VKCF_AV2_RECON=1 o 3 reutiliza la misma ejecución de av2_tip.comp. Cada grupo de 8 × 8 calcula el contraste de 64 pares de píxeles y clasifica el error de dos predicciones y su mezcla. Empaqueta tres indicadores en la palabra que ya devuelve la diferencia de referencias. La señal es aproximada. No reemplaza la interpolación normativa ni la reconstrucción final. El mapa de la tercera superficie del fotograma se publica solo con dimensiones compatibles y resultados completos. Los modos de búsqueda de centros usan esa superficie por separado.

En PD1, cada bloque inter de capas rápidas requiere el acuerdo de todos sus cuadrantes cubiertos. Las indicaciones acortan la búsqueda de movimiento, la lista inter y el refinamiento opcional. Los contadores recon_gpu.blocks, motion y refine representan bloques con señal, cambios de política de movimiento y extensiones del descarte de refinamiento, respectivamente. Solo la configuración 3 amplía los umbrales. Las auditorías 2 y 4 comprueban costes y señales con CPU, sin aplicar el mapa. La prueba 4 sobre action96 verificó 11 923 200 grupos sin diferencias y reprodujo el SHA-256 del perfil de control de 2.47. La muestra hdr48 no activó TIP. Pasaron las 12 pruebas de CTest, spirv-val y la validación Vulkan de sincronización del sondeo.

Una ronda corta de 96 fotogramas 4K a CRF 132, preset 5, LP 0. CPU SIMD tardó 70,12 s, dual-flujo-local3-tip3 40,27 s, su variante -recon1 38,52 s y -recon3 41,26 s. Con -recon1 se activó el mapa en 22 136 decisiones y cambió la política de movimiento en 559. Con -recon3 fueron 30 938 y 19 788. Ninguna amplió el descarte de refinamiento en esta muestra. Los perfiles nuevos alcanzaron 1,82× y 1,70×, +7,44 % y +7,33 % de bytes y pérdidas medias de 0,551 y 0,561 VMAF en la conversión a SDR 1080p. En -recon1 hubo 11 fotogramas con pérdida de al menos un punto. Ambas salidas conservaron los 96 fotogramas, CICP 9/16/9 de 10 bits y los metadatos de masterización. En -recon1 NVIDIA registró una media de 3,89 %, pico de 26 % y máximo de 168 MiB para el dispositivo. No se acredita una ventaja sostenida ni se alcanza el objetivo de tamaño.

El control anterior de 240 fotogramas sin el mapa a CRF 133 dio 154,05 s en CPU y 99,38 s en dual-flujo-local3-tip3, +55,02 % de velocidad, +6,75 % de bytes y −0,531 VMAF. Cambiar la referencia de CPU a 132 reduce la diferencia a +3,76 % de bytes y +43,75 % de velocidad, con −0,673 VMAF. Esa comparación adicional no sustituye la de igual CRF.

## 2.50 · Tamaño por capa temporal

VKCF_AV2_ACTIVITY=1 registra rate_trace al empaquetar cada imagen codificada, antes de reunir las unidades temporales. El informe acumula los bytes que SVT notifica al control de tasa por capa, los que pertenecen a referencias, el índice de cuantización base y la cantidad de imágenes con TIP habilitado. Los primeros 4096 registros individuales se guardan por sesión. El resto aporta solo a los totales por capa. Quedan fuera las cabeceras de IVF y los bytes que se añaden después de la medición. TIP habilitado no implica que se haya elegido en un bloque.

Para comparar perfiles de la misma fuente y configuración se usa `./benchmarks/av2-layers.ps1 -Cpu cpu.json -Gpu gpu.json`. Con `-Pictures` empareja las imágenes por orden de presentación, valida el tipo, capa y papel de referencia, y rechaza perfiles truncados. Sin esa opción se permiten resúmenes de secuencias largas y se señala si se comprobó cada pareja. El usuario debe proporcionar mediciones de la misma entrada. El script no comprueba la identidad del material fuente.

En action96 4K a CRF 132, dual-flujo-local3-tip3-recon1 y CPU SIMD reprodujeron los dos SHA-256 previos al perfilador. Se emparejaron las 96 imágenes. De los 33 266 bytes de diferencia, las 64 referencias aportaron 22 494 y las 32 imágenes sin uso posterior aportaron 10 772. En la capa 5 los dos promedios de índice de cuantización fueron 180 y el tamaño pasó de 40 468 a 51 240 bytes. Las capas 3, 4 y 5 reunieron 24 244 bytes adicionales. Esta asociación no establece la causa del exceso. Pasaron las 12 pruebas y se comprobó que alterar un total de capa invalida el análisis.

## 2.51 · SATD de predicciones temporales sin desplazamiento

La segunda escena de 2.50 con 240 fotogramas 4K a CRF 132 y recon1 dio 142,63 s en CPU y 95,94 s en la ruta híbrida, +48,67 % de rendimiento, +6,64 % de tamaño y −0,524 VMAF. La capa 5 sumó 56 622 de los 119 538 bytes extra. De las 240 imágenes, 48 perdieron al menos un punto en la comparación SDR. La decodificación HDR de 10 bits conservó las indicaciones de masterización y CICP 9/16/9.

Con TIP 1 o 3 y VKCF_AV2_RECON=5 o 7 se evalúan tres predicciones de luma sin desplazamiento sobre los planos reconstruidos, las dos referencias y su media. En cada grupo de 8 × 8, cuatro transformadas de Hadamard de 4 × 4 por predicción dan tres costes SATD. Se suman los valores absolutos, se divide entre dos redondeando hacia arriba y se satura a 65535. Los umbrales son 360 y 720. El shader devuelve las medidas y las máscaras en los bits altos de las palabras de coste existentes. El generador de candidatos solo interrumpe la expansión si coinciden todos los cuadrantes y ya existe un candidato de traslación simple con las referencias correctas y vector nulo. SVT conserva la decisión RD y la reconstrucción. La señal de mezcla es aproximada.

Los modos 6 y 8 auditan sin aplicar la política de reconstrucciones. Con 6 en action96 se contrastaron 35 769 600 costes SATD en 11 923 200 bloques contra una transformada separable en CPU. Cero diferencias y mismo SHA-256 que el control sin mapa. Pasaron spirv-val, las 12 pruebas de CTest y la validación Vulkan de sincronización del sondeo.

Una ronda de 96 fotogramas a CRF 132 y LP 0. CPU tardó 65,88 s y recon1 39,09 s. El perfil -recon5 acortó 11 218 listas de 19 826 consultas, tardó 42,20 s y obtuvo +56,12 % con +7,26 % de bytes y −0,545 VMAF. El perfil -recon7 acortó 16 622 de 29 630, tardó 38,81 s y obtuvo +69,77 % con +7,39 % de bytes y −0,548 VMAF. Ambos conservaron las 96 imágenes, 10 bits, CICP 9/16/9 y la masterización. Se mantienen como experimentos. Faltan repeticiones para atribuir una ganancia de tiempo.

## 2.52 · Asignación de bits por capa temporal a partir de decisiones Vulkan

Los perfiles experimentales -budget1 y -budget3 añaden una reducción de los votos inter de la malla de 16 × 16 y reutilizan el envío de búsqueda de movimiento. Se requiere dual o dual-flujo con -local1 o -local3. El shader usa los porcentajes de bloques con confianza inter y confianza alta. Una barrera de cómputo separa la escritura de la malla de su lectura. Cada mapa devuelve una palabra con tres incrementos de índice de cuantización y la confianza. El código de CPU verifica la decisión de cada fotograma a partir de las mismas votaciones. Los perfiles 2 y 4 auditan sin modificar el índice. La variable correspondiente es VKCF_AV2_BUDGET.

El perfil 1 propone cambios de 0 a 2 para referencias de la capa 3, de 0 a 3 para referencias superiores y de 0 a 6 para imágenes sin uso posterior. El 3 amplía estos límites a 3, 4 y 8. SVT aplica el cambio antes de calcular crominancia, lambda y segmentación. Se preservan las tres primeras capas, fotogramas intra, Q externos, topes de bitrate y sesiones de varias pasadas. El CRF solicitado permanece igual, pero los índices efectivos pueden variar. El informe budget_gpu registra la suma de los incrementos aplicados y rate_trace permite inspeccionar los índices finales de cada imagen. Las comparaciones deben publicar también calidad y tamaño.

En hdr48 4K a CRF 131 sin TIP, budget2 verificó 47 mapas y reprodujo el SHA-256 de dual-local3. Budget1 ajustó 29 de 32 imágenes elegibles y sumó 83 pasos de cuantización. Se decodificaron los 48 fotogramas con 10 bits, CICP 9/16/9 y metadatos de masterización. Frente a los 340 503 bytes y 94,551 VMAF del control CPU de 2.43, dual-local3 obtuvo 369 642 y 93,753 y budget1 dio 353 684 y 93,395. El tamaño de budget1 entra en el margen de +5 %, pero la pérdida de 1,155 VMAF excede el límite. Es una comparación de calidad con datos previos, sin conclusión de velocidad. Pasaron las 12 pruebas de CTest y spirv-val. No se activa por defecto.

## 2.53 · Predicción temporal por filas

En la comparación de 2.52 sobre action96 a CRF 132 los perfiles -budget1 y -budget3 aplicados a dual-flujo-local3-tip3-recon1 dieron 36,21 y 36,03 s frente a 62,00 s en CPU SIMD, +71,22 % y +72,06 %. El aumento de tamaño fue 2,68 % y 1,03 % y la pérdida media fue 0,727 y 0,772 puntos VMAF en la imagen SDR de 1080p. Perdieron al menos un punto 21 y 30 imágenes de las 96. Esta escena sí admitió el ajuste de tasa en promedio. La regresión en hdr48 impide usarlo como política universal.

VKCF_AV2_ROWS entre 2 y 8 en dual o dual-flujo reparte la construcción final de referencias TIP de 10 bits y 4:2:0 entre el trabajador SVT solicitante y un grupo de CPU persistente por sesión. El cómputo Vulkan anterior decide qué referencias generar. Cada trabajador usa sus propios búferes para interpolación y flujo óptico. Se publican los bordes después de la última fila. Si el tamaño de unidad o la asignación de memoria son incompatibles se conserva la ruta original. VKCF_AV2_ROWS_AUDIT=1 ejecuta además el control en serie y coteja cada muestra visible de los tres planos. CTest incluye dos clientes de la misma sesión y verifica que cada fila se procese una vez.

Una auditoría inicial con tip96 dio un fallo interno sin diferencias de muestras. No se identificó la causa y la ejecución se rechazó. El diagnóstico ahora registra función, línea y mensaje de la primera excepción y los contadores de TIP en caso de fallo. La repetición con cuatro trabajadores verificó 534 988 800 muestras de 43 referencias sin diferencias. Las huellas SHA-256 de la auditoría, el control en serie y la ejecución con seis trabajadores coincidieron. La muestra recortada a 48 imágenes no habilita TIP y queda fuera de esta medición.

Prueba de 96 fotogramas de 3840 × 2160, tramo final de scene240, preset 5, LP 0 y CRF 132. El híbrido con -budget1 pasó de 56,13 s a 51,49 s con -rows6. El tiempo de configuración de TIP bidireccional bajó de 9,49 a 2,67 s. CPU tardó 78,13 s. La ventaja fue 51,74 % con un aumento de 2,57 % de bytes y pérdida media de 0,491 VMAF. Hubo 16 imágenes con pérdida de al menos un punto. La salida conservó los 96 fotogramas, CICP 9/16/9, 10 bits y masterización. Se registraron 3,12 % de media, 21 % de pico y hasta 167 MiB en el dispositivo. Falta demostrar estabilidad sostenida.

## 2.54 · Sondeo Vulkan antes de la restauración de bucle

`VKCF_AV2_LR=1` añade un sondeo de luma de 10 bits en bloques de 16 × 16. Compara el error cuadrático de la reconstrucción tras CDEF con dos suavizados y un realce. Si la mejor reducción global no supera el 0,8 % y la suma de mejoras locales no supera el 4 %, señaliza RESTORE_NONE en todos los planos. En los demás casos SVT realiza su búsqueda completa. El modo 3 admite 2,5 % y 10 %. El modo 2 audita la variante 1 y el 4 audita la 3, sin alterar las decisiones nativas. Se activa explícitamente con el sufijo `-lr1` después de `-rows6`. No calcula los coeficientes Wiener definitivos ni estima los beneficios de croma.

La auditoría sobre tip96 coincidió con CPU en los 259 200 grupos de cuatro costes y reprodujo el vídeo de control byte a byte. De ocho imágenes candidatas propuso omitir cuatro. El codificador nativo usó restauración en las ocho. Estas divergencias son esperables por el uso de un estimador aproximado. Pasaron CTest (12), spirv-val y las comprobaciones de sincronización Vulkan. Cuando dos vídeos tienen la misma huella, el comparador recupera las métricas compartidas dentro de la ronda.

En una ronda 4K de 96 imágenes, CRF 132, CPU SIMD tardó 82,796 s, dual-flujo-local3-tip3-recon1-budget1-rows6 tardó 55,318 s y al añadir -lr1 tardó 49,028 s (1,689×). Omitió cinco búsquedas de ocho al cambiar las reconstrucciones de referencia. El tiempo de búsqueda registrado bajó de 2962 a 978 ms. El sondeo sumó 97,6 ms de anfitrión y 17,5 ms de GPU. No se puede atribuir la diferencia total de tiempo al filtro. El vídeo pesó 1 070 608 bytes (+2,22 %), con pérdida media de 0,525 VMAF sobre SDR mapeado y 19 imágenes con pérdida ≥1. Se verificaron 96 imágenes HDR10 de 10 bits, CICP 9/16/9 y masterización. Uso del dispositivo de 3,33 % de media, 26 % de pico y hasta 167 MiB. No supera el umbral de velocidad.

### Medición adicional de 2.54 con 240 imágenes

En scene240, CRF 132, una ronda de dual-flujo-local3-tip3-recon1-budget1-rows6-lr1 tardó 85,547 s frente a 145,749 s de CPU (1,704×), con 1 853 188 bytes (+2,88 %) y pérdida de 0,978 VMAF en SDR mapeado. De 240 imágenes, 122 perdieron al menos un punto, con hasta 31 seguidas y un máximo de 2,37. El decodificador confirmó 240 imágenes, 10 bits, CICP 9/16/9 y metadatos de masterización. GPU media 4,92 %, pico 35 %, memoria de dispositivo hasta 167 MiB. Las marcas Vulkan sumaron 4,134 s. El tramo tip96 pertenece a scene240 y no cuenta como segundo origen independiente.

## 2.55 · Cobertura por región para la primera pasada de particionado

`VKCF_AV2_MOSAIC=1` agrega en memoria compartida tres recuentos de confianza de 16 × 16 por región de 64 × 64 sin envíos nuevos. El anfitrión verifica cada palabra, incluidos los ceros en bordes parciales. En superbloques completos de referencia que SVT devolvería a la búsqueda inicial, el planificador puede elegir 32 × 32 para regiones con menos confianza y respetar la división de sus hermanas. En capa temporal 1 exige acuerdo de todas las regiones y un mínimo de votos de alta confianza. La capa base mantiene la ruta anterior. Modo 3 amplía la cobertura, 2 y 4 auditan sin sustituir decisiones. Se usa como sufijo final `-mosaic1` o `-mosaic3` tras un perfil dual con votos locales activos.

La auditoría de modo 4 revisó 193 800 regiones de tip96 sin diferencias y reprodujo el SHA-256 del control de 2.54. Se verificaron la compilación SPIR-V, 12 pruebas de CTest y la ejecución de av2_tip_test bajo la capa de validación con sincronización. La nueva comprobación de actividad del dispositivo en av2-compare exige telemetría de CPU disponible y media de GPU ≤5 % por ronda para contar como control limpio. Es un filtro experimental de interferencias, configurable con MaxCpuDeviceLoad.

`benchmarks/av2-layer-loss.ps1` cruza los costes por capa con los fotogramas presentados solo cuando los dos perfiles corresponden a la misma estructura y los números de imagen son consecutivos desde cero. En scene240 de 2.54 la capa 5 contiene las 112 imágenes no referenciadas, con un incremento medio de 5,52 en qindex y 74 de las 122 pérdidas de al menos un punto. La relación observada no establece causalidad.

En tip96, las variantes 1 y 3 evitaron 658 y 1624 búsquedas de PD0 adicionales, respectivamente. Frente al vídeo CPU aumentaron los bytes un 2,62 % y un 4,36 %, con pérdida media de 0,571 y 0,572 VMAF. El tiempo de PD1 acumulado por trabajadores aumentó de 82,2 a 107,3 s entre las dos variantes. Los tiempos de pared de 55,25 s y 62,92 s no acreditan una ganancia reproducible. Se excluye la ronda por actividad concurrente del dispositivo durante CPU (13,64 % de media). Ambas variantes quedan desactivadas por defecto.

## 2.56 · Cuantización de imágenes no referenciadas

La variante `-budget5` (VKCF_AV2_BUDGET=5) conserva los incrementos de qindex de las referencias del modo 1 y reduce los de las demás imágenes de 0/2/4/6 a 0/1/2/3. El mismo grupo de trabajo Vulkan calcula los tres valores y el anfitrión verifica la palabra completa. La variante 6 ejecuta el cálculo sin aplicar los cambios. En action96 el modo 6 verificó 95 mapas sin diferencias y reprodujo el SHA-256 del vídeo de control sin ajuste. Pasaron spirv-val y las 12 pruebas de CTest. Se mantiene desactivado por defecto hasta evaluar el impacto sobre calidad, tiempo y bytes.

### Resultado de 2.56

En scene240, el control SIMD tardó 132,558 s. Con budget1 y lr1 tardó 77,277 s (1,715×), con +2,88 % de bytes y pérdida media de 0,978 VMAF. La variante budget5 tardó 81,650 s (1,623×), con +3,88 % y −0,896 VMAF. Las imágenes con pérdida ≥1 bajaron de 122 a 106. El cambio se concentró en la capa 5, de 74 a 58. La racha más larga de 31 imágenes se mantuvo. Las otras capas no cambiaron de tamaño. Se verificaron los 240 fotogramas y los metadatos de color de budget5. Una ronda por perfil.

## 2.57 · Varianza de luminancia en el envío de TIP

En dual o dual-flujo con TIP y reconstrucción activos, `VKCF_AV2_MOMENTS=1` (sufijo final -moments1) calcula suma con signo y suma de cuadrados por grupo de 8 × 8 en las dos referencias reales. Reutiliza las lecturas de entrada y el envío de TIP. La tabla adicional contiene 16 bytes por grupo. Se valida la identidad de origen y referencia, las dimensiones, el paso de fila y el tipo de movimiento antes de usarla en la criba de SVT. Solo se aplica a traslaciones simples sin desplazamiento y sin herramientas extra. El resto usa la ruta normal. El modo 2 mantiene la predicción nativa y verifica cada coste consultado. Los predictores supervivientes se siguen generando en CPU.

Pasaron las 12 pruebas CTest, incluida la verificación de momentos con paso de fila irregular, valores extremos y búferes incompletos, spirv-val y la capa de validación Vulkan en av2_tip_test. Sobre tip96 se auditaron 14 221 varianzas de SVT sin diferencias. Los perfiles de auditoría, control y aplicación directa produjeron el mismo SHA-256. El modo directo evitó 10 927 predicciones (46 781 568 píxeles), transfiriendo 114 048 000 bytes de estadísticas en 55 imágenes. La ronda registró 62,038 s de CPU, 53,438 s en el control híbrido y 40,412 s en la variante directa (1,535× frente a CPU, +2,22 % de tamaño y −0,525 VMAF). Los tiempos globales varían incluso en etapas ajenas a la predicción. No se atribuye la diferencia de tiempos íntegramente a esta optimización.

## 2.58 · Estimación de la ganancia del movimiento afín

`VKCF_AV2_FIT=1` o `3` utiliza los 16 vectores de movimiento de bloques de 16 × 16 asociados a cada referencia de cada región completa de 64 × 64. El shader ajusta dos pendientes para cada componente del vector. Mide la energía que explican después de descontar la traslación media. Las coordenadas centradas −3, −1, 1, 3 hacen que los dos ejes sean ortogonales y permiten emplear enteros. También se limita el error total y la ganancia de dividir la región. El modo 3 permite un umbral más alto. La decisión sigue siendo una heurística sobre originales.

Se reutilizan siete bits libres de la máscara por referencia, sin otro envío. Para omitir una búsqueda opcional de deformación se exige una traslación disponible y una recomendación compatible en cada región. En predicciones compuestas deben cumplir ambas referencias. Las dos capas temporales más bajas y los bordes parciales conservan la ruta anterior. El sufijo final es `-fit1` o `-fit3`, después de `-moments1` si está activo. Los modos 2 y 4 comprueban el cálculo escalar y borran las marcas antes del consumo.

La auditoría 4K de modo 4 (tip96) verificó 1 221 660 decisiones y obtuvo 1 003 606 votos sin diferencias. Se reprodujo el mismo vídeo SHA-256 que el control y no se detectaron errores de validación en el registro. Pasaron las 12 pruebas de CTest y spirv-val.

`benchmarks/av2-md.ps1 -Profile <archivo.json> -Pass pd1 -Picture inter_picture -ByArea` desglosa los intervalos de md_encode_block de un diagnóstico con VKCF_AV2_DETAIL=1. Sin -ByArea agrega todos los tamaños. En las 217 630 llamadas medidas de PD1 inter en la auditoría, la preparación de movimiento representa el 23,89 %, la lista inicial el 37,69 %, el refinamiento el 6,67 %, la decisión RD final el 30,53 % y la publicación del ganador el 1,22 %. Los porcentajes se calculan sobre la suma de esas fases en los trabajadores. No equivalen a porcentajes de tiempo de pared.

En tip96 modo 3, con dual-flujo-local3-tip3-recon1-budget1-rows6-lr1-moments1, se omitieron otras 78 754 búsquedas (28 528 de pila, 40 780 refinamientos y 9446 compuestas). En esta ronda el control SIMD tardó 66,560 s, el híbrido sin el ajuste 53,470 s y con él 51,484 s, 1,293× respecto a CPU. Aumentó el tamaño el 2,47 % frente a CPU y la pérdida media de VMAF mapeado a SDR fue de 0,562, frente a 0,525 sin el ajuste. Se verificaron los 96 fotogramas HDR10 de 10 bits, CICP 9/16/9 y masterización. No alcanza la velocidad requerida.

Para repetir las mediciones se amplió la escena de acción a 240 imágenes a partir del segundo 3510. Se verificó el SHA-256 de los primeros 96 fotogramas decodificados frente a action96. Las pruebas largas de action240 y scene240 usan fuentes independientes y cambian el orden en la segunda ronda.

### Dos rondas de 2.58 en Shang-Chi UHD

Dos fragmentos de 240 fotogramas de la misma película, desde los segundos 3510 y 5700, con orden CPU/híbrido e híbrido/CPU. Se usó el perfil `dual-flujo-local3-tip3-recon1-budget5-rows6-lr1-moments1-fit3`, preset 5, CRF 132, LP 0 y arranque incluido. El denominador es SVT-AV2 SIMD sin despachos Vulkan y con uso de GPU registrado del 0 %. La medición incluye la entrada FFV1 y produce vídeo IVF. No mide el tiempo de una conversión completa con audio.

| Escena | CPU en s | Híbrido en s | Peor par | Tasa conjunta | Bytes | Pérdida media VMAF |
| --- | --- | --- | --- | --- | --- | --- |
| Acción | 110,76 / 191,71 | 69,57 / 78,32 | 1,592× | 2,045× | +4,30 % | 0,680 |
| Segunda | 130,24 / 123,91 | 74,26 / 85,93 | 1,442× | 1,587× | +3,88 % | 0,870 |

Las dos rutas repitieron su SHA-256 por escena. El tiempo de pared de las cuatro rondas suma 556,624 s en CPU y 308,077 s en híbrido (1,807×). La variación de 1,73× entre las pasadas de CPU de acción eleva el cociente conjunto. Los mejores tiempos de cada ruta dan 1,592× y 1,669× respectivamente. El criterio de 2× en cada par sigue sin cumplirse. La GPU registró medias de 5,6 a 6,8 % por pasada híbrida y un máximo de 43 % para el dispositivo. VMAF se midió tras mapear a SDR 1080p. Las pérdidas de al menos un punto afectaron a 50 y 102 imágenes de las 240, respectivamente, con rachas máximas de 12 y 23. El decodificador comprobó los 240 fotogramas de cada salida acelerada, 10 bits, CICP 9/16/9 limitado y los metadatos de masterización, sin errores.

## 2.59 · Reutilización del error de predicción en la decisión final

En dual y dual-flujo, `VKCF_AV2_RD=1` o el sufijo `-rd1` habilita tres cambios en av2_full_loop_core para luminancia y árbol compartido de 10 bits. Una predicción inter simple de desplazamiento cero puede recuperar su suma de errores al cuadrado desde el mapa de momentos de dos referencias reconstruidas. Se comprueban la identidad y geometría de la referencia, el origen de la fuente y la ausencia de herramientas adicionales. La suma se usa sin normalizar. El cálculo de croma sigue en SVT.

Cuando el bloque inter no tiene coeficientes, la reconstrucción coincide con la predicción y se evita la segunda lectura. Para intra se conserva la distorsión reconstruida y se omite la lectura del predictor que no necesita el cálculo de coste. El contador de píxeles mide lecturas de luma evitadas, incluidas varias pasadas sobre el mismo bloque. `-rd2` compara la estimación con las funciones nativas y no evita lecturas. Las decisiones de tasa, transformación, cuantización y codificación de entropía siguen en SVT.

Auditoría sobre tip96, CRF 132, base `dual-flujo-local3-tip3-recon1-budget1-rows6-lr1-moments1-fit3`, con RD2 y el plan en modo de auditoría. Coincidieron 602 errores de predicción de GPU y 70 655 bloques sin residuo. Se contaron 353 524 casos de intra. El SHA-256 fue idéntico al control de 2.58.

En ejecución directa, el control híbrido tardó 46,316 s y la variante RD1 39,725 s, frente a 72,931 s en CPU. El contador registró 977 025 664 lecturas de luminancia evitadas y el vídeo resultó idéntico byte a byte al control híbrido (SHA-256 5B396A5DB0F786C7B469E73A189404C0E60EADFA74423BCB3D89BAEAD42ED4C3). Se trata de una sola ronda corta, en una compilación que también contiene la opción de plan por región desactivada para estos dos perfiles. La variabilidad observada en CPU impide atribuir la diferencia de tiempo exclusivamente a las lecturas.

## 2.60 · Selección de esfuerzo por región en la segunda pasada

El shader de movimiento compara el SAD de cada región de 64 × 64 con la suma y el peor de sus 16 subbloques, y cuenta los votos de estabilidad, predicción inter y alta confianza. Calcula dos niveles de agresividad en cuatro bits de la palabra de cobertura que se transfiere en el mismo envío. Al cruzar varias regiones se aplica el mínimo. Las capas temporales inferiores, los bordes incompletos y las regiones sin recomendación retienen la búsqueda anterior. Los fotogramas de referencia tienen límites más conservadores.

La opción final `-plan1` o `-plan3` aplica la política normal o rápida en dual con local1 o local3. El primer nivel limita la búsqueda predictiva y herramientas opcionales. Los niveles 2 y 3 limitan a tres o dos candidatos la búsqueda inter opcional de cada clase tras procesar un candidato. El nivel 3 también limita la precisión de movimiento. Los contadores representan recomendaciones, que pueden solaparse con políticas previas. El comparador separa el cociente de tiempos acumulados, los mejores tiempos y la dispersión. El requisito de velocidad se aplica a cada par.

Los modos 2 y 4 verifican ambas puntuaciones con una implementación escalar, sin intervenir en la selección. En tip96 se verificaron 193 800 regiones sin diferencias y con idéntico SHA-256 al control. El modo 4 propuso 27 187, 36 699 y 20 750 bloques en los tres niveles, respectivamente. Pasaron spirv-val y 12 pruebas de CTest. La capa Vulkan de Khronos se cargó en la prueba de TIP, sin errores de sincronización registrados.

Prueba corta con tip96. El perfil RD1 tardó 39,725 s (1,836×, +2,47 % de bytes y −0,562 VMAF). Con plan3 se recomendaron 85 308 bloques y el tiempo fue de 40,662 s (1,794×, +8,69 % y −0,599 VMAF). Pasaron de 23 a 26 las imágenes con pérdida de al menos un punto. Se verificaron ambas salidas con 96 fotogramas, 10 bits, CICP 9/16/9 y metadatos de masterización sin errores. Se descarta plan3 para la conversión por exceso de tamaño. Sigue siendo un experimento desactivado por defecto.

## 2.61 · Predicción de subdivisiones con comprobación de coste

La opción `VKCF_AV2_SPLIT` (sufijo final `-split1` o `-split3`) usa cuatro invocaciones por región para contrastar el mejor SAD de cada bloque de 32 × 32 con la suma y el máximo de sus cuatro hijos de 16 × 16 entre todas las referencias disponibles. Los votos y una marca de validez ocupan cinco bits de la tabla de cobertura. Funciona con local1 o local3 independientemente de la reducción de candidatos de 2.60.

Solo se permite terminar una rama en PD1 tras evaluar un bloque inter sin dividir. Se conservan la validez de la partición, las restricciones normativas y las capas inferiores. Deben coincidir todos los cuadrantes cubiertos, la confianza de la región y un límite local sobre el coste RD medido por el codificador. El modo rápido admite un límite mayor en imágenes no referenciadas. Los modos 2 y 4 comprueban el mapa y registran las oportunidades sin recortar la búsqueda.

En tip96 la auditoría rápida verificó 193 800 regiones sin diferencias y encontró 19 cierres posibles en 108 consultas. Reprodujo el SHA-256 del control con RD1. Pasaron las 12 pruebas de CTest, spirv-val y la comprobación de sincronización Vulkan. En la aplicación directa el árbol cambió y se cerraron 17 ramas de 111 consultas, 10 con residuo, sumando 63 488 píxeles. El tiempo fue de 61,384 s para CPU, 42,709 s con RD1 y 39,201 s con RD1 y split3 (1,566×, +2,48 % de bytes y −0,530 VMAF). El decodificador verificó 96 fotogramas de 10 bits y metadatos de color y masterización. El alcance reducido y la dispersión de las rondas no permiten atribuir una aceleración sostenida al cambio.

## 2.62 · Búsqueda de TPL a medio píxel en Vulkan

En el modelo de dependencias temporales (TPL), el nivel 6 de SVT-AV2 se inicia con un único vector de movimiento por bloque y referencia. No depende de la elección de vectores de los vecinos. El modo `VKCF_AV2_TPL=1` o sufijo `-tpl1` procesa esa búsqueda con un grupo Vulkan por bloque de 16 × 16 y referencia. Se aplica solo a planos empaquetados de 10 bits, con interpolación de dos coeficientes, precisión de medio píxel, inicio entero y margen visible de un píxel. Los bordes, la búsqueda con múltiples inicios y las configuraciones incompatibles siguen en CPU.

El shader evalúa las 25 posiciones posibles de dos pasos de medio píxel, normaliza la varianza y reproduce el orden de sondeo y desempate de SVT. Publica un índice y un coste por bloque. Las tablas se crean antes de distribuir las tareas de cada imagen, comprueban plano, geometría y vector inicial al consumir y se liberan tras la barrera de TPL. No cambian la interpolación final, los coeficientes, la propagación de costes ni el empaquetado del vídeo.

En tip96 (4K, preset 5, CRF 132, LP 0, `dual-flujo-local3-tip3-recon1-budget1-rows6-lr1-moments1-fit3-rd1`), la auditoría `-tpl2` verificó 1 728 565 búsquedas sin diferencias con SVT. Se conservaron 2 770 419 búsquedas nativas. Tanto la auditoría como el modo directo reprodujeron el SHA-256 anterior. Se verificaron los 96 fotogramas de 10 bits, CICP 9/16/9 y metadatos de masterización. Pasaron spirv-val y 12 pruebas CTest. La prueba de TIP incluye una implementación escalar independiente, entradas con relleno, empates, extremos y vectores con signo, también ejecutada con la capa de validación de Vulkan.

Una ronda corta dio 76,945 s en CPU, 40,722 s en el híbrido RD1 y 51,438 s con TPL1 (1,496× frente a CPU, +2,47 % de tamaño y −0,562 VMAF mapeado a SDR). El shader consumió 117,8 ms de GPU y la preparación y ejecución de los lotes sumó 733,4 ms desde la entrada a la función C++, con 90 envíos y 4 141 886 400 bytes de entrada en 33 imágenes. El tiempo acumulado por los trabajadores de decisión de modos pasó de 82,48 a 116,78 s. No se puede atribuir el cambio de tiempo total exclusivamente a TPL. La opción sigue desactivada por defecto.

### 2.63 — Referencias TPL persistentes

Los modos experimentales `-tpl3` (directo) y `-tpl4` (auditoría) conservan planos originales en una caché LRU de memoria local Vulkan. La identidad incluye la vista, el POC y el paso. Se fijan las referencias del lote hasta la señal de finalización. El presupuesto y maxStorageBufferRange limitan la capacidad, con la ruta anterior disponible si no cabe. Los tests cubren reciclaje, bordes y empates.

En tip96 4K, 96 fotogramas, preset 5, CRF 132 y LP 0, la auditoría verificó 1 728 565 búsquedas sin discrepancias. Para 33 imágenes y 215 referencias hubo 200 aciertos, 48 cargas y 33 envíos frente a 90. Se reservaron 282 009 600 bytes en 17 ranuras. Las transferencias TPL bajaron de 4 141 886 400 a 824 126 400 bytes (−80,1 %). El tiempo acumulado dentro de las llamadas bajó de 914 a 477 ms en auditorías distintas.

En loop263 terminaron CPU (86,295 s) y TPL1 (50,323 s). El tercer proceso TPL3 falló en la tubería de entrada. La causa queda abierta y la ronda incompleta se excluye de la aceptación. La prueba reducida tipHD96 de 1920×1088 produjo el mismo SHA-256 con TPL1 y TPL3 y usó 1 030 510 080 y 207 459 840 bytes respectivamente. El tiempo total fue 17,97 y 18,29 s. La reducción de tráfico por sí sola no demuestra una mejora de velocidad.

### 2.64 — Predicción y coste final en Vulkan para la búsqueda TPL

`-tpl5` usa el coste SAD de la predicción AV2 de 10 bits tras refinar el vector. La misma unidad de trabajo reutiliza el plano de referencia, aplica EIGHTTAP_REGULAR a medio píxel en dos etapas con sus redondeos y devuelve el SAD normalizado junto con el índice. El codificador reconstruye solo el ganador de los candidatos compatibles. Conserva el camino nativo para el resto. `-tpl6` comprueba el vector, el coste y la regeneración del ganador contra SVT. Ambos son experimentales.

En tipHD96 (1920×1088) se comprobaron 420 311 búsquedas y costes, con 259 604 predictores ganadores y cero diferencias. Hubo 690 260 búsquedas por la ruta nativa. Los modos 3, 5 y 6 dieron el mismo SHA-256, E6181BB9F32994C2A206EA36607552CD15D398A0C82C887BCD3451D78FD32D10. En hd264, TPL3 tardó 18,579 s y TPL5 tardó 17,299 s. Son pasadas individuales. Se ejecutaron las 12 pruebas CTest y la validación de sincronización de Vulkan. El test de TPL incluye un filtro escalar independiente y el valor extremo del SAD de 10 bits.

El conversor conserva stderr del hijo al redirigir a archivo o tubería y recoge el pico de memoria comprometida del hijo y el margen de compromiso de Windows durante la alimentación. Un fallo de la tubería informa del código de salida, el error de Windows y los bytes enviados. Estas cifras de memoria corresponden al sistema y al proceso, no a VRAM.

Loop264 repitió tipHD96 con CPU SIMD (34,234 s), RD1 (21,200 s) y RD1 con TPL5 (18,301 s). Preset 5, LP 0 y CRF 132, una pasada por modo. En ambos híbridos el tamaño subió un 2,37 % y VMAF bajó 1,952 puntos al medir con mapeo SDR. Los tres vídeos pasaron la lectura de 96 imágenes y la comprobación de color PQ y masterización. El último modo alcanzó 1,871× y falló el límite de calidad. La medida es de diagnóstico por su resolución y duración. No se habilita como predeterminado.

### 2.65 — Capacidad opcional de SVT y medición de memoria

`VKCF_AV2_POOLS=1` omite la reserva de un minigop extra para CRF/CQP aleatorio de una vista con LP efectivo mayor que 3. Se mantienen los mínimos nativos, la ventana de análisis, los hilos y los cuatro trabajos de codificación. No se activa por defecto. El perfil `pools` toma la memoria privada del proceso justo antes de construir cada grupo. La diferencia entre una lectura y la siguiente estima su coste y puede incluir otras asignaciones. La última lectura se toma al finalizar el arranque. Las comparaciones entre escenas rechazan configuraciones de memoria distintas.

Prueba tipHD96 con preset 5, LP automático y CRF 132. El proceso de CPU mantuvo 42 trabajadores configurados y 6 de codificación. Las estructuras padre pasaron de 107 a 74. El ahorro medido al arrancar fue 778,3 MiB y en el pico 730,6 MiB (3895,4 a 3164,8). La salida CPU coincidió byte a byte con la nativa y TPL5 con la salida de 2.64. El verificador `benchmarks/av2-pools.ps1` exige misma concurrencia, mismo modo, reducción de las reservas e identidad de vídeo. Pasaron CTest, validación de sincronización y el rechazo de dos modos distintos. Los tiempos de estas pasadas individuales no se usan como prueba de velocidad.

### 2.66 — Referencias físicas por demanda

`VKCF_AV2_POOLS=2` añade inicialización diferida de reconstrucciones de 10 bits en la ruta de una vista sin reescalado. Todos los identificadores, contadores de usuarios y semáforos siguen a cargo de SVT. El gestor de imágenes construye los planos durante el primer préstamo exclusivo y reutiliza la instancia en los siguientes. Los objetos pendientes conservan una copia de la descripción y solo liberan su propia estructura al cerrar. El informe registra capacidad, altas, reutilizaciones y fallos. Una reserva fallida se notifica al canal de error del codificador. Falta probar la inyección de fallos de asignación.

Con una secuencia de 192 imágenes a 642×362, CRF 132 y LP automático, se usaron 14 de 42 reservas y hubo 98 reutilizaciones en los dos modos. La memoria máxima del hijo bajó de 890 a 617 MiB en CPU y de 1166 a 851 MiB en híbrido respecto al modo nativo de memoria. Cada salida fue idéntica a su control. Esta resolución no activa el shader TPL por su alineación. CTest pasó las 12 pruebas y la validación Vulkan de sincronización.

En loop266, tipHD96, la salida CPU coincidió con loop264 y también la híbrida TPL5 con su propio control. Se usaron 10 de 42 reservas y hubo 54 reutilizaciones por proceso. El pico de memoria comprometida del híbrido pasó de 4168 a 2837 MiB. Hubo 420 311 costes TPL procesados en Vulkan. CPU 26,568 s, híbrido 16,415 s (1,619×), +2,37 % de tamaño y −1,952 VMAF. La prueba reducida queda fuera de la aceptación.

El banco admite `-MinFreeCommitMiB` y `-MinFreeRamMiB`. Si falta margen antes de una pasada, escribe memory-incomplete.json y el comparador descarta la serie. Se verificó el rechazo con un umbral inalcanzable antes de generar vídeo. La telemetría incorpora los mínimos de RAM y de memoria comprometible durante toda la pasada, incluido el drenaje.

### 2.67 — TPL de 32×32 con varios puntos de partida

En `-tpl7` (directo) y `-tpl8` (auditoría), la búsqueda entera de nivel 5 utiliza las mismas referencias residentes que la de 16×16. El shader usa cuatro posiciones por bloque para el vector del análisis previo, las propuestas superior e izquierda y el vector nulo. Se eliminan duplicados. Los vecinos reales dependen de decisiones previas. Cada candidato se acepta únicamente si coincide con uno calculado y conserva las direcciones, pasos y coordenadas de referencia. Los restantes se calculan en CPU. Solo se utiliza el SAD GPU del mejor candidato, manteniendo el desempate estricto de SVT. La varianza emplea un producto extendido sin depender de shaderInt64.

En tipHD96 se auditaron 765 913 búsquedas de 1 110 571, 604 065 SAD y 361 132 ganadores, sin diferencias. 345 602 búsquedas y 183 754 SAD adicionales corresponden a bloques de 32×32. Las pruebas escalares verifican el producto de sumas de 18 bits, señales extremas, índices fuera de imagen, relleno de fila y reciclaje de referencias. Pasaron el validador SPIR-V, las 12 pruebas CTest y la validación Vulkan de sincronización.

Loop267 con LP 0, CRF 132, preset 5 y POOLS=2 tardó 20,714 s en CPU, 15,763 s con TPL5 y 15,743 s con TPL7. Las dos salidas híbridas son idénticas entre sí y respecto a 2.64. La cobertura aumentó del 37,85 % al 68,97 %, los envíos TPL de 33 a 89 y las transferencias de 207 a 419 MB. El tiempo de las llamadas TPL pasó de 125 a 239 ms. La diferencia de 20 ms en el total no demuestra una ventaja incremental. GPU media del dispositivo 3,35 %, pico 20 %, máximo 341 MiB. El comparador rechazó la serie (1,316×, tamaño +2,37 %, VMAF −1,952 tras mapeo a SDR, resolución reducida y una sola pasada). El intento de 4K con la política de memoria 2 no alcanzó los 12 GiB de margen elegidos para la prueba y no se inició. No se promociona el perfil.

### 2.68 — Selección de candidatos con el mapa Vulkan y el coste observado

La captura detail268 registró 490 129 predicciones individuales de movimiento deformado u otros modos complejos en PD1 inter. El codificador descartó 427 923 tras calcular el predictor. `-gate1` y `-gate3` prueban una reducción de candidatos basada en el mapa local de Vulkan, las capas temporales y la distorsión de una traslación de la misma clase que ya superó el filtro rápido de SVT. Se protegen el primer superviviente, el croma separado, las zonas sin datos fiables, TIP y skip. Los modos pares 2 y 4 procesan los candidatos señalados y cuentan cuántos ganan al mejor coste provisional. El comparador rechaza las auditorías y el bucle exige que cada auditoría coincida con su control.

Loop268, tipHD96, preset 5, CRF 132, LP automático, POOLS=2. El modo 4 conservó el vídeo del híbrido TPL7. De 28 909 propuestas, solo 34 eran candidatos deformados, el resto pares. SVT descartó 16 227 y 3265 mejoraron el mejor coste rápido de la clase. No se alcanzó el recorte buscado sobre la deformación. Pasaron las 12 pruebas y la validación de sincronización Vulkan.

| Modo | Segundos | Tamaño vs SIMD | Δ VMAF |
| --- | ---: | ---: | ---: |
| CPU | 23,944 | — | — |
| TPL7 | 16,628 | +2,37 % | −1,952 |
| Auditoría 4 | 13,487 | +2,37 % | −1,952 |
| Gate 3 | 13,142 | +2,74 % | −1,995 |
| Gate 1 | 13,912 | +2,44 % | −2,010 |

El modo de auditoría hizo el trabajo completo y ya tardó menos que el control. La dispersión impide atribuir la ganancia al nuevo filtro. La pérdida medida sobre SDR en 1080p excedió un punto en los perfiles híbridos. Permanecen desactivados por defecto.

## 2.69 — Memoria de dos imágenes simultáneas y control de resolución

VKCF_AV2_POOLS=3 es un diagnóstico opcional de memoria. Aplica la política 2 y permite dos imágenes simultáneas en el bucle cerrado antes de dimensionar colas y trabajadores. La opción -TwoPictures de av2-pools.ps1 exige cuatro imágenes en el control, dos en el ensayo y vídeo idéntico. El verificador habitual rechaza este cambio de concurrencia. av2-compare.ps1 lee las dimensiones de cada cabecera DKIF AV02, exige que coincidan y limita la aceptación a 3840×2160, LP automático y políticas 0 a 2.

Con tipHD96, 1920×1088 a 10 bits, preset 5, CRF 132, LP 0, se mantuvieron los hashes de CPU y de TPL7 frente a sus respectivos controles. El pico de memoria comprometida del proceso de CPU bajó de 3895,4 a 2053,6 MiB. El híbrido usó 2480,6 MiB, materializó 10 de 42 referencias y reutilizó 54 veces las ya preparadas. Estas cifras son de memoria del proceso, no de VRAM. La prueba de dos imágenes queda excluida del objetivo de rendimiento.

En la serie de calidad con política 2, desactivar el ajuste de bits llevó el exceso de tamaño al 6,20 % con pérdida media de 1,274 VMAF. Con budget5, el tamaño subió un 3,32 % y la pérdida fue de 1,746. En la capa 5 la pérdida media pasó de 2,83 con budget1 a 1,35 sin ajuste. Aun igualando el cuantizador de esa capa queda una diferencia que investigar. Mediciones tras convertir a SDR 1080p sobre la muestra reducida.

## 2.70 — Diagnóstico con mini-GOP de 16

La opción --mini-gop 16 envía hierarchical-levels=4 al SVT-AV2 de FFmpeg. El valor predeterminado sigue siendo el de SVT. El banco admite -MiniGop16, comprueba la configuración anunciada por el codificador y el perfil del proceso, y separa esas medidas del objetivo de duplicar la velocidad con parámetros nativos. El límite de referencias y las distancias de predicción pueden cambiar. Una comparación directa contra el control predeterminado de 32 mezclaría esos efectos.

En tipHD96, política 3, preset 5, CRF 132 y LP automático, CPU SIMD tardó 29,042 s y el perfil híbrido TPL7 tardó 17,520 s. El aumento de rendimiento fue 65,8 %, el tamaño subió 3,66 % y la pérdida media fue de 1,683 puntos VMAF en SDR 1080p. El pico de memoria comprometida del proceso de CPU fue 1637,6 MiB y el híbrido llegó a 2050,6 MiB. La reserva de estructuras de imagen padre bajó de 74 a 42. Esta ronda exploratoria no cumple el criterio de calidad. Pasaron las 12 pruebas y la validación de sincronización en la prueba de TIP. Se verificó el rechazo de --mini-gop 8 y la lectura de los resultados anteriores sin esa opción.

## 2.71 — Reutilización de muestras temporales de 10 bits

La búsqueda entera usa los ocho bits superiores del bloque actual. La búsqueda a medio píxel reutiliza las 64 muestras completas de la misma memoria compartida. Se desenrolla el recorrido de costes enteros y se agrupan cuatro muestras en el fraccionario. El shader conserva las posiciones, redondeos, desempates y extensión de los bordes. Se descartó guardar también la ventana de referencia completa porque sus cuatro variantes fueron más lentas.

El objetivo CMake av2_temporal_bench admite varios SPIR-V locales de confianza compilados con glslc --target-env=vulkan1.1 -O. El primero es el control. Genera una imagen sintética UHD 10 bits con tres referencias, verifica todas las muestras y vectores del primer recorrido, descarta dos calentamientos y alterna el orden de doce mediciones por variante en el mismo dispositivo. El tiempo de GPU no incluye transferencias de CPU. En cuatro series las medianas del filtro pasaron de 10,896 / 10,586 / 11,466 / 9,687 ms a 8,499 / 8,442 / 8,730 / 8,383 ms en la RTX 5070 Laptop.

En tipHD96 con política 3 y TPL7, el acumulado de GPU de doce filtros pasó de 36,824 a 26,622 ms. El tiempo total pasó de 18,502 a 19,909 s entre dos pasadas sin aislar el resto de la carga. La llamada completa del filtro incluyendo preparación pasó de 221 a 334 ms. El vídeo de 493349 bytes conservó la huella del anterior y 149318 vectores fraccionarios. No queda demostrada una mejora total. La comparación de calidad manteniendo el filtro temporal SVT con el resto de decisiones híbridas mostró −1,822 puntos frente a −1,952 con el temporal Vulkan. Ambas superan la pérdida admitida en esta escena reducida.

La nueva prueba av2_temporal contrasta 92000 vectores y muestras en total con el cálculo escalar en bloques parciales, planos con paso ampliado y entre una y cuatro referencias. Pasaron las 13 pruebas, spirv-val y la validación de sincronización sobre el nuevo caso.

## 2.72 — Control de filtros de la capa superior

En dual y dual-flujo, VKCF_AV2_RESTORE=1 conserva GDF en las imágenes de la capa superior, 2 permite CDEF con búsqueda de nivel 7, y 3 permite ambos. El 4 conserva los niveles originales de SVT en las imágenes sujetas a la simplificación de filtros, incluidos los ajustes de Wiener y CCSO. La evaluación posterior sigue usando las demás aceleraciones del perfil. Los valores explícitos del usuario y de la secuencia prevalecen. El banco acepta -restore1 a -restore4 como último sufijo. El perfil registra cuántas imágenes recibieron la política. En la primera prueba la comprobación rechazó el perfil al encontrar cero imágenes. La versión corregida consulta el modo de sesión antes de la publicación del mapa de búsqueda. El banco de calibración conserva también el mini-GOP del control.

Prueba reducida tipHD96, 1920×1088, LP 0, preset 5, CRF 132, POOLS=3, TPL7 y budget1. Una pasada por configuración, sin atribuir diferencias de tiempo a una sola opción. El control CPU tardó 30,287 s y obtuvo 90,145 VMAF después del mapeo a SDR 1080p.

| Filtros | Tiempo en s | Despachos CDEF / GDF | Tamaño vs CPU | Pérdida media VMAF | Imágenes con pérdida ≥1 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Habitual | 21,060 | 48 / 48 | +2,37 % | 1,952 | 73 |
| GDF | 18,255 | 48 / 96 | +2,52 % | 1,942 | 73 |
| CDEF | 18,497 | 96 / 48 | +2,58 % | 2,252 | 77 |
| Ambos | 19,543 | 96 / 96 | +2,66 % | 2,261 | 76 |
| Niveles de SVT | 18,633 | 96 / 96 | +2,68 % | 2,229 | 78 |

Las seis salidas decodificaron 96 imágenes con CICP 9/16/9, rango limitado, 10 bits y la masterización esperada. Ambos controles reprodujeron sus huellas previas. Las 48 imágenes de capa superior activaron las opciones 1 a 3. El perfil 4 afectó a 84 imágenes. Los 32 fotogramas sin uso posterior en la capa 5 perdieron 2,83 puntos con el perfil habitual y 3,45 al recuperar CDEF. Ninguna variante alcanza la calidad exigida en este diagnóstico. Las 13 pruebas pasaron y se conserva la configuración anterior por defecto.

## 2.73 — Filtro temporal sobre imágenes 4K reales

av2_temporal_bench --yuv420p10le anterior.spv nuevo.spv lee por entrada estándar exactamente cuatro imágenes consecutivas de 3840×2160 a 10 bits. Se filtra la segunda con las otras tres como referencias. En PowerShell 7.4 o posterior se puede conectar FFmpeg con -frames:v 4 -pix_fmt yuv420p10le -f rawvideo - directamente al ejecutable. Sin la opción de entrada se mantiene el ensayo sintético. Se verificó el rechazo de una entrada truncada.

Comparación del shader de 1309fed con ed0359a en dos fragmentos UHD de Shang-Chi. Por cada posición se descartaron dos ejecuciones iniciales y se alternó el orden durante doce mediciones por variante. Cada fila recoge medianas en milisegundos. Se cotejaron todas las muestras filtradas de los tres planos y los costes y vectores de las tres referencias. Las seis posiciones dieron resultados idénticos. La medición de la llamada incluye empaquetado, envío, espera, copias de salida y recuento de vectores. La decodificación, la generación inicial de planos y la compilación de shaders quedan fuera.

| Fragmento | Posición solicitada | GPU anterior | GPU nueva | Llamada anterior | Llamada nueva |
| --- | ---: | ---: | ---: | ---: | ---: |
| tip96 | 0 | 9,350 | 8,053 | 17,975 | 16,582 |
| tip96 | 44 | 9,192 | 8,035 | 17,615 | 16,640 |
| tip96 | 88 | 9,186 | 8,015 | 17,871 | 16,443 |
| action96 | 0 | 10,800 | 9,607 | 19,307 | 18,254 |
| action96 | 44 | 10,122 | 9,071 | 18,782 | 17,628 |
| action96 | 88 | 9,150 | 8,045 | 17,754 | 16,811 |

La media de las medianas de GPU bajó de 9,633 a 8,471 ms (−12,1 %). La llamada completa bajó de 18,217 a 17,059 ms (−6,4 %). Quedan unos 8,6 ms por llamada fuera del intervalo medido por las marcas de GPU. Este experimento aísla el filtro y no es una comparación del codificador completo frente a SIMD.

## 2.74 — Aislar decisiones de partición y búsqueda

VKCF_AV2_REVIEW o el último sufijo -reviewN activa una intervención por sesión en los perfiles dual y dual-flujo. El valor 1 deja el primer árbol de particiones a SVT, 2 evita reducir la lista de la segunda etapa a un solo candidato, 3 conserva la búsqueda predictiva y el refinamiento fraccionario estándar, 4 conserva las clases intra y 5 evita la poda adicional de referencias. El 6 combina estas cinco intervenciones. Siguen activas las demás decisiones del perfil. Los contadores por capa indican llamadas intervenidas, que no equivalen a búsquedas ahorradas. El verificador exige actividad y cero descartes en cada camino restaurado. Rechazó cinco trazas con recuentos alterados. Los controles quedan fuera del resultado de aceptación y de la calibración de tasa.

Una ronda de tipHD96 (1920×1088, 96 imágenes, preset 5, LP 0, CRF 132, política 3, TPL7 y budget1). CPU SIMD 22,752 s. Pérdida VMAF en SDR 1080p respecto de la salida CPU. La variación de carga y el orden de las pruebas impiden atribuir diferencias de velocidad a cada intervención.

| Control | Segundos | Tamaño vs CPU | Pérdida media | Pérdida en capa 5 |
| --- | ---: | ---: | ---: | ---: |
| Híbrido | 15,289 | +2,37 % | 1,952 | 2,826 |
| Árbol inicial | 14,605 | +0,34 % | 1,228 | 1,767 |
| Lista de candidatos | 13,588 | +1,75 % | 1,933 | 2,678 |
| Refinamiento y movimiento predictivo | 13,584 | +1,86 % | 1,810 | 2,652 |
| Clases intra | 13,688 | +1,62 % | 2,016 | 2,900 |
| Referencias | 13,663 | +2,34 % | 1,949 | 2,772 |
| Las cinco | 16,829 | −1,36 % | 1,132 | 1,547 |

La sustitución del árbol inicial fue la intervención individual con mayor diferencia de calidad. Cambiar las cinco decisiones recuperó 0,820 puntos frente a los 0,724 de esa intervención. Sus efectos no son aditivos. Pasaron las 13 pruebas de CTest y la comprobación de sincronización del filtro temporal.

## 2.75. Coherencia espacial de los árboles PD0

La opción VKCF_AV2_COHERENCE en dual y dual-flujo conserva el algoritmo base con 0. El sufijo -cohere1 exige el mismo vector en las cuatro regiones de 64 para unirlas en 128. Con -cohere2 también exige la misma referencia. Con -cohere3 se priorizan cuatro bloques de 32 si la reducción SAD supera 512 más un dieciseisavo del coste de 64. Los costes están ya en el shader. Se mantienen los envíos y las lecturas de resultados. Las cifras de regiones describen predicciones previas a la decisión final de SVT.

Pasaron las 14 pruebas, el control de sincronización en av2_coherence_test y la validación de SPIR-V. Se contrastaron 8160 registros de movimiento y 900 entradas del árbol frente a C++ con dos referencias, bordes parciales y cambio de dirección. Una alteración de la cobertura se rechazó. El vídeo con la opción desactivada y el control CPU conservaron los hashes de 2.74.

Prueba tipHD96 de 1920×1088 a 10 bits, 96 fotogramas, LP 0, POOLS 3, preset 5, CRF 132, TPL 7. Cada grupo tiene un control SIMD independiente. Se registró el VMAF tras el mapeo de tonos a 1080p. Los ocho archivos se decodificaron con 96 imágenes, 10 bits, 9/16/9, rango limitado y MDCV correcto. Una pasada por perfil.

| Serie | Coherencia | Presupuesto | CPU s | Híbrido s | Velocidad | Tamaño | Pérdida VMAF | Uniones de 128 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 275 parcial | 0 | 1 | 28,063 | 16,041 | 1,749× | +2,37 % | 1,952 | 5718 |
| 275 parcial | 1 | 1 | 28,063 | 16,263 | 1,726× | +1,98 % | 1,82 | 388 |
| 275 parcial | 2 | 1 | 28,063 | 19,757 | 1,420× | +2,04 % | 1,83 | 336 |
| 275b | 3 | 1 | 25,165 | 20,055 | 1,255× | +2,96 % | 1,735 | 319 |
| 275b | 3 | 5 | 25,165 | 16,647 | 1,512× | +3,80 % | 1,541 | 319 |
| 275b | 3 | 0 | 25,165 | 16,807 | 1,497× | +6,55 % | 0,977 | 319 |

El primer grupo se interrumpió con 3838 MiB disponibles de los 3900 MiB de compromiso mínimos. Se conservaron los archivos y la marca de serie incompleta. El segundo grupo se ejecutó íntegro con su propia CPU. La alternativa de mayor calidad todavía excede el objetivo de tamaño. Las cifras son diagnósticas y no acreditan la meta de 4K.

## 2.76. Espera por memoria antes de cada medición

El parámetro opcional -MemoryWaitSeconds permite esperar hasta 3600 segundos a que se cumplan ambos umbrales. Por defecto la espera es cero. Se registra admissionMs antes de iniciar telemetría y se mantienen la comprobación final de memoria y las exclusiones de series incompletas. El control negativo con un umbral imposible de 1 TiB se detuvo sin iniciar el codificador con dos plazos, 0 y 2 segundos. Las esperas registradas fueron 0 y 2002 ms.

En loop276 se usó el mismo clip reducido con 40 s de plazo y 4300 MiB de compromiso libre mínimo. Pasaron la comprobación temporal y la decodificación HDR10 de los tres archivos. Los tiempos previos fueron 10, 1 y 0 ms. El control CPU tardó 21,312 s. Con cohere1 sin ajuste de presupuesto se midieron 15,227 s, 1,400×, +5,75 % de tamaño y −1,151 VMAF. Al mantener en SVT la primera decisión de partición mediante review1 con presupuesto 5 se obtuvieron 14,159 s, 1,505×, +1,17 % y −1,046 VMAF. Ningún perfil cumple el conjunto de objetivos. La variación del control CPU entre series requiere cautela al comparar velocidades.

## 2.77. Búsqueda entera y reducción SAD en Vulkan

Se ensayaron once variantes de av2_open_me.comp respecto al shader de b421579. Se seleccionó la novena. Para los 64 vectores gruesos trabajan dos hilos por vector y para los 25 siguientes trabajan cuatro. La ventana compartida de referencia almacena 98 filas de 25 palabras. Se extienden los bordes por repetición. Cada hilo cuenta cuatro muestras por palabra para la búsqueda final y las sumas de cuatro hijos se reutilizan en los niveles de 16, 32 y 64. La memoria de la ventana también sirve para el análisis de pares, en un despacho distinto. Los arreglos compartidos suman 3776 palabras de 32 bits, 15 104 bytes. Se mantienen las reglas de desempate, el formato de 85 registros y el número de envíos.

El banco av2_open_me_bench recibe las rutas de dos o más SPIR-V locales compilados con glslc --target-env=vulkan1.1 -O. La opción --luma8 lee ocho planos consecutivos UHD de luminancia de ocho bits por entrada estándar. Se usa el cuarto como imagen actual. Las seis ventanas se extrajeron de tip96 y action96 con FFmpeg, extractplanes=y y escala de rango completo sin tramado. Por ventana se compara la tabla completa de 1 178 100 registros y sus mapas de decisiones en 14 repeticiones con orden alternado, incluidas dos de calentamiento. Se contrastan también 19 040 registros de la referencia con el cálculo C++ por ventana. Los tiempos son medianas en ms de las doce repeticiones medidas. La llamada incluye preparación de la entrada con referencias calientes, envío, espera y lectura de resultados. Se excluyen la decodificación, la validación y el resto del codificador.

| Fragmento | Posición solicitada | GPU anterior | GPU nueva | Llamada anterior | Llamada nueva |
| --- | ---: | ---: | ---: | ---: | ---: |
| tip96 | 0 | 3,5462 | 2,0110 | 8,7731 | 7,4726 |
| tip96 | 44 | 3,5392 | 1,9147 | 8,2826 | 6,6734 |
| tip96 | 88 | 3,4416 | 1,8793 | 7,7058 | 6,2346 |
| action96 | 0 | 3,4797 | 1,9687 | 8,7652 | 7,3410 |
| action96 | 44 | 3,3769 | 1,9331 | 8,0206 | 6,3396 |
| action96 | 88 | 3,3652 | 1,8907 | 7,9166 | 6,4551 |

Media de medianas en RTX 5070 Laptop con siete referencias. El tiempo de GPU pasó de 3,458 a 1,933 ms (−44,1 %) y la llamada completa de 8,244 a 6,753 ms (−18,1 %). Las seis ventanas coincidieron. Se verificaron los límites −19 y +15 en una única región de 64, las cuatro alineaciones de bytes, el SAD máximo y los empates. Pasaron las 14 pruebas CTest, la validación de sincronización Vulkan en av2_coherence_test y spirv-val.

En loop277 se repitieron los tres perfiles de loop276. Los tres vídeos coinciden byte por byte con sus respectivos controles. El total de GPU en OpenME para 95 imágenes pasó de 110,74 a 62,52 ms en cohere1 y de 105,12 a 59,61 ms en review1 con presupuesto 5. La duración de CPU base varió de 21,312 a 29,856 s entre series. La medición nueva del último perfil fue 19,569 s, 1,526×, +1,17 % de bytes y −1,046 VMAF en 1920×1088. No permite inferir una ventaja total de la optimización en UHD. En el par 4K anterior, OpenME acumuló 339 ms de GPU durante 50,323 s de codificación, lo cual limita el ahorro directo posible de este cambio.

## 2.78. Ranking de referencias por cuadrante y auditoría del ganador

En dual y dual-flujo, VKCF_AV2_RANK o el sufijo final -rankN añade un mapa de candidatos al despacho de sondeo fraccionario existente. Cuatro hilos comparan en paralelo los SAD de las referencias a 32×32 y 16×16. Cada byte del resultado indica qué referencias pierden frente a la mejor en un cuadrante. En los bordes parciales se publica cero. El consumo exige acuerdo de todos los cuadrantes que toca el bloque y dos predictores aceptados previamente en su clase. Quedan fuera bloques menores de 16 en algún eje, candidatos con skip, TIP y posiciones desde la 512 del arreglo rápido. Se usa una palabra de 32 bits por región de 64×64, 8160 bytes por imagen UHD. La opción está desactivada por defecto y es incompatible con gate.

Las políticas pares observan la decisión de SVT y comparan los mapas con un cálculo independiente C++. Las impares anteriores a cada una aplican el descarte. El modo 2 exige perder en los cuatro hijos y el 4 permite perder en tres. Los modos 6 y 8 conservan siempre las parejas mixtas. Ambos exigen además que un candidato aceptado sin marcar tenga error rápido de luma por píxel de hasta 1 o 4, respectivamente. El índice usado para contrastar el ganador procede del arreglo original de candidatos de la invocación. Se conserva entre la lista rápida y la decisión RD final de ese bloque. Una partición superior puede sustituirlo después. El verificador rechaza índices desconocidos, recuentos incoherentes, errores de GPU y auditorías que difieran del vídeo de control. El script benchmarks/av2-rank.ps1 agrupa por tipo de propuesta y opcionalmente por capa con -ByLayer.

Auditorías en tipHD96, 1920×1088, preset 5, CRF 132, LP 0, POOLS 3, TPL 7, presupuesto 5 y review1. Cada auditoría contrastó 48 450 regiones en 95 imágenes, sin diferencias de mapas. Los cuatro archivos de auditoría coinciden con el control híbrido de 487 602 bytes.

| Modo | Propuestas | Descartadas en la criba de SVT | Ganaron el bloque | Tasa de ganadores |
| ---: | ---: | ---: | ---: | ---: |
| 2 | 67 725 | 46 289 | 3162 | 4,67 % |
| 4 | 142 604 | 96 421 | 6618 | 4,64 % |
| 6 | 5240 | 3225 | 216 | 4,12 % |
| 8 | 16 433 | 11 298 | 782 | 4,76 % |

En el modo 4 se habrían perdido 3589 ganadores de parejas mixtas. La protección del modo 6 evita esa clase entera y reduce el número absoluto de ganadores expuestos. Los simples siguen aportando 208 de los 216 casos. No hubo propuestas clasificadas como deformaciones simples bajo estas condiciones.

En av2_open_me_bench --luma8 --rank se comparó el mismo SPIR-V con la máscara apagada y encendida en las seis ventanas UHD descritas en 2.77. El modo 8 produjo propuestas en 10 713 de las 12 240 regiones. Se verificaron las 12 240 palabras contra el cálculo C++, incluidas las filas parciales. El resto de la tabla y las decisiones coincidieron. El promedio de las medianas del tiempo de GPU fue 1,916 ms frente a 1,928 ms y el de la llamada completa fue 6,697 frente a 6,808 ms. Esta medida solo describe OpenME en imágenes UHD.

### Codificación del fragmento reducido

Se repitió el control híbrido dentro de loop278. Una sola ronda, tiempos con arranque. VMAF calculado a 1080p tras mapeo de tonos. El control CPU produjo 481 948 bytes y alcanzó 90,145466 VMAF.

| Configuración | Segundos | Relación frente a CPU | Evaluaciones omitidas por rank | Bytes frente a CPU | Pérdida VMAF |
| --- | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 22,629 | 1,000× | 0 | 0 % | 0 |
| Híbrido sin rank | 20,794 | 1,088× | 0 | +1,17 % | 1,046 |
| Auditoría 6 | 17,638 | 1,283× | 0 | +1,17 % | 1,046 |
| Auditoría 8 | 17,259 | 1,311× | 0 | +1,17 % | 1,046 |
| Descarte 5 | 16,996 | 1,331× | 5402 | +1,15 % | 1,062 |
| Descarte 7 | 16,380 | 1,381× | 16 482 | +1,31 % | 1,046 |

Al activar la poda pueden cambiar los candidatos posteriores y las particiones, de ahí las diferencias de recuento con las auditorías. Las auditorías sin poda también variaron en tiempo. La prueba de una pasada no aísla una ganancia atribuible al cambio. Los modos 5 y 7 se decodificaron con 96 cuadros, sin errores y con 10 bits, rango limitado, 9/16/9 y MDCV correcto. Las 14 pruebas CTest, la validación de sincronización y spirv-val pasaron. Se rechazaron seis perfiles alterados deliberadamente. Los controles de CPU e híbrido coinciden por SHA-256 con 2.77. Ninguna variante cumple el objetivo completo de calidad y velocidad. Pendiente de repetir en la ruta completa de 4K.

## 2.79. Almacenamiento temporal para la conversión completa 4K

VKCF_AV2_MAPPED=1 activa en Windows un almacén de imágenes por sesión. Se aplica a CPU y Vulkan con las mismas reglas. Afecta a los planos de imágenes, resultados de movimiento, estadísticas TPL, matrices de modos y coeficientes de tamaño fijo a partir de 128 KiB. Las cargas ordinarias siguen desactivándolo de forma predeterminada. La opción no cambia la cantidad de referencias, la profundidad del grupo de imágenes ni la cantidad de trabajadores.

Durante los constructores de SVT, incluida la construcción diferida de reconstrucciones, un puntero local al hilo identifica la sesión. El puntero previo se restaura al salir. Las vistas se crean en un volumen local fijo dentro de la carpeta temporal de Windows, mediante archivos nuevos de uso exclusivo, FILE_ATTRIBUTE_TEMPORARY y FILE_FLAG_DELETE_ON_CLOSE. Se usan secciones de al menos 256 MiB alineadas a 64 KiB y se conservan hasta cerrar SVT. El almacén admite hasta 12 GiB por sesión y comprueba que tras cada ampliación se mantendrían 4 GiB de espacio libre. Si el sistema no puede crear una sección se devuelve un error. No cambia el archivo de paginación del sistema.

La finalidad es reducir la memoria privada comprometida. Windows sigue necesitando RAM para páginas activas y puede escribir al disco bajo presión. El espacio de archivos reservado no mide la cantidad de escrituras. Los contadores de E/S del proceso incluyen la entrada y la salida y no contabilizan de forma aislada la paginación. Las comparaciones comprueban el mismo tipo de almacenamiento en ambas rutas y excluyen fallos y vistas pendientes. El verificador benchmarks/av2-storage.ps1 comprueba los informes y la identidad del vídeo entre dos configuraciones de almacenamiento. Debe recibir controles con las mismas opciones de entrada.

### Memoria en tipHD96

Comparación frente a loop267 de 2.67 con el mismo clip de 96 imágenes a 1920×1088, 10 bits, preset 5, CRF 132, LP 0, política de grupos 2, 42 trabajadores y 4 imágenes simultáneas. Esta comparación entre versiones mide capacidad y equivalencia de salida.

| Ruta | Pico de compromiso anterior en MiB | Pico con mapeo en MiB | Pico de RAM del proceso en MiB | Vídeo |
| --- | ---: | ---: | ---: | --- |
| SIMD | 2415,6 | 750,1 | 1808,0 | Idéntico |
| Híbrida TPL7 | 2782,0 | 1020,9 | 1999,9 | Idéntico |

En cada sesión se devolvieron las 679 asignaciones. También se verificó la devolución de 447 asignaciones en un ensayo de 192 imágenes a 642×362. Pasaron las 15 pruebas de CTest, incluida la de dos almacenes independientes con asignaciones concurrentes, alineamiento, límites y ceros iniciales. Pasó la validación de sincronización Vulkan en av2_coherence_test. El verificador rechazó seis trazas de almacenamiento alteradas.

### Conversión completa del fragmento UHD tip96

Se utilizó el perfil dual-flujo-local3-tip3-recon1-budget1-rows6-lr1-moments1-fit3-rd1-tpl7. En loop279 ejecutaron ambos motores una pasada de 96 fotogramas de 3840×2160, 10 bits, preset 5, CRF 132, LP automático, política 2 y almacenamiento mapeado. Se mantuvieron 110 trabajadores configurados y cuatro imágenes en paralelo. El control SIMD seleccionó AVX-512 ICL y registró actividad de GPU nula. Se midió el tiempo de pared desde la entrada FFV1 hasta el vídeo AV02 en IVF, con arranque y vaciado. Se excluyen audio y multiplexado final.

| Ruta | Segundos | fps | Bytes de vídeo | VMAF | Compromiso máximo MiB | RAM máxima MiB | Compromiso libre mínimo MiB |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| SIMD | 90,059 | 1,066 | 1 047 377 | 97,206 | 2400 | 6514 | 3510 |
| Híbrida TPL7 | 56,658 | 1,694 | 1 073 228 | 96,644 | 2709 | 6881 | 3372 |

El híbrido consiguió 1,5895× (+58,95 %), +2,47 % de bytes y −0,562 VMAF tras el mapeo de tonos a 1080p. La GPU registró 3,91 % medio, 44 % de pico y 438 MiB máximos del dispositivo. Se devolvieron las 783 asignaciones de CPU y las 781 del híbrido. Cada sesión reservó 7309 MiB de archivos temporales en 28 secciones. La decodificación independiente confirmó 96 imágenes en cada vídeo, 10 bits, rango limitado, 9/16/9 y el MDCV esperado. Los dos vídeos coincidieron por SHA-256 con sus equivalentes CPU y TPL1 de loop263. La prueba no satisface el criterio sostenido de dos rondas, dos escenas y 2× en cada par.

## 2.80. Diagnóstico de CDEF y análisis de residuos en Vulkan

### Referencia previa en 4K

loop279-action240 usa los mismos binarios y perfil TPL7 de la sección anterior, con 240 fotogramas por pasada. Se intercambió el orden de ejecución entre rondas. Los dos vídeos de cada ruta coinciden por SHA-256 y AVM mostró los 240 fotogramas de cada archivo distinto. El análisis de calidad se retomó desde los IVF guardados tras una interrupción. Los tiempos de codificación quedaron intactos.

| Ruta | Ronda 1 (s) | Ronda 2 (s) | fps conjuntos | Bytes de vídeo | PSNR 4K | VMAF SDR 1080p |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 116,409 | 123,371 | 2,002 | 996 057 | 51,819 | 98,166 |
| Híbrida TPL7 | 68,866 | 68,082 | 3,505 | 1 027 476 | 51,501 | 97,426 |

La razón entre tiempos acumulados fue 1,7509×, con mínimo de 1,6904×, +3,15 % de bytes y −0,740 VMAF. El tiempo de pared bajó un 42,9 %. La telemetría del dispositivo dio medias de 7,48 % y 6,77 % y picos de 42 % y 37 % en las pasadas híbridas, con un máximo de 438 MiB. Las marcas de tiempo Vulkan acumularon 4,367 y 4,487 s. Estas medidas cubren trabajos instrumentados del codificador y la telemetría mide toda la GPU. La primera pasada híbrida registró 31,66 s con decisiones de modo en curso, de los que 11,91 s fueron exclusivos de esta etapa según las tareas observadas.

En loop279-scene240, la CPU completó 240 imágenes en 232,229 s. Durante la pasada híbrida del 29 de diciembre de 2026 a las 02:11:59–02:12:03, Windows registró eventos 14 y 153 de nvlddmkm, incluidos Reset TDR y Restarting TDR. El primer error observado por VKCF fue ErrorDeviceLost en waitForFences dentro de vkcf_cdef_dispatch. El proceso devolvió error y no hay un par válido de esa escena. La espera identifica dónde se observó la pérdida del dispositivo. No determina el desencadenante. El equipo estaba en Silent al consultar el plan de energía. Las rondas previas carecen de registro continuo del plan.

### Protección de pruebas y franjas

av2-clock.ps1 consulta el GUID del plan activo al inicio, cada 250 ms y al terminar. Una transición invalida la serie. av2-compare.ps1 separa planes y rechaza mezclas de series antiguas y nuevas. Con -Nvidia, después de cada proceso, av2-loop.ps1 comprueba los eventos de pantalla 4101 y de NVIDIA 14 y 153 del intervalo. Ante un evento o un error al consultar el registro crea driver-invalid.json y detiene la serie. Se comprobó el detector con el intervalo real del incidente y un intervalo sin eventos. El código no modifica energía, ventiladores ni tiempos de recuperación de Windows.

VKCF_AV2_CDEF_ROWS admite entre 1 y 1024 filas de bloques de 8×8 por envío. Cero mantiene el envío por imagen. Las direcciones, los costes de luma y los de croma se calculan en la misma franja. Las lecturas del borde siguen usando el plano completo. La última franja admite una cantidad parcial de grupos. El procesador espera la señal de cada envío y publica los resultados al completar todas las franjas. Se registran las llamadas por imagen y los envíos reales por separado. Esta medida permite ensayar cargas más cortas, sin asumir que solucionará un TDR.

### Análisis de transformadas

VKCF_AV2_TX activa en dual y dual-flujo un análisis del residuo de la mejor referencia de movimiento entero en cada celda de 16×16. El shader de movimiento ejecuta 16 transformadas de Walsh 4×4 sobre muestras de preanálisis de 8 bits y utiliza tanto la suma de coeficientes AC absolutos como el pico por subbloque y el SAD. Dos palabras por región de 64×64 codifican la referencia y la confianza de 16 celdas. Los bordes sin cobertura, las imágenes sin espacio y las referencias inconsistentes conservan la decisión nativa. El mapa cabe antes de la palabra de presupuesto y se transfiere con la tabla de movimiento existente.

Los perfiles impares de -tx1 a -tx7 solicitan DCT en candidatos inter elegibles de capas altas en PD1. El nivel 1 exige confianza estricta, el 3 permite el segundo umbral, el 5 permite que cada celda coincida con una de las dos referencias de una predicción compuesta y el 7 extiende la restricción del particionado de transformadas a la confianza moderada. Los ajustes originales se restauran tras el candidato. Se mantienen los cálculos de predicción y reconstrucción, RDOQ y entropía de SVT. Los niveles pares auditan el mapa con un producto matricial independiente en C++, miden trabajo de los hilos y conservan la evaluación nativa. El valor predeterminado es cero.

### Ensayo de diagnóstico con Silent

En loop280, tipHD96 de 1920×1088, 96 imágenes, CRF 132, preset 5, LP automático y 31 filas por envío de CDEF, se completó una ronda.

| Ruta | s | fps | Bytes | VMAF tras mapeo a SDR |
| --- | ---: | ---: | ---: | ---: |
| CPU SIMD | 51,702 | 1,857 | 481 948 | 90,145 |
| Híbrida TPL7 | 20,962 | 4,580 | 493 349 | 88,194 |
| Auditoría TX8 | 43,662 | 2,199 | 493 349 | 88,194 |
| Híbrida TX7 | 24,370 | 3,939 | 494 079 | 88,238 |

CPU y TPL7 coinciden por SHA-256 con map279-cpu y map279-dual-flujo. CDEF realizó 240 envíos para 48 imágenes. TX8 conservó exactamente el vídeo de TPL7. Se verificaron 775 200 celdas en 95 imágenes con cero diferencias. De las 68 314 llamadas observadas en la última etapa RD de las capas seleccionadas, 7086 coincidieron con el mapa de referencias. Consumieron 808,24 de 13 947,96 ms acumulados por los trabajadores (5,79 %). Ninguna tenía activa la búsqueda de particiones de transformadas. TX7 restringió 6911 búsquedas de tipo de transformada. Fue más lento que TPL7 en la ronda y ambas variantes perdieron más de un punto VMAF respecto a CPU. La prueba sirve para diagnóstico y no acredita la meta UHD.

Pasaron las 15 pruebas de CTest y av2_coherence_test con validación de sincronización de Khronos. La prueba cubre siete referencias, permutación de ranuras, memoria insuficiente para el mapa opcional, filas y columnas incompletas, las tres categorías de confianza, la máscara de referencias y la palabra de presupuesto. Se rechazaron 14 alteraciones de tiempos, eventos o contadores. benchmarks/av2-tx-check.ps1 compara la auditoría con su control dentro de una misma serie.

### Comprobación corta UHD en Silent

En loop280-uhd se codificaron los 96 fotogramas 4K de tip96, con el mismo CRF, preset y configuración de memoria de loop279. Se desactivó TX y se eligieron 15 filas por envío de CDEF. El control AVX-512 tardó 123,621 s (0,777 fps) y el híbrido 79,469 s (1,208 fps). La mejora fue del 55,56 % en fotogramas por segundo, equivalente a un 35,72 % menos de tiempo. Cada salida coincide por SHA-256 con su equivalente de loop279. La diferencia de tamaño se mantiene en +2,47 % y la de VMAF con mapeo de tonos en −0,562.

Se enviaron 864 franjas para 48 imágenes. Con las 48 selecciones conjuntas hubo 912 mediciones en la categoría CDEF. El máximo instrumentado fue de 5,89 ms frente a 16,15 ms en loop279 y la suma de tiempos entre envío y señal fue de 635,60 ms frente a 487,26 ms. El perfil de energía anterior no se muestreaba, por lo que la diferencia entre series no aísla el efecto de las franjas. La GPU registró 2,95 % medio, 21 % de pico y 447 MiB máximos de dispositivo. Las 154 muestras de la ruta híbrida fueron legibles. En CPU solo se obtuvieron 61 de 134 lecturas válidas, todas al 0 %. La serie pasó sin eventos de recuperación detectados. Una ronda corta no demuestra estabilidad sostenida ni la meta de 2×.

### Repetición de la escena afectada en 4K

loop280-scene240 completó una ronda de 240 fotogramas en Silent el 29 de diciembre de 2026 con el mismo ejecutable y la misma configuración de loop280-uhd. Se aplicó CDEF en franjas de 15 filas. No se detectaron nuevos eventos de recuperación ni errores en la sesión. La salida SIMD coincide por SHA-256 con la de la serie interrumpida.

| Ruta | Tiempo (s) | fps | Bytes de vídeo | PSNR 4K | VMAF SDR 1080p |
| --- | ---: | ---: | ---: | ---: | ---: |
| CPU AVX-512 | 210,949 | 1,138 | 1 801 300 | 52,561 | 96,913 |
| Vulkan + CPU | 115,147 | 2,084 | 1 853 893 | 51,930 | 95,956 |

Se consiguieron 1,8320× (+83,20 % de rendimiento, −45,41 % de tiempo), con un incremento del 2,92 % de bytes y pérdida de 0,958 VMAF. Para duplicar la velocidad con este control haría falta reducir 9,67 s de la ruta híbrida. No se debe promediar este resultado con tip96 como si fueran escenas independientes, puesto que ambas muestras empiezan en el mismo punto. La prueba de acción se había completado con otra compilación.

Los 2070 envíos para 115 imágenes de CDEF se completaron. La categoría de medición incluye 115 selecciones conjuntas adicionales. Su máximo individual fue 6,21 ms. La suma de las marcas de GPU de todas las categorías fue 4,82 s. La telemetría de la RTX dio 4,80 % medio, 41 % de pico y 447 MiB máximos en 223 lecturas válidas. En CPU únicamente se pudieron leer 94 de las 230 muestras, todas al 0 %. Las decisiones de modo estuvieron activas 67,69 s y ocuparon 30,68 s en exclusiva entre las etapas instrumentadas. Es preferible trasladar más trabajo de selección de candidatos que reducir el tiempo de los envíos actuales.

La decodificación independiente mostró las 240 imágenes de ambas salidas. El verificador de color confirmó 10 bits, rango limitado, CICP 9/16/9, dos mensajes de metadatos MDCV coincidentes con el origen por vídeo y cero errores. La diferencia de calidad está a solo 0,042 puntos del límite del ensayo, que usa VMAF sobre imágenes convertidas a SDR de 1080p. El archivo de prueba contiene únicamente el vídeo en IVF. Se conserva el original de Shang-Chi y la conversión de la película sigue pendiente de una ventaja reproducible de 2×.

## 2.81. Predicción matricial intra en Vulkan

La prueba evalúa las seis matrices DIP de SVT-AV2 y sus transpuestas sobre siete cuadrículas alineadas. Los bloques son de 16×16, 32×32, 64×64, 16×32, 32×16, 32×64 y 64×32. El shader recibe los pesos del codificador en ejecución, forma 11 entradas a partir de los bordes de luma de preanálisis y mide la suma de diferencias absolutas en las 64 posiciones nativas de la matriz. Los pesos ocupan 8448 bytes. La tabla de clasificación usa una palabra de 32 bits por bloque. Los siete despachos comparten el envío y las superficies de la búsqueda de movimiento. Las imágenes recicladas invalidan la marca de disponibilidad antes del análisis.

Estos costes son aproximaciones a la decisión final de SVT. El preanálisis usa luma original de 8 bits, muestras anteriores a la interpolación y prolongación de bordes. El codificador usa vecinos reconstruidos y considera la señalización, la transformación y la cuantización. El filtro experimental actúa solo en la primera selección de PD1 de imágenes inter, con al menos un candidato previo. Se respetan los modos preservados por la caché, regiones intra, segmentos sin pérdidas, croma separado y bloques sin cobertura.

VKCF_AV2_DIP vale cero de forma predeterminada. En dual y dual-flujo los sufijos del banco de pruebas activan las siguientes variantes.

| Ensayo | Auditoría | Decisión propuesta |
| --- | --- | --- |
| -dip1 | -dip2 | Conservar las cuatro mejores, restringido a capas altas |
| -dip3 | -dip4 | Conservar las dos mejores, restringido a capas altas |
| -dip5 | -dip6 | Conservar la mejor en todas las capas elegibles |
| -dip7 | -dip8 | Como el anterior y suprimir DIP cuando la aproximación DC empata o gana |

Las auditorías comprueban la clasificación de todas las cuadrículas con un producto matricial escalar independiente y mantienen todas las opciones nativas. Guardan por capa temporal la cantidad de candidatos evaluados, exclusiones propuestas, descartes nativos y ganadores afectados. El ganador de una decisión de bloque puede quedar fuera del árbol definitivo. El banco de pruebas exige igualdad SHA-256 con el control de la misma ronda y excluye auditorías de los resultados de rendimiento aceptados. benchmarks/av2-dip-check.ps1 permite repetir la comprobación con -Directory, -Baseline y -Audit 6.

### Diagnóstico de 96 imágenes en Silent

Se usaron el mismo preset 5, LP automático, CRF 132 y TPL7 de la versión anterior. Se probó una ronda de tipHD96 con 31 filas de CDEF por envío. Los tiempos incluyen la entrada, la codificación y el vaciado del vídeo AV02.

| Variante | Segundos | fps | Bytes | VMAF tras mapeo a SDR |
| --- | ---: | ---: | ---: | ---: |
| CPU SIMD | 25,511 | 3,763 | 481 948 | 90,145 |
| TPL7 | 17,411 | 5,514 | 493 349 | 88,194 |
| DIP6 con verificación escalar | 30,082 | 3,191 | 493 349 | 88,194 |
| DIP3 | 19,714 | 4,870 | 494 332 | 88,137 |

DIP6 verificó 1 986 450 bloques sin diferencias y reprodujo el SHA-256 de TPL7. La propuesta de conservar solo la primera predicción habría descartado 11 141 de los 25 953 ganadores DIP. DIP3 omitió 513 160 de 615 792 predicciones elegibles. Tardó más que TPL7 y perdió 2,008 puntos VMAF frente a CPU en esa ronda. El coste acumulado en Vulkan de movimiento abierto, incluidas sus etapas adicionales, pasó de 48,20 ms con TPL7 a 141,67 ms con DIP3.

### Auditoría UHD

audit281-uhd utilizó tip96 con 15 filas de CDEF, DIP6 y VKCF_AV2_DETAIL=1. La salida coincide por SHA-256 con la ruta TPL7 de loop280-uhd. De 95 imágenes inter se comprobaron 7 854 600 entradas de la tabla, sin discrepancias. Se registraron 1 889 748 candidatos DIP en 157 479 decisiones de bloque. Conservar solo el primero habría excluido 25 243 de 57 292 ganadores DIP (44,06 %). Los candidatos que se proponía omitir consumieron 1209,08 ms de trabajadores, un 1,34 % de los 90 250,19 ms medidos en las decisiones PD1 de imágenes inter. Esta auditoría con doble cálculo no mide la velocidad de producción.

La selección inicial acumuló 33 316,95 ms de trabajadores. Los bloques de más de 1024 píxeles concentraron 25 889,96 ms (77,71 %). Entre las predicciones de una referencia, el grupo de movimiento deformado y otros modos complejos consumió 4891 ms y SVT descartó 700 750 de 797 251 candidatos al realizar la selección inicial. Las predicciones compuestas acumularon 7724 ms. Se priorizarán las decisiones sobre bloques grandes. DIP permanece desactivado en el perfil de conversión.

Pasaron 15 pruebas de CTest, la validación de sincronización de Khronos, spirv-val y la comprobación de 18 perfiles manipulados. Las pruebas sintéticas usan matrices independientes, empates, rectángulos, bordes, relleno y centinelas de memoria.


## 2.82. Comparación de pares a medio píxel en Vulkan

Los modos de prueba -rank9 a -rank12 reutilizan la palabra reservada a la clasificación de referencias. La GPU lee los vectores que eligió el análisis de movimiento después de una barrera de escritura a lectura. Interpola 256 muestras por referencia, comparte los resultados entre los hilos y contrasta hasta 21 medias de dos referencias con los predictores individuales. Se añade un despacho dentro del mismo envío. No se transfieren predicciones a la CPU ni se reserva memoria adicional para mapas.

Las regiones parciales y las de una sola referencia producen una máscara vacía. La regla exige un SAD individual mínimo de hasta 1536 en la región y unanimidad de todas las regiones cubiertas por el bloque. Se consideran bloques de más de 1024 píxeles con lados de al menos 16, candidatos de traslación compuesta en las clases inter 1 y 2 y al menos un superviviente previo de la clase. Se conservan TIP y skip. Se usan los píxeles originales del preanálisis, con precisión de 8 bits. La elección final de SVT usa referencias reconstruidas y costes de señalización.

| Ejecución | Auditoría | Condición del descarte propuesto |
| --- | --- | --- |
| -rank9 | -rank10 | El coste supera al mejor de los dos individuales y al mejor par en más del 12,5 % más 32. Cada componente de ambos vectores está a un píxel o menos del previsto. |
| -rank11 | -rank12 | El coste iguala o supera al mejor de los dos individuales y supera al mejor par en más del 6,25 % más 16. Se admite cualquier distancia entre vectores. |

En las auditorías el código escalar recalcula la máscara desde los planos y los vectores publicados. La identidad SHA-256 se compara con el mismo perfil sin el filtro. VKCF_AV2_DETAIL permite separar el tiempo de predicción compuesta entre skip, refinamiento de movimiento, otros movimientos, flujo óptico diferido y traslación fraccionaria o entera. La fila rank_proposed representa un subconjunto y se excluye de la suma.

### Auditoría rank12 en tip96

Se verificaron 193 800 regiones de 95 imágenes inter sin discrepancias. El vídeo coincidió con TPL7 de loop280-uhd. La auditoría de las selecciones iniciales de PD1 encontró los siguientes resultados sobre 1 167 989 candidatos compuestos.

| Coincidencia con el vector GPU | Propuestas de exclusión | Descartados por SVT en la primera selección | Ganadores de bloque |
| --- | ---: | ---: | ---: |
| Cercano | 83 | 46 | 2 |
| Distante | 18 346 | 12 401 | 904 |
| Cercano con refinamiento | 31 | 22 | 0 |
| Distante con refinamiento | 13 492 | 9 979 | 694 |
| Total | 31 952 | 22 448 | 1600 |

Los candidatos señalados acumularon 421,87 ms de trabajadores, el 0,51 % de los 82 772,27 ms de decisiones PD1 inter. El 5,01 % de las propuestas ganó su bloque, que aún puede perder en el árbol definitivo. La fase de predicción de los 192 451 compuestos con refinamiento y sin skip consumió 3688,51 de los 7177,06 ms de predicción compuesta. Se distingue así el coste de refinemv del coste de evaluar pares. Las cifras de trabajadores pueden solaparse, por lo que no equivalen a segundos ahorrados en la conversión.


### Comparación 4K de la versión 2.82

El ensayo loop282-uhd usó tip96, preset 5, CRF 132, LP automático, CDEF en grupos de 15 filas y el perfil Silent. Se hizo una ronda secuencial con la misma compilación y los mismos 96 fotogramas. La columna de VMAF corresponde al mapeo a SDR de 1080p.

| Ruta | Tiempo (s) | fps | Ventaja frente a CPU | Bytes | VMAF | PSNR (dB) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU AVX-512 ICL | 86,449 | 1,110 | Referencia | 1 047 377 | 97,206 | 52,205 |
| Vulkan y CPU, TPL7 | 54,629 | 1,757 | +58,25 % | 1 073 228 | 96,644 | 51,697 |
| TPL7 con rank11 | 56,022 | 1,714 | +54,31 % | 1 076 710 | 96,679 | 51,693 |

El perfil habitual redujo el tiempo en el 36,81 % y requeriría otros 11,405 s de ahorro para duplicar los fps de esta CPU. La RTX registró 3,75 % de uso medio con pico del 35 % en 104 muestras. Rank11 omitió 32 162 candidatos y tardó 1,393 s más. Registró 5,14 % medio y 50 % de pico en 109 muestras. Ambos perfiles llegaron a 448 MiB según la telemetría del dispositivo. El control CPU registró 0 % en las 36 de 95 muestras disponibles. Los tiempos GPU de la búsqueda abierta fueron 347,90 ms con TPL7 y 427,62 ms con rank11.

El verificador independiente decodificó 96 imágenes por salida sin errores y confirmó CICP 9/16/9, rango limitado, 10 bits y un mensaje MDCV coincidente por vídeo. La validación de sincronización de Khronos y las 15 pruebas de CTest pasaron. Las pruebas de datos rechazaron 40 perfiles inconsistentes. El perfilador se consulta con benchmarks/av2-md.ps1 -Compound -Profile y las propuestas con benchmarks/av2-rank.ps1 -Profile. La opción experimental permanece desactivada. La ronda corta no demuestra 2× sostenido y no habilita la conversión completa.


## 2.83. Sustitución de la búsqueda de refinamiento en SVT-AV2

El shader av2_refinemv.comp recibe los dos planos de luma reconstruida de 10 bits del análisis TIP. El despacho comparte el envío y los búferes de entrada con TIP. Cada grupo usa 128 hilos para preparar dos ventanas de 24×24 y comparar los 24 desplazamientos simétricos de radio dos. La región de referencia se extiende tres muestras a la izquierda y arriba, cuatro a la derecha y abajo. En la búsqueda se comparan las filas alternas de 20×20 muestras. Se aplica el desplazamiento de dos bits al SAD de cada candidato antes de desempatar. El resultado ocupa una palabra por bloque de 16×16, con coste mínimo, primer y último índice. Al invertir las referencias se escoge el simétrico del último índice empatado.

La integración en apply_mv_refinement conserva la decisión de salida anticipada, el coste del centro, la generación de predicciones, el tratamiento de croma y la selección posterior de SVT. El cálculo acelerado solo se acepta durante la predicción inter de 10 bits de un trabajador con un mapa válido del fotograma. Se exigen vectores enteros iguales en las dos referencias, posición alineada e interior, identidad de ambos planos, coincidencia de pasos de línea y de los píxeles de ambas ventanas completas. La posición de la tabla se invalida antes de reciclar cada imagen. Una vista local al hilo se instala mientras se ejecuta la predicción síncrona y se restaura al salir. Cada sesión posee la configuración, los contadores y su pipeline Vulkan.

El selector VKCF_AV2_RMV está desactivado de serie. Funciona con TIP, reconstrucciones y estadísticas de referencia activadas en los perfiles dual y dual-flujo. En av2-loop.ps1 el sufijo -rmv2 calcula también el resultado de referencia en CPU y lo compara con la tabla de GPU, manteniendo la elección de CPU. El sufijo -rmv1 omite la búsqueda SIMD de 24 costes en cada coincidencia exacta. Ambas pruebas requieren el vídeo de control sin sufijo en la misma ronda, idéntico por SHA-256. Los ensayos de auditoría se excluyen de la aceptación de rendimiento.

### Pruebas de corrección

El ensayo sintético cubre ventanas planas, diferencias de 1023, empates, patrones desplazados, inversión de referencias, paso de línea con relleno, mapas truncados y un centinela de escritura. Se comprobaron ambas políticas. Pasaron las 15 pruebas CTest, las comprobaciones de sincronización de Khronos y spirv-val. tests/av2_refinemv.ps1 rechazó 78 perfiles alterados.

En tip96 la primera auditoría comparó la ventana con cuatro píxeles de margen en todos los lados. Permitió 21 coincidencias. Después de aplicar la extensión asimétrica de SVT, la auditoría audit283b-uhd produjo la misma salida que la versión 2.82. Se comprobaron 6987 de 6987 búsquedas elegibles en 55 fotogramas con mapa, incluidas 1247 con orden invertido, sin diferencias de índice ni coste. El total de consultas en ese contexto fue 477 619. No se contabilizan las búsquedas de otras rutas ni las que terminaron en el centro antes de explorar vecinos.

### Resultado 4K en modo de ahorro

Se midió una ronda de 96 imágenes de tip96 en loop283-uhd, con LP automático, preset 5, CRF 132 y CDEF en grupos de 15 filas. Se usó VMAF tras mapeo de tonos a SDR de 1080p.

| Ruta | Tiempo (s) | fps | Ventaja frente a CPU | Bytes | VMAF |
| --- | ---: | ---: | ---: | ---: | ---: |
| CPU AVX-512 ICL | 106,179 | 0,904 | Referencia | 1 047 377 | 97,206 |
| TPL7 | 56,341 | 1,704 | +88,46 % | 1 073 228 | 96,644 |
| TPL7 con RMV1 | 63,788 | 1,505 | +66,46 % | 1 073 228 | 96,644 |

La CPU tardó 86,449 s en la ronda anterior de la misma muestra. TPL7 pasó de 54,629 a 56,341 s. El mayor porcentaje frente a la CPU de esta ronda no demuestra una aceleración de TPL7. La conversión de la película completa queda pendiente de validar 2× de forma sostenida.

RMV1 sustituyó efectivamente 6987 búsquedas de 24 candidatos. El vídeo resultante coincide por SHA-256 con TPL7 y con la auditoría. Tanto la salida CPU como la híbrida coinciden con los vídeos verificados en la versión 2.82, con CICP 9/16/9, rango limitado, 10 bits y MDCV de origen. La diferencia frente a CPU es de +2,47 % de tamaño y −0,562 VMAF.

La GPU calculó 41 783 280 SAD de candidatos para 1 740 970 posiciones interiores, y la CPU evitó 167 688 cálculos. Eso equivale a un 0,40 % del trabajo anticipado. La cobertura de las consultas fue del 1,46 %. El tiempo acumulado de GPU en TIP pasó de 298,81 a 457,42 ms. Esta diferencia solo explica una parte del aumento de 7,45 s de tiempo total. La RTX registró 4,13 % medio y 43 % de pico en 108 muestras con TPL7, y 3,36 % medio y 45 % de pico en 124 con RMV1. El máximo de memoria registrado fue 448 MiB en ambos. Solo se obtuvieron 46 de 114 lecturas del control CPU, todas al 0 %.

RMV1 se mantiene como opción experimental. Antes de calcular más posiciones interesa medir la distribución de vectores solicitados, su repetición y las causas de incompatibilidad. El script benchmarks/av2-refinemv.ps1 recibe los tres archivos IVF con -Baseline, -Audit y -Active y comprueba el vídeo, las dimensiones de la tabla y los recuentos de ambos modos.

## 2.84. Salida por coste central antes de generar ventanas

Los modos -rmv3 y -rmv4 aplican primero la prueba del centro de SVT en la RTX. Se suman las diferencias absolutas en las diez filas pares del bloque de 20×20. Tras desplazar dos bits por la precisión de 10 bits, al coste se le resta su octava parte redondeada hacia abajo. Si queda por debajo de 800, el shader publica el coste central y termina el grupo sin explorar los otros 24 desplazamientos. Para el resto de las posiciones mantiene la reducción y los desempates de 2.83. El despacho sigue dentro del envío TIP y cada posición ocupa una palabra de 32 bits.

RMV3 consume el centro solo con dos vectores nulos, bloque interior alineado de 16×16, mismas referencias y pasos de línea, sin escalado ni recorte relevante y sin un consumidor de las ventanas para flujo óptico. Conserva los vectores iniciales y el contador de subbloques, y actualiza el indicador de salida central. Si AV2 exige un movimiento distinto del centro se utiliza el buscador nativo. RMV4 compara el coste central propuesto con la ejecución de SVT y mantiene las decisiones de CPU. Los modos anteriores continúan disponibles.

Se añadieron casos de coste normalizado 913 y 914. El descuento entero los lleva respectivamente a 799 y 800, por lo que solo el primero debe terminar antes de tiempo. Pasaron las 15 pruebas CTest, la validación de sincronización de Khronos y spirv-val. El banco rechazó 196 perfiles alterados incluyendo cambios en los contadores de ventanas y salidas anticipadas.

### Auditoría 4K sobre tip96

La auditoría audit284-uhd comparó 18 617 costes centrales y 6987 búsquedas completas. No registró diferencias y produjo el mismo vídeo que el control TPL7 de loop283-uhd. Del total de 1 739 179 consultas al centro en este contexto, el 1,07 % reunía las condiciones para evitar la generación de las dos ventanas. Las 477 619 consultas a los 24 desplazamientos solo cuentan las búsquedas que llegan a esa etapa.

| Cómputo en Vulkan durante 55 fotogramas con mapa | RMV1 de 2.83 | RMV3 de 2.84 |
| --- | ---: | ---: |
| Posiciones interiores | 1 740 970 | 1 740 970 |
| Posiciones con salida por el centro | 0 | 1 018 871 |
| SAD de los desplazamientos vecinos | 41 783 280 | 17 330 376 |
| SAD del centro | 0 | 1 740 970 |
| Total de evaluaciones SAD en el shader | 41 783 280 | 19 071 346 |

Esto reduce un 54,36 % las evaluaciones SAD de este shader, incluyendo el coste adicional del centro. El resultado de tiempo de la conversión debe medirse por separado.

### Comparación de codificación

En loop284-uhd se hizo una ronda en serie de 96 fotogramas 3840×2160, con preset 5, CRF 132, LP automático, CDEF en grupos de 15 filas y modo de ahorro. VMAF se calculó tras mapear el material a SDR de 1080p.

| Motor | Tiempo (s) | fps | Mejora frente a CPU | Bytes | VMAF |
| --- | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 86,145 | 1,114 | Referencia | 1 047 377 | 97,206 |
| Híbrido TPL7 | 53,625 | 1,790 | +60,64 % | 1 073 228 | 96,644 |
| Híbrido TPL7 y RMV3 | 56,206 | 1,708 | +53,27 % | 1 073 228 | 96,644 |

Los vídeos de TPL7, RMV4 y RMV3 son idénticos por SHA-256. El control CPU y la variante híbrida reproducen los flujos 4K HDR10 comprobados en la versión 2.82. La diferencia frente a CPU es de +2,47 % de tamaño y −0,562 VMAF. Se mantuvieron las 6987 sustituciones de búsquedas completas y además se evitó preparar 37 234 ventanas para las 18 617 salidas anticipadas.

El tiempo de GPU acumulado en TIP pasó de 301,80 a 421,13 ms entre TPL7 y RMV3. El uso medio del dispositivo fue 4,50 % con un pico de 65 % en las 102 muestras de TPL7 y 4,12 % con un pico de 35 % en las 110 de RMV3. Ambas alcanzaron 446 MiB de memoria en la telemetría. Se pudieron leer 32 de 92 muestras del control CPU, todas al 0 %.

RMV3 tardó un 4,81 % más que TPL7 en esta ronda y permanece desactivado de serie. El criterio de 2× sostenido sigue pendiente. Antes de ampliar las tablas conviene cubrir la predicción de 8×8 de TIP con los vectores proyectados del fotograma y medir su uso real. Las tablas de 16×16 con movimiento nulo solo sirven a una pequeña parte de las consultas.


## 2.85. Refinamiento de proyecciones TIP de 8×8

La ruta de 10 bits calcula en Vulkan las 25 posiciones de búsqueda simétrica que usa SVT para las dos referencias reconstruidas de TIP. Cada grupo de 64 invocaciones interpola las dos ventanas a precisión de octavo de píxel y aplica la salida por coste central. Si hace falta, evalúa los 24 desplazamientos restantes en el orden de desempate de SVT. Guarda un entero de 32 bits por bloque con el índice ganador, el indicador de salida anticipada y el SAD de 8×8 requerido por el flujo óptico. El shader comparte referencias, vectores, envío y espera con el cálculo TIP ya existente.

VKCF_AV2_TIP8 queda desactivado por defecto. Requiere la ruta de filas TIP. El sufijo -tip8x2 contrasta los dos vectores, la salida por coste central y el SAD con el resultado nativo de cada bloque compatible. El sufijo -tip8x1 sustituye la búsqueda y deja al codificador la construcción de la predicción ganadora cuando el flujo óptico necesita muestras. Los trabajadores consultan los datos solo mientras dura su tarea de filas. Verifican que se mantienen las referencias y los dos vectores después de completar el campo de movimiento. Cuando cambia la proyección, falta margen en los bordes o hay escalado, se conserva el cálculo nativo.

La prueba av2_tip_test compara con un cálculo escalar 1024 regiones con filas no contiguas, desplazamientos positivos y negativos, bordes y distintas texturas. También rechaza una tabla de resultados demasiado pequeña. tests/av2_tip8.ps1 comprueba los contadores y benchmarks/av2-refinemv.ps1 -Tip8 compara los tres archivos y los perfiles de cobertura. El banco rechaza una ruta que cambie el vídeo del control híbrido de la misma ronda.


### Resultados de la versión 2.85 en la RTX 5070 Laptop

Una ronda de 96 imágenes de Shang-Chi en 3840×2160 HDR10, preset 5, CRF 132 y LP automático. Se mantuvo el modo de ahorro de energía. Las pruebas se ejecutaron en serie con CDEF en grupos de 15 filas. El tiempo incluye la lectura, la codificación y el vaciado del codificador. El VMAF se midió después de convertir a SDR de 1080p.

| Ruta | Tiempo (s) | fps | Rendimiento frente a CPU | Bytes | VMAF |
| --- | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 86,867 | 1,105 | Referencia | 1 047 377 | 97,206 |
| Híbrido TPL7 | 53,992 | 1,778 | +60,89 % | 1 073 228 | 96,644 |
| Híbrido TPL7 con TIP8 | 54,522 | 1,761 | +59,32 % | 1 073 228 | 96,644 |

El vídeo de TPL7, la auditoría y la ejecución de TIP8 tienen el mismo SHA-256. Tanto el control CPU como el vídeo híbrido coinciden con los archivos 4K de la versión 2.82 decodificados sin errores y verificados con señalización HDR10. El archivo híbrido ocupa un 2,47 % más que el de CPU y pierde 0,562 puntos VMAF.

Vulkan preparó 6 868 800 grupos de 8×8 en 53 fotogramas. SVT consultó 5 702 400 bloques. Hubo 1 337 443 cambios de proyección o referencia y 88 924 descartes por límites o geometría. La CPU pudo omitir la búsqueda de 4 276 033 bloques (74,99 %), entre ellos 2 943 919 con desplazamiento fraccionario. En la auditoría no se encontró ninguna diferencia. Se resolvieron 3 381 714 bloques en el centro y 280 792 eligieron otro vector. Pasaron las 15 pruebas CTest, la validación de sincronización Khronos y las pruebas de contadores.

El trabajo de TIP en GPU subió de 299 a 483 ms y el de construcción por filas de 1984 a 2182 ms. En TIP8 se registraron 106 muestras del dispositivo, con una media de 4,40 %, pico de 37 % y 446 MiB de memoria máxima registrada. En TPL7 fueron 104 muestras, 5,20 %, 42 % y 446 MiB. Del control CPU solo se leyeron 32 de 93 muestras, todas al 0 %.

TIP8 tardó un 0,98 % más que TPL7 en esta ronda. Falta repetir la medición antes de atribuir una diferencia tan pequeña al algoritmo. Se mantiene desactivado de serie. Para alcanzar 2× en este fragmento haría falta bajar a 43,43 s. La evaluación sostenida requiere además dos rondas por escena y varias escenas. Queda por medir el coste de volver a interpolar al ganador para el flujo óptico y reducir el trabajo de la segunda pasada de decisión de modos, donde SVT generó más de nueve millones de propuestas inter e intra en imágenes inter.


## 2.86. Comparación espacial y temporal antes de PD1

VKCF_AV2_CONTEST compara el mejor SAD disponible de movimiento de 32×32 con tres estimaciones intra sobre la luminancia original de 8 bits de preanálisis. Usa el promedio de los bordes superior e izquierdo y las proyecciones horizontal y vertical. Los 128 hilos del sondeo existente procesan las cuatro regiones en paralelo y reutilizan la memoria compartida de la búsqueda entera. Cada región de 64×64 añade cuatro bytes al mapa de salida, sin envíos nuevos.

Es una heurística. El borde original puede diferir del reconstruido que usará SVT. La confianza de un bloque es el mínimo entre los cuadrantes cubiertos. Una región parcial o sin vecinos cancela la propuesta. Solo se consideran bloques de al menos 16×16 en PD1 de imágenes inter, de capa alta o de índice temporal 2 en adelante. Se conserva el cálculo de SVT en regiones intra forzadas, en el árbol de croma y en segmentos sin pérdida. Debe quedar al menos una clase inter disponible.

El perfil normal usa cero. Los sufijos finales -contest1, -contest3 y -contest5 omiten la búsqueda intra y sus líneas adicionales para confianza alta, media o superior, y cualquiera positiva, respectivamente. Los pares -contest2, -contest4 y -contest6 miden los tres grupos sin excluir candidatos y cotejan cada valor con C++. El sufijo de auditoría se verifica contra el vídeo del control y queda excluido de la validación de velocidad. benchmarks/av2-contest.ps1 recibe -Baseline, -Audit y -Active como rutas IVF y comprueba los perfiles correspondientes. Los candidatos generados son propuestas en la clase intra antes de la criba. El tiempo de los trabajadores se puede solapar.

La auditoría sobre tip96 en UHD comprobó 775 200 cuadrantes en 95 imágenes inter y reprodujo el SHA-256 de TPL7. La tabla indica qué habría perdido el bloque local si se hubiera prescindido de la predicción espacial. El ganador del bloque aún puede cambiar al seleccionar el árbol definitivo.

| Confianza | Bloques | Propuestas intra | Ganadores intra | Proporción | Tiempo de criba acumulado |
| --- | ---: | ---: | ---: | ---: | ---: |
| Baja | 25 950 | 466 046 | 6627 | 25,54 % | 596,80 ms |
| Media | 6051 | 108 730 | 1138 | 18,81 % | 138,83 ms |
| Alta | 473 | 8502 | 75 | 15,86 % | 10,34 ms |

### Comparación de AV2 2.86 en 4K con la RTX 5070 Laptop

Una ronda de 96 fotogramas de Shang-Chi en 3840×2160, con el equipo en ahorro de energía y las pruebas en serie. Se usó preset 5, CRF 132, LP automático y CDEF en grupos de 15 filas. El índice que imprime SVT es 180 por el desplazamiento de 48 unidades que aplica internamente a las entradas de 10 bits. El tiempo incluye la entrada FFV1, la codificación y el vaciado. El VMAF se midió después de mapear a SDR de 1080p.

| Ruta | Segundos | fps | Rendimiento vs. CPU | Bytes | VMAF |
| --- | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD AVX-512 | 98,373 | 0,976 | Referencia | 1 047 377 | 97,206 |
| Híbrido TPL7 | 58,498 | 1,641 | +68,16 % | 1 073 228 | 96,644 |
| TPL7 con contest5 | 52,958 | 1,813 | +85,76 % | 1 086 151 | 96,647 |

Contest5 omitió la criba intra en 33 034 bloques con 593 362 propuestas. Frente al control TPL7 de esta ronda ganó un 10,46 % en fps. El tiempo acumulado de PD1 pasó de 86,64 a 80,77 s y el del proceso hijo de 216,06 a 200,97 s de CPU. El trabajo de búsqueda abierta en GPU pasó de 332,94 a 339,22 ms. La variación entre rondas es importante. La CPU tardó 86,87 s en la versión 2.85 con el mismo vídeo, y varias etapas ajenas al cambio también fueron más rápidas que en el control TPL7 de 2.86.

El vídeo experimental ocupa un 3,70 % más que el de CPU y pierde 0,559 puntos VMAF. Se verificaron los 96 cuadros con AVM, CICP 9/16/9, rango limitado, 10 bits y masterización HDR10 idéntica a la fuente. Ambos controles coinciden por SHA-256 con sus versiones anteriores. Pasaron las 15 pruebas CTest, la verificación SPIR-V, la validación de sincronización Khronos y los controles de contadores.

La telemetría de contest5 registró 103 muestras, con una media de 3,74 %, pico de 37 % y 448 MiB en el dispositivo. Para TPL7 fueron 113 muestras, 3,15 %, 26 % y 448 MiB. En el control CPU se leyeron 40 de 106 muestras, todas al 0 %. Estas cifras de dispositivo no separan procesos.

La auditoría previa comprobó 775 200 resultados de Vulkan sin discrepancias con la implementación escalar. En 7840 de 32 474 oportunidades SVT eligió un ganador intra para ese bloque. Se mantiene el descarte como opción experimental. Una sola ronda corta no demuestra 2× sostenido. En este ensayo habría hecho falta bajar a 49,19 s.


## 2.87 · Entrada HDR10 y entrega directa de fotogramas

La tubería de vídeo crudo declaraba BT.2020, ST 2084 y rango limitado sólo en la salida. FFmpeg 9.0 aplicaba una conversión intermedia a RGB al recibir vídeo con matriz desconocida. Las etiquetas de salida eran correctas pero cambiaban las muestras. Con dos fotogramas de prueba, el SHA-256 de los píxeles pasó de 32A32B28… a 4D6F2791… y volvió a 32A32B28… al declarar también la entrada. El cambio se aplica a CPU y a Vulkan. Las mediciones anteriores de AV2 PQ quedan como historial, incluida la prueba de 240 imágenes de 2.86 con +70,11 % y −0,993 VMAF.

La opción experimental `--av2-frames` usa `vkcf-av2-frames.dll` y el mismo codificador de la compilación de FFmpeg. Se limita a una sesión continua. Comparte referencias de planos YUV420P10LE compatibles y convierte el resto en un búfer escribible. Los objetos internos de las dos bibliotecas permanecen separados. El perfil registra fotogramas prestados y convertidos, además de picos del proceso anfitrión. Los scripts de medición identifican el binario, exigen la cobertura completa y separan las modalidades de entrada.

Se comprobó igualdad por SHA-256 entre las dos entradas en 16 cuadros PQ de 642×362 en SIMD y en dual-flujo. También coincidieron los 16 cuadros SDR de 8 bits convertidos en CPU. En tip96 de 3840×2160, 96 cuadros a 10 bits, el archivo de CPU coincidió por SHA-256 entre la tubería corregida y el adaptador. Las lecturas registradas fueron 2 388 787 200 bytes en el hijo y 178 613 374 bytes en el proceso integrado. Son ámbitos distintos. Se elimina la tubería de píxeles, pero la prueba integrada tardó 97,32 s y la tubería 82,66 s según span_ms en pasadas separadas. La opción sigue desactivada por defecto.

En loop287-uhd se usaron preset 5, CRF externo 132, LP automático, política 2 y 15 filas de CDEF. Con entrega directa, AVX-512 ICL tardó 97,397 s y TPL7 64,056 s. Los vídeos tienen 1 047 909 y 1 080 557 bytes, PSNR 53,035 y 52,438 dB y VMAF 97,226 y 96,683 con mapeo a SDR 1080p. AVM comprobó cada uno de los 96 fotogramas, CICP 9/16/9, profundidad de 10 bits, rango limitado y masterización. En TPL7 se leyeron 122 muestras, media 3,53 %, pico 32 % y 446 MiB en el dispositivo. Sólo se pudieron leer 44 de 108 muestras del control CPU.

La serie es inválida para acreditar el objetivo de velocidad. En la tercera pasada, TPL7 con contest5, se registró un TDR de NVIDIA el 29 de diciembre a las 04:18:21 locales. El primer error informado fue ErrorDeviceLost esperando la valla de CDEF. Ese punto de detección no identifica por sí solo el origen del fallo. La protección guardó driver-invalid.json y no se publicó el archivo fallido. No se modificaron los tiempos de espera del sistema ni el plan de energía.


## 2.88 · Mapa CDEF en memoria local y pruebas sin GPU física

La versión anterior calculaba direcciones en el búfer que usa la CPU para leer resultados. Dos shaders consultaban de nuevo esas direcciones. Ahora la sesión reserva un búfer local del dispositivo para esa fase y reutiliza los descriptores entre imágenes. Una barrera de cómputo a transferencia precede a una sola copia del mapa cuando termina la última banda. Otra barrera garantiza la lectura del anfitrión. El mapa UHD de 31 valores por bloque necesita hasta 16 070 400 bytes. El tamaño real de cada copia depende de si se piden sólo direcciones, costes de Y o también de U y V.

Se verifican las capacidades de entrada y salida antes de ejecutar. Por encima de 1920×1088 hay un límite de 3072 grupos por despacho de cálculo de costes. En 3840×2160 son seis filas de bloques y 45 envíos por mapa completo, frente a 18 con el ajuste anterior de 15 filas. Es una medida de diagnóstico que puede aumentar el coste de sincronización. El informe indica filas solicitadas y efectivas, primera fila de la última banda, filas pendientes, fase, envíos, copias y volumen. Si falla la validación del codificador se registra también este resumen de CDEF antes de descartar la salida.

La prueba independiente y la integración de software se compilan expresamente con VKCF_SOFTWARE_TEST_ONLY. Su buscador sólo acepta dispositivos Vulkan de CPU. La biblioteca de integración se genera en build/sw-av2 y queda fuera del paquete.

```powershell
cmake --build build --target vkcf av2_sw_runtime av2_cdef_map_test -j 2
$env:VK_DRIVER_FILES = $rutaIcdSoftware
$env:VK_INSTANCE_LAYERS = 'VK_LAYER_KHRONOS_validation'
$env:VK_LAYER_VALIDATE_SYNC = '1'
$env:VK_LAYER_SYNCVAL_FULL_VALIDATION = '1'
& ./bin/av2_cdef_map_test.exe --uhd
& ./tests/av2_cdef_software.ps1 -Driver $rutaIcdSoftware -Source $clip -OutputDir $directorioNuevo
```

Con SwiftShader se compararon 809 264 valores en la prueba corta y 4 045 424 en la variante con una imagen sintética de 3840×2160. Ambas coincidieron con los shaders de referencia escribiendo directamente en memoria del anfitrión. Se verificaron también SSE sin filtro, centinelas del búfer y cinco entradas inválidas por prueba. La capa Khronos no detectó errores de sincronización.

En 16 imágenes PQ de 642×362 con bordes rellenados a 648×368 se contrastaron 59 616 direcciones, 3273 costes de luma y 6546 de croma con SVT, sin discrepancias. SIMD, auditar-yuv y cdef-yuv generaron el mismo SHA-256 D42483B8… El perfil dual-flujo integrado obtuvo 9C4B7283…, igual al de la RTX en 2.87 en esa muestra. Completó ocho mapas en 64 envíos y ocho copias. Pasaron tres pruebas CTest de CPU de actividad, almacenamiento y segmentos. Se confirmó que av2-compare rechaza la ronda 2.87 afectada por el TDR.

Estas pruebas verifican la corrección en software. La causa del reinicio no está aislada y la estabilidad de esta variante en la RTX sigue pendiente. El tiempo de SwiftShader queda fuera de la comparación de velocidad.


## 2.89 · Confianza del movimiento por cuadrantes

Primero se verificó 2.88 en la RTX. La auditoría de CDEF en ocho fotogramas 4K contrastó 1 113 303 valores sin diferencias. El perfil TPL7 con contest5 terminó 24 cuadros con las capas de sincronización activas. En loop289-uhd se midió después el mismo perfil sin las capas, con la tubería HDR10 corregida para CPU y Vulkan, LP automático, CRF 132, preset 5, memoria mapeada y seis filas de CDEF. Una pasada de tip96 a 3840×2160.

| Motor 2.88 | Segundos | FPS | Bytes | PSNR 4K | VMAF SDR 1080p |
| --- | ---: | ---: | ---: | ---: | ---: |
| CPU AVX-512 ICL | 93,060 | 1,032 | 1 047 909 | 53,035 | 97,226 |
| TPL7 con contest5 | 56,112 | 1,711 | 1 093 679 | 52,429 | 96,696 |

Se observó +65,85 % de velocidad, +4,37 % de tamaño y −0,530 VMAF. Hubo 108 lecturas de la GPU en el híbrido, media 4,44 %, pico 32 % y 462 MiB. El control CPU tuvo 35 lecturas válidas de 98. AVM decodificó ambos vídeos. Se verificaron en los 96 cuadros híbridos la profundidad de 10 bits, CICP 9/16/9, rango limitado y masterización. En el filtro se completaron 48 mapas, con 2160 envíos y 48 copias. La serie corta no cumple el mínimo de dos rondas ni el tiempo de 60 s por pasada ni el 2×.

La opción -contest7 empaqueta en el mismo byte la preferencia espacial de contest5 y una clasificación de movimiento calculada por Vulkan a partir del SAD de 32×32 y los cuatro mínimos de 16×16 sobre las referencias. El mínimo de confianza de todos los cuadrantes cubiertos decide si se reduce la búsqueda predictiva y si se limita el refinamiento a precisión entera. La primera categoría sólo se usa en la capa temporal más alta. La segunda protege la precisión fraccionaria en las demás capas. En el cribado se reutilizan las restricciones de movimiento complejo y el límite de candidatos según el nivel. Se respetan regiones intra, raíces, croma separado, segmentos sin pérdidas y cachés inter. El valor predeterminado sigue siendo cero.

-contest8 coteja todas las clasificaciones con C++ sin cambiar las decisiones. En audit289, 24 cuadros 4K bajo Khronos, se comprobaron 187 680 cuadrantes sin diferencias y el vídeo fue idéntico al control TPL7 por SHA-256. Se detectaron 12 468 bloques elegibles, 9565 oportunidades con búsqueda predictiva y 5279 con refinamiento fraccionario. Los grupos pueden solaparse y los contadores expresan elegibilidad previa a los descartes internos de SVT.

El tercer proceso de la prueba, con contest7 activo, sufrió otro reinicio NVIDIA a las 04:42:46. El primer error visible fue ErrorDeviceLost en Queue::submit, en la segunda banda del noveno mapa de CDEF. Los eventos 14 y 153 invalidan la serie. El fallo también ocurrió antes de esta opción y con el mapa de CDEF anterior. No hay evidencia suficiente para atribuirlo al clasificador, a la copia final ni a la carga de GPU. No se publicó el archivo fallido y se interrumpieron los ensayos físicos.

Con SwiftShader en 16 cuadros PQ de 642×362 el modo de auditoría coincidió con el control en 3960 valores y en la huella del vídeo. El modo activo terminó con 464 bloques de movimiento y 92 decisiones de descarte intra. Pasaron 15 pruebas CTest, spirv-val y la prueba de coherencia con validación de sincronización en la RTX antes del incidente. Los resultados de software no permiten afirmar una ganancia de velocidad.


## 2.90 · Aislamiento de CDEF y diagnóstico de pérdida del dispositivo

VKCF_AV2_CDEF_ISOLATE es una herramienta para dual y dual-flujo con VKCF_AV2_JOINT=1. El bit 0 deja el cálculo de direcciones y costes en SVT. El bit 1 deja la selección conjunta de intensidades en SVT. Cero conserva ambas etapas en Vulkan. El perfil identifica las consultas delegadas a SVT. No cambia el destino de las demás operaciones de Vulkan. Las verificaciones de perfil exigen evidencia de la ruta solicitada.

VKCF_AV2_DIAGNOSTIC=1 activa por sesión el recuento de lotes preparados, enviados y completados. Si el controlador ofrece las extensiones, se marcan los comandos de dirección, luma, croma, copia y selección conjunta. El último punto que avanzó en la GPU puede diferir de la llamada del anfitrión que recibe el error. Se usan marcadores opacos y solo se consulta el controlador si Vulkan devuelve pérdida del dispositivo en la finalización de un lote. El diagnóstico omite las direcciones y los volcados binarios. Véanse las especificaciones de [marcadores NVIDIA](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdSetCheckpointNV.html), [lectura de la cola perdida](https://docs.vulkan.org/refpages/latest/refpages/source/vkGetQueueCheckpointDataNV.html) y [consulta de fallos Vulkan](https://docs.vulkan.org/refpages/latest/refpages/source/vkGetDeviceFaultInfoEXT.html).

La ruta de diagnóstico está desactivada por defecto. El banco rechaza aislamiento, trazas y mediciones de velocidad con SwiftShader. También comprueba que el nombre del dispositivo sea el mismo en todas las rondas y escenas. La captura de fallos se probó con respuestas simuladas, incluyendo un informe parcial, repetición de la notificación y ausencia de extensiones. La extensión de NVIDIA no se ha probado con una pérdida real.

```powershell
cmake --build build --target vkcf av2_sw_runtime av2_device_trace_test -j 2
ctest --test-dir build -R '^av2_device_trace$' --output-on-failure
& ./tests/av2_cdef_isolation.ps1 -Driver $rutaIcdSoftware -Source $clip -OutputDir $directorioNuevo
```

En 16 cuadros de 642×362 a 10 bits con el perfil contest7, todas las combinaciones dieron exactamente el mismo flujo de 20 877 bytes con y sin traza. El dispositivo de prueba SwiftShader no expone las extensiones opcionales. Se verificó la selección de la cola por software y se usaron las capas de sincronización Khronos.

| Aislamiento | Envíos de mapa | Selección conjunta | Lotes totales completados |
| --- | ---: | ---: | ---: |
| 0 | 64 | 8 | 124 |
| 1 | 0 | 8 | 60 |
| 2 | 64 | 0 | 116 |
| 3 | 0 | 0 | 52 |

En sw290-uhd se probó la ruta completa contest7 sin aislamiento con Vulkan por software sobre los mismos 24 cuadros UHD que fallaron en la RTX. Hubo 12 mapas y 540 envíos del cálculo de costes. Se verificaron las dos salidas con AVM, 10 bits, CICP 9/16/9 y masterización sin cambios, y se comprobaron la profundidad y el tamaño de las imágenes. La CPU produjo 423 707 bytes, VMAF 98,563 y PSNR 51,369 dB. El perfil nuevo produjo 447 761 bytes, VMAF 98,289 y PSNR 50,821 dB. El VMAF usa mapeo de tonos a SDR 1080p. El aumento del 5,68 % excede la tolerancia de tamaño en esta muestra. No se acepta el perfil como predeterminado. La repetición en software no establece la causa del TDR ni acredita estabilidad o rendimiento en la RTX.


## 2.91 · Fusión y agrupación de CDEF

La variable de proceso `VKCF_AV2_CDEF_FUSED` admite 1 a 8 bandas por envío. El valor 0 conserva los tres shaders separados. Cada grupo de 96 invocaciones del shader fusionado calcula 90 sumas de línea, elige la dirección del bloque 8×8 y evalúa los costes de luma y croma activados. Los vecinos se leen de la imagen completa. Cada banda escribe un intervalo independiente de cada plano de salida. La CPU sigue recibiendo una copia por mapa. El máximo de seis filas por despacho en 3840×2160 sigue vigente.

Los perfiles registran `bands`, `dispatches` y `fused_batch`. El banco verifica que el número de envíos por mapa coincide con la agrupación solicitada y conserva la configuración al calibrar el CRF. Las pruebas de integración aceptan `-FusedBatch 8`. Para reproducir la comparación por software se utiliza un ICD de CPU y el destino av2_sw_runtime de la sección 2.88.

```powershell
& ./bin/av2_cdef_map_test.exe
& ./bin/av2_cdef_map_test.exe --uhd
& ./tests/av2_cdef_software.ps1 -Driver $rutaIcdSoftware -FusedBatch 8 -Source $clip -OutputDir $dirFiltro
& ./tests/av2_cdef_isolation.ps1 -Driver $rutaIcdSoftware -FusedBatch 8 -Source $clip -OutputDir $dirRutas
```

En SwiftShader con validación de sincronización Khronos se compararon 5 478 936 valores fusionados en la prueba corta y 4 205 976 en la de UHD. Pasaron los centinelas de memoria y la verificación independiente del error cuadrático sin filtro. En un mapa completo YUV 4K se pasa de 135 a 45 despachos y de 45 a 6 envíos. En 16 imágenes de 642×362 se auditaron 69 435 valores contra SVT sin discrepancias y el vídeo fue idéntico al de CPU SIMD. Todas las rutas de aislamiento reprodujeron el mismo flujo de 2.90.

La muestra sw291-uhd de 24 fotogramas con TPL7 y contest7 pasó de 540 a 72 envíos en 12 mapas con 130 636 800 bytes copiados en ambas versiones. SHA-256 idéntico a sw290-uhd, AVM sin errores y metadatos HDR10 correctos. Se rechazaron cinco alteraciones independientes de los contadores en memoria y se verificó la lectura de la serie histórica loop289-uhd. Los cuatro CTest de CPU pasaron. En software el tiempo acumulado de esta fase pasó de 14,47 a 23,19 segundos en sendas ejecuciones. Las diferencias de velocidad en la RTX y la causa del TDR siguen pendientes. La variante permanece experimental.

## 2.92 · Coherencia de las referencias de movimiento

En `-contest9` el shader comprueba que el desplazamiento del bloque de 32×32 también gane en sus cuatro hijos de 16×16 usando la misma referencia. Se exige el mismo vector y el coste mínimo entre todas las referencias. Los empates cuentan a favor. Si coinciden menos de tres hijos se mantiene la búsqueda de movimiento anterior al ajuste. Con tres coincidencias o una preferencia inter débil, la nueva regla solo permite omitir la búsqueda predictiva adicional. Las nuevas restricciones de búsqueda se aplican exclusivamente en la capa temporal superior. Solo el nivel más alto de confianza puede imponer precisión entera. No cambian las reglas de descarte intra ni las demás decisiones previas del perfil. Se conserva el formato de un byte por cuadrante. No se añaden envíos.

`-contest10` calcula las sugerencias y las compara con una implementación C++ sin modificar la codificación. Al probar las tres políticas con `-MotionAudit`, se deja CDEF en SVT para aislar las decisiones de movimiento. El banco excluye el modo de auditoría de la comparación de velocidad.

```powershell
cmake --build build --target av2_sw_coherence_test av2_sw_runtime vkcf -j 2
$env:VK_DRIVER_FILES = $rutaIcdSoftware
$env:VK_INSTANCE_LAYERS = 'VK_LAYER_KHRONOS_validation'
$env:VK_LAYER_VALIDATE_SYNC = '1'
$env:VK_LAYER_SYNCVAL_FULL_VALIDATION = '1'
& ./bin/av2_sw_coherence_test.exe
& ./tests/av2_cdef_isolation.ps1 -Driver $rutaIcdSoftware -Source $clip -OutputDir $dirNuevo -MotionAudit
```

La prueba sintética con siete referencias detectó 195 cuadrantes con sugerencia de movimiento y 60 con una reducción del grado respecto a contest7. En 16 imágenes de 642×362 la auditoría contrastó 3960 cuadrantes, sin diferencias. El SHA-256 de la auditoría coincidió con el del control sin contest. Las comprobaciones de capa y precisión también rechazaron dos contadores alterados en memoria.

En 24 imágenes 3840×2160, preset 5, LP automático, CRF 132, se repitió el control SIMD con 2.92. El vídeo fue idéntico al control 2.90. El híbrido utilizó Vulkan por software, TPL7 y CDEF fusionado con ocho bandas por envío. Las cuatro salidas pasaron la decodificación con AVM y la comprobación HDR10. VMAF en SDR 1080p con mapeo de tonos.

| Ruta | Bytes de vídeo | Aumento | VMAF | PSNR 4K |
| --- | ---: | ---: | ---: | ---: |
| CPU SIMD 2.92 | 423 707 | — | 98,563 | 51,369 |
| contest5 2.91 | 443 984 | 4,79 % | 98,310 | 50,863 |
| contest7 2.91 | 447 761 | 5,68 % | 98,289 | 50,821 |
| contest9 2.92 | 445 114 | 5,05 % | 98,248 | 50,863 |

La variante contest5 de 2.91 coincidió por SHA-256 con la salida guard289 de la RTX. Contest9 restringió el refinamiento fraccionario en 58 bloques frente a 5311 con contest7. La nueva variante superó por 222 bytes el máximo de 444 892 y queda en pruebas. El control de calidad favorece contest5 entre estas opciones en esta escena. Falta validar estabilidad y velocidad sostenidas en la GPU física.

## 2.93 · Separación física de los búferes de CDEF

La prueba tests/av2_device_probe.ps1 ejecuta una única muestra con validación de sincronización, diagnóstico de dispositivo y un vídeo de referencia comprobado por SHA-256. Registra la ruta, el número de envíos y los tiempos máximos de cola. Se limita al proceso actual la exclusión de capas implícitas mediante el [filtro del cargador de Vulkan](https://github.com/KhronosGroup/Vulkan-Loader/blob/main/docs/LoaderDebugging.md). La capa de validación sigue activa. Se comprueban los eventos antes y después de la prueba. Un incidente invalida el ensayo. La prueba diagnóstica queda excluida del banco de rendimiento.

Con el binario 2.92, el controlador NVIDIA 621.40 y el perfil de energía Silent se verificaron las siguientes rutas en la RTX 5070 Laptop. En 16 cuadros de 642×362, LP 3, CRF 132 y contest7, el vídeo de las tres pruebas coincidió con el de SwiftShader. La RTX expuso tanto los marcadores NVIDIA como VK_EXT_device_fault.

| Ruta | Mapas en Vulkan, envíos | Selección conjunta, envíos | Lotes completados | Máximo de cola |
| --- | ---: | ---: | ---: | ---: |
| 3 | 0 | 0 | 52 | 0,338 ms |
| 2 | 32 | 0 | 84 | 0,319 ms |
| 0 | 8 | 8 | 68 | 3,025 ms |

En 3840×2160, TPL7, contest5, LP automático y ruta 2 con cuatro bandas fusionadas por envío, Windows registró un reinicio de NVIDIA a las 05:18:00 del 29/12/2026. La traza confirmó 137 envíos totales y 136 completados. Se habían completado seis mapas, 270 bandas y 72 envíos de CDEF. El error se manifestó al esperar la primera agrupación del séptimo mapa. No se recibió un marcador de GPU y el [informe del dispositivo](https://docs.vulkan.org/refpages/latest/refpages/source/vkGetDeviceFaultInfoEXT.html) fue parcial, sin descripción. El diagnóstico permite reproducir el contexto de ejecución. No establece la causa. Se detuvieron las pruebas físicas.

En 2.93 la opción experimental de proceso `VKCF_AV2_CDEF_STAGE=1` reserva una entrada de píxeles local al dispositivo con su propio descriptor y búferes independientes de subida y lectura. SVT escribe en la zona de subida. La primera banda copia los planos activos a VRAM y la barrera de transferencia los hace visibles al shader. La última devuelve los resultados a una zona de lectura exclusiva. Se reutilizan las asignaciones y los envíos de cómputo existentes. En 4K YUV completo se reservan 49 766 400 bytes adicionales para la entrada en VRAM, además de 49 766 400 para subida y 16 070 400 para lectura accesibles desde el host. La ubicación efectiva de estos últimos depende de las propiedades de memoria del dispositivo. El ajuste predeterminado sigue en cero.

La prueba diferencial escribe centinelas en los búferes compartidos para verificar su independencia. La prueba corta completó 42 subidas y la variante UHD 29 en SwiftShader. En ambas se rechazaron diez entradas inválidas. Se auditaron 69 435 decisiones de SVT en 16 imágenes con bordes parciales. El vídeo de la auditoría y el de la ejecución directa coincidieron con CPU SIMD. La validación del perfil descarta recuentos de planos imposibles y rechazó seis alteraciones. Los scripts de calibración y comparación distinguen explícitamente la ruta de memoria.

En sw293-uhd se procesó por software el mismo clip de 24 cuadros con la ruta 2 y lotes de cuatro bandas, esta vez con los búferes separados. Se completaron 220 lotes, 144 de ellos para los 12 mapas CDEF, con 464 486 400 bytes subidos y 130 636 800 leídos. El flujo de 443 984 bytes coincidió por SHA-256 con la salida de guard289/contest5. AVM confirmó 24 cuadros, 10 bits, CICP 9/16/9 y masterización. Se midieron 98,310 VMAF en SDR 1080p y 50,863 dB de PSNR. Permanecen pendientes la estabilidad física de esta ruta y la medición del rendimiento sostenido.

```powershell
cmake --build build --target av2_cdef_map_test av2_sw_runtime vkcf -j 2
$env:VK_DRIVER_FILES = $rutaIcdSoftware
$env:VK_INSTANCE_LAYERS = 'VK_LAYER_KHRONOS_validation'
$env:VK_LAYER_VALIDATE_SYNC = '1'
$env:VK_LAYER_SYNCVAL_FULL_VALIDATION = '1'
& ./bin/av2_cdef_map_test.exe --uhd
& ./tests/av2_cdef_software.ps1 -Stage -FusedBatch 4 -Driver $rutaIcdSoftware -Source $clip -OutputDir $dirNuevo
```

## 2.94 · Selección de predicciones de movimiento deformable

El shader de búsqueda abierta calcula un voto de siete bits por cuadrante de 32×32 a partir de la estabilidad de las cuatro traslaciones de 16×16, el residuo y la dominancia de otra referencia. Usa la misma ejecución y el espacio de resultados ya reservado. SVT intersecta las máscaras de todos los cuadrantes que toca el bloque y exige una traslación previa aceptada y un candidato válido en la clase. Se protegen bloques menores de 16 en cualquier dimensión, bordes sin cobertura, raíces, regiones intra, segmentos sin pérdida y reutilización de modos inter. Las variantes 13 y 14 requieren la misma referencia. Las variantes 15 y 16 admiten una referencia distinta con error bajo en capas superiores. Se mantiene desactivado por defecto.

Los modos pares de VKCF_AV2_RANK calculan la máscara también en C++ y registran los candidatos que habrían sido descartados y ganaron el bloque antes de resolver el árbol de particiones. Estos modos exigen un control sin ranking con el mismo SHA-256 y quedan fuera de la validación de velocidad. Los impares omiten las propuestas. Las decisiones posteriores pueden cambiar y con ellas el recuento de candidatos.

Pruebas con SwiftShader y validación de sincronización, sin usar la RTX. El contraste sintético verificó de una a siete referencias (1, 2 y 7), empates y bordes. En 642×362 las dos auditorías verificaron 990 regiones cada una y reprodujeron el control de 20 891 bytes. En los primeros 24 cuadros UHD de tip96 con preset 5, CRF 132, LP automático, TPL7, contest5 y CDEF en CPU, el modo 16 verificó 46 920 regiones sin diferencias y reprodujo el control de 443 984 bytes. Propuso 9 805 descartes de 572 479 candidatos de movimiento deformable u otros modos afines. SVT rechazó 3 868 de esos candidatos y eligió 82 como ganadores locales.

El modo 15 evitó directamente 9 096 evaluaciones. En total se evaluaron 533 937 candidatos del grupo. AVM confirmó 24 cuadros sin errores, 10 bits PQ y masterización. Resultado de 443 885 bytes frente a 423 707 en SIMD (+4,76 %), PSNR de 50,867 dB y VMAF de 98,279 frente a 98,563 con mapeo a SDR 1080p. La calidad HDR nativa y el rendimiento físico sostenido siguen pendientes.

## 2.95 · Historial local de rechazo por referencia y tipo de movimiento

Los modos 17 (directo) y 18 (auditoría) reutilizan el voto Vulkan de 15 y 16. Cada clase empieza sin historial. Para una referencia y familia concreta se prueba el primer intento, se recuerda un rechazo de SVT y se protege la familia si hubo un superviviente. Se necesita una alternativa con coste finito en el bloque. La auditoría conserva el vídeo de control y excluye del historial las propuestas marcadas. La clase puede tener un superviviente propio o depender de una clase previa. Se distinguen ambos casos en el perfil. El historial ocupa dos máscaras locales de 32 bits, sin envíos adicionales. Los modos siguen siendo opcionales.

Se verificó el mismo vídeo de entrada en los seis ensayos por SHA-256 de los paquetes de vídeo (94cbc92186abc3343e65bd5b0ac38b1e8a76e35c46b56191c1a20e9a4b48aabd). En la prueba de 642×362 los modos 14, 16 y 18 coincidieron con el control byte por byte. El test tests/av2_blend.ps1 admite las diez variantes de 9 a 18 y rechazó 140 perfiles manipulados.

En los 24 cuadros UHD de 2.94, SwiftShader verificó los 46 920 votos del modo 18 sin discrepancias y reprodujo el flujo de control. La cobertura del grupo pasó de 1,71 % a 33,50 %. Las propuestas aumentaron de 9 805 a 191 767 y la proporción de ganadores locales entre ellas bajó del 0,836 % al 0,153 %. En cifras absolutas hay más ganadores expuestos. Esta auditoría estima riesgo y no mide calidad ni velocidad.

| Situación al proponer | Propuestas | Descartes posteriores de SVT | Ganadores locales |
|---|---:|---:|---:|
| Superviviente en la misma clase | 55 908 | 49 950 | 234 |
| Solo una clase previa con coste | 135 859 | 134 752 | 59 |
| Total | 191 767 | 184 702 | 293 |

El modo 17 evitó directamente 175 085 evaluaciones. Con los cambios posteriores del árbol se procesaron 360 054 candidatos en el grupo frente a 572 479 en el control (−37,11 %). Se alcanzaron 444 080 bytes (+4,81 % frente a SIMD), PSNR de 50,862 dB y VMAF de 98,302 (−0,260 frente a SIMD). Ambos modos completaron los 76 envíos, sin errores de sincronización, con 24 cuadros decodificados por AVM y CICP 9/16/9, rango limitado, 10 bits y masterización intactos.

En los primeros 24 cuadros UHD de action240, la entrada de ambas rutas coincidió por SHA-256 de los paquetes de vídeo (e0537fd48609c83bd0df3ced317addd9ccaeb50a91e8009f3cb066aa8adb9a26). El modo 17 evitó 47 716 evaluaciones y produjo 209 186 bytes frente a 202 197 (+3,46 %). VMAF fue 95,189 frente a 95,227 y PSNR fue 53,275 dB frente a 53,525 dB. AVM confirmó en ambas salidas los 24 cuadros 10 bits PQ y la misma masterización sin errores.

Ambas comparaciones de VMAF se hicieron en SDR 1080p con mapeo de tonos. Son pruebas cortas de calidad con CDEF en SVT y Vulkan por software. Quedan pendientes la estabilidad del dispositivo físico y el objetivo de 2× en pruebas sostenidas.

```powershell
& ./tests/av2_blend.ps1
& ./tests/av2_cdef_isolation.ps1 -WarpAudit -Driver $rutaIcdSoftware -Source $clip -OutputDir $directorioNuevo
& ./benchmarks/av2-rank.ps1 -Profile $perfil -ByLayer
```

## 2.96 · Transferencias compactas de costes CDEF

Con VKCF_AV2_CDEF_COMPACT=1 y VKCF_AV2_CDEF_FUSED de 1 a 8, cada bloque escribe únicamente los errores de las intensidades activas en orden ascendente. El prefijo de direcciones se conserva. El shader calcula la columna contando los bits inferiores de la máscara y SVT hace el cálculo independiente al consumir el resultado. Para croma se incluye siempre la columna sin filtrar que necesitan los bloques sin pérdida. Los dos anchos se publican en la cabecera del mapa después de completar la lectura. También se acorta la copia al búfer de la imagen. El espacio máximo reservado no cambia. El perfil identifica el formato, los anchos del último mapa y los bytes que habría usado la salida densa.

El banco exige que los bytes compactos sean cuatro veces la suma de bloques, ensayos de luma y ensayos de croma. Verifica el número de planos frente a los bytes densos y distingue configuraciones al comparar rondas. La prueba de perfiles rechazó 44 recuentos o formatos incompatibles. Se verificaron también la lectura de perfiles históricos y la exclusión de corridas cortas.

Pruebas sin GPU física, con SwiftShader y validación de sincronización. El test diferencial UHD comparó 5 725 712 palabras compactas con el resultado de los shaders separados, incluidas máscaras parciales y bloques de borde. En 642×362 se comprobaron 69 435 resultados con SVT y tanto la auditoría como la ejecución directa reprodujeron el SHA-256 del vídeo SIMD. Se leyeron 2 652 912 bytes en lugar de 5 603 904.

En 24 cuadros de tip96 a 3840×2160 con la regla 17, lotes de cuatro bandas y memoria separada, se completaron 232 envíos. Se activaron los 12 mapas CDEF y las 12 búsquedas conjuntas en Vulkan. En los mapas, las lecturas bajaron de 130 636 800 a 63 244 800 bytes (−51,59 %). La subida siguió en 464 486 400 bytes. Sumando ambos sentidos, el tráfico de esos mapas se redujo un 11,32 %. El flujo de 444 080 bytes coincidió por SHA-256 con la referencia de 2.95 con CDEF en SVT. AVM confirmó 24 cuadros de 10 bits PQ y masterización sin errores. El resultado de 98,302 VMAF en SDR 1080p y 50,862 dB se conservó. La reducción de tráfico no demuestra una aceleración equivalente ni la resolución del reinicio en NVIDIA.

```powershell
& ./tests/av2_cdef_layout.ps1
& ./tests/av2_cdef_software.ps1 -Driver $rutaIcdSoftware -Source $clip -OutputDir $directorioNuevo -Stage -FusedBatch 4 -Compact
```

## 2.97 · Convergencia de la selección conjunta CDEF

En una imagen, SVT busca soluciones de una a ocho intensidades. Para una solución de N intensidades se agregan N pares y se hacen 4N rotaciones de reemplazo. Las 180 rondas de evaluación originales incluyen prefijos idénticos. Vulkan calcula cada prefijo una vez y comparte el ganador con todos los conjuntos mayores. La solución de tamaño uno queda terminada al elegir su primer par.

Para cada conjunto, el shader registra cuántos reemplazos consecutivos vuelven a elegir el mismo par que salía de la lista. Después de N coincidencias sucesivas se ha repetido un ciclo entero. Con costes inmutables y desempate por índice, las siguientes vueltas repiten la misma secuencia. El shader aplica la permutación residual para conservar tanto el orden como el coste de SVT. No se detiene por mera igualdad de errores. La decisión se conserva en el dispositivo y se lee junto al resultado al final de la búsqueda. Los contadores de rondas y evaluaciones representan el trabajo de cálculo de costes. Los comandos de las vueltas que convergieron pueden seguir en la cola y salir sin calcular esos costes.

El test independiente de Vulkan por software comparó 16 casos con las 180 rondas completas de la referencia C++. Incluyó empates, más de 32 bits de suma, costes individuales de hasta UINT32_MAX, 128 y 135 pares, 4 096 bloques y 32×32 pares. En las 128 soluciones coincidieron todos los costes y todos los índices en orden. Se ejecutaron 966 rondas de evaluación de 2 880. La verificación rechazó cinco entradas inválidas y 30 perfiles inconsistentes.

En los primeros 24 cuadros UHD de tip96 con los ajustes de 2.96 y VKCF_AV2_JOINT=2 se verificaron las 96 soluciones (12 imágenes por ocho tamaños de lista) contra la búsqueda de SVT. Sin discrepancias. Las rondas de evaluación bajaron de 2 160 a 783 y los pares evaluados de 768 600 a 330 988 (−56,94 %). En SwiftShader, el intervalo medido dentro del cálculo conjunto pasó de 20,142 a 12,559 segundos en una muestra por versión. Este dato sirve para diagnosticar el simulador. La velocidad de la RTX y de la conversión completa se miden aparte. Se completaron 232 envíos y AVM confirmó los 24 cuadros HDR10. El flujo de 444 080 bytes coincidió por SHA-256 con el de SVT en 2.95.

Una prueba física acotada de 16 cuadros de 642×362 en la RTX 5070 Laptop utilizó LP 3, preset 5, CRF 132, contest5, regla 17, lotes de cuatro bandas, memoria separada y costes compactos. Completó los 76 envíos con capas de validación y sin eventos de reinicio en el intervalo vigilado. El máximo de tiempo de GPU por lote registrado fue de 1,670 ms. Se calcularon 267 419 de 755 280 pares. El vídeo coincidió por SHA-256 con sw295-odd/rank17 y AVM decodificó los 16 cuadros de 10 bits. Esta comprobación no valida la estabilidad en 4K. Se mantiene pendiente identificar la causa del reinicio previo antes de repetir una carga UHD en la RTX.

```powershell
cmake --build build --target av2_joint_rounds_test av2_sw_runtime vkcf -j 2
$env:VK_DRIVER_FILES = $rutaIcdSoftware
$env:VK_INSTANCE_LAYERS = 'VK_LAYER_KHRONOS_validation'
$env:VK_LAYER_VALIDATE_SYNC = '1'
& ./bin/av2_joint_rounds_test.exe
& ./tests/av2_joint_profile.ps1
```

## 2.98 · Preanálisis direccional en Vulkan

La primera selección de modos de las imágenes inter en tip96 hizo 727 099 predicciones direccionales en la prueba de 24 cuadros con la regla de movimiento 17. SVT rechazó 673 015 tras generar la predicción. La opción experimental VKCF_AV2_ANGLE aprovecha las cuatro posiciones superiores de cada byte de la comparación contest en el shader de movimiento. No añade una transferencia ni un envío. Sigue desactivada por defecto.

Los 128 hilos miden cuatro bloques de 32×32. Se reutilizan las diferencias de la media y las proyecciones horizontal y vertical, y se calculan dos proyecciones diagonales sobre los bordes de la imagen de preanálisis de 8 bits. Se marca una dirección cuando su suma de diferencias absolutas supera a la mejor de las cinco en más de un octavo de la mejor más 128. En los ángulos intermedios se requieren las dos marcas vecinas. Estos costes son aproximados porque la decisión de SVT usa reconstrucciones y señalización reales.

La propuesta solo alcanza a la clase intra regular de bloques PD1 elegibles de al menos 16×16 en imágenes inter. Se excluyen raíces, regiones forzadas intra, modos ya reutilizados, segmentos sin pérdida, árboles solo de croma y regiones incompletas o sin los dos bordes de referencia. Se requiere una alternativa aceptada de la misma clase y coincidencia en todos los cuadrantes. Una dirección que ya sobrevivió queda protegida. Los modos 1 y 2 requieren rechazos previos de la familia. Los modos 3 y 4 admiten también dos rechazos de otras direcciones. En los pares se calcula la misma máscara en C++ y se registran los ganadores locales por índice de candidato. Los candidatos marcados no alimentan el historial de descartes. Los impares aplican la propuesta.

El banco acepta los sufijos -angle1 a -angle4 después de un perfil contest impar. Los modos pares exigen un control con el mismo SHA-256 y se excluyen de las mediciones de velocidad. Se comprobaron cuatro orientaciones sintéticas, un empate plano, bordes, la convivencia con la estimación de movimiento y el rechazo de 48 perfiles inválidos.

| Auditoría UHD | Cuadrantes | Descartes propuestos | Rechazados por SVT | Ganadores locales |
|---|---:|---:|---:|---:|
| 2 · Familia ya rechazada | 187 680 | 200 577 | 199 497 | 162 |
| 4 · Dos rechazos también válidos | 187 680 | 211 671 | 210 067 | 229 |

Ambas auditorías en SwiftShader con CDEF en SVT reprodujeron el vídeo de control y no encontraron diferencias frente al cálculo independiente. Las propuestas se concentraron en la capa temporal base. La regla 1 pasa a la prueba directa porque conserva el 94,8 % de las propuestas de la variante amplia y expone un 29,3 % menos de ganadores locales.

Con la regla 1 activa, incluidos el mapa CDEF compacto y la búsqueda conjunta en Vulkan por software, se evitaron directamente 199 469 predicciones. Tras las decisiones que cambian el árbol se procesaron 531 401 predicciones direccionales frente a 727 099 (−26,91 %). Los píxeles procesados en el grupo pasaron de 1 502 081 280 a 1 207 210 240 (−19,63 %). El intervalo de trabajo acumulado en los descartes propuestos por el modo 2 fue de 499 ms entre hilos. No equivale al ahorro de tiempo de pared.

AVM decodificó los 24 cuadros sin errores, CICP 9/16/9, rango limitado, 10 bits y masterización intacta. El flujo IVF pesó 444 200 bytes frente a 423 707 con CPU SIMD (+4,84 %). Se midieron 50,860 dB PSNR y 98,330 VMAF (−0,232 frente a SIMD tras mapear a SDR 1080p). El cambio frente a la regla 17 sola fue de 120 bytes y +0,028 VMAF. Se verificaron también las cuatro políticas en el clip de 642×362 y 16 fotogramas.

El diagnóstico físico se limitó al centro de los primeros 16 cuadros de tip96, recortado a 1280×720 sin reescalar. Se utilizó la API de fotogramas, LP 3, CRF 132, preset 5, contest5, rank17, angle1, subida independiente, costes compactos y lotes de cuatro bandas. La RTX 5070 Laptop completó 90 envíos sin errores de validación ni incidentes de controlador en el intervalo observado. Los intervalos de GPU sumaron 25,92 ms y el máximo de un lote fue 1,73 ms. El flujo de 24 282 bytes fue idéntico por SHA-256 al de SwiftShader y AVM verificó los 16 cuadros de 10 bits y la masterización. Este diagnóstico no acredita estabilidad ni rendimiento sostenido en 4K.

```powershell
& ./tests/av2_angle.ps1
& ./tests/av2_cdef_isolation.ps1 -AngleAudit -Driver $rutaIcdSoftware -Source $clip -OutputDir $directorioNuevo
```

## 2.99 · Pausas de la cola Vulkan y actividad de SVT

Se añadió una segunda escena de acción UHD al control de calidad de la regla direccional 1. Sobre los primeros 24 cuadros de action240, el flujo AV2 de CPU SIMD ocupó 202 197 bytes y el de la ruta Vulkan con SwiftShader 209 179 (+3,45 %). Se registraron 110 003 descartes y 219 envíos completos. El PSNR pasó de 53,525 a 53,284 dB y el VMAF de 95,227 a 95,246 tras el mapeo a SDR 1080p. AVM verificó los 24 cuadros y la masterización. Esta prueba comprueba calidad y formato. Para medir rendimiento se necesita la RTX física.

Con VKCF_AV2_DIAGNOSTIC se conservan los últimos 16 envíos, el de mayor tiempo hasta la confirmación y el que siguió a la pausa más larga de la cola de búsqueda. Cada entrada incluye las etapas grabadas, la geometría CDEF o la carga de búsqueda conjunta, los bytes transferidos por el mapa y los tiempos de CPU y GPU. Al perder el dispositivo se imprime el historial antes de consultar los diagnósticos del fabricante. Las marcas de grabación indican comandos previstos. Solo la confirmación demuestra que el lote terminó.

Con VKCF_AV2_ACTIVITY se cruza la pausa máxima con las tareas de SVT mediante el mismo reloj monotónico. El intervalo va desde el retorno de la espera anterior hasta el siguiente envío. Se contabilizan por separado la duración de actividad de cada etapa, su tiempo como única etapa activa y la suma entre trabajadores. Las esperas del host se muestran aparte. El validador comprueba que el tiempo exclusivo más los solapamientos y el tiempo sin cubrir reconstruyan la pausa sin sumar dos veces el trabajo paralelo. Las pruebas rechazaron 25 historiales corruptos. Pasaron los cuatro controles unitarios de actividad, almacenamiento, memoria de segmentos y traza.

| RTX 5070 Laptop, 16 cuadros con validación | Envíos | Mayor pausa entre envíos | Mayor tiempo hasta confirmación |
|---|---:|---:|---:|
| 1280×720 | 90/90 | 198,41 ms | 2,08 ms |
| 1920×1088 | 107/107 | 3455,32 ms | 9,36 ms |
| 1920×1088 con registro de actividad | 107/107 | 1571,98 ms | 3,35 ms |

En ambas pruebas a 1920×1088, la mayor pausa precedió al envío 34, que abre el primer mapa CDEF. Se usó la API por cuadros, preset 5, CRF 132, LP 3, rank17, contest5, angle1, mapa compacto y subida por etapas con lotes de cuatro bandas. Los flujos coincidieron con los 140 940 bytes del control SwiftShader por SHA-256. AVM verificó los 16 cuadros de 10 bits, HDR10 y masterización. No se detectaron incidentes en estas ejecuciones. La variación de tiempos no demuestra una mejora de velocidad.

En la repetición se registraron 4455 intervalos sin pérdidas. De 1571,9845 ms, selección de modos estuvo sola 1522,779 ms, desbloqueo de bordes 44,0753 ms, el solapamiento ocupó 5,1189 ms y quedaron 0,0113 ms sin cubrir. En los 8607,25 ms de actividad total, selección de modos fue la única etapa activa durante 4369,18 ms. Los tiempos de GPU sumaron 48,93 ms y desde envío hasta confirmación 82,84 ms. Las tareas medidas pueden incluir esperas y no acreditan ocupación física del procesador.

La prioridad es identificar el trabajo de selección de modos anterior al primer mapa. Sigue pendiente explicar la pérdida del dispositivo durante el séptimo cuadro de la sonda UHD anterior. Las pruebas de menor resolución no acreditan estabilidad en UHD.

```powershell
ctest --test-dir build -R '^av2_(activity|picture_storage|segment_memory|device_trace)$' --output-on-failure -j 1
& ./tests/av2_history.ps1
```

## 3.00 · Preselección direccional de imágenes intra

VKCF_AV2_KEY_ANGLE permite que la imagen intra utilice el kernel de movimiento sin elegir referencias temporales. Antes de publicar los segmentos, SVT pasa la luminancia de preanálisis a la ranura de imagen actual. Un envío de Vulkan recorre cada región de 64×64 con 128 hilos. Los cuatro cuadrantes de 32×32 comparten la misma comparación de costes espaciales que en las imágenes inter. Los bordes sin referencia superior o izquierda y las regiones de 64×64 incompletas no emiten vetos. En 3840×2160 se transfieren 8 294 400 bytes de entrada y 8160 de salida por imagen intra. No se escribe en las ocho ranuras de referencias.

La opción se activa solo junto con angle1. En PD1, se necesita una predicción previa aceptada, rechazo en la familia correspondiente, ausencia de una alternativa protegida y voto unánime de los cuadrantes cubiertos. La regla 1 evalúa todas las direcciones elegibles para descarte. La regla 3 protege el ángulo central y sus vecinos inmediatos. Se excluyen bloques menores de 16×16, raíces, árboles de croma y segmentos sin pérdida. Las reglas 2 y 4 auditan las respectivas propuestas sin cambiar la selección y contrastan cada byte con C++. El banco requiere identidad SHA-256 con el flujo sin la nueva opción para las auditorías y las excluye del cálculo de velocidad.

En los primeros 24 cuadros UHD de tip96, la auditoría 2 coincidió con C++ en los 8160 cuadrantes. De 182 745 descartes propuestos, 181 727 fueron rechazados por SVT y 223 eran ganadores locales. La regla 1 activa dejó 293 376 predicciones direccionales intra de 479 539, pero generó 445 810 bytes (+5,22 % frente a SIMD). Queda fuera del objetivo de tamaño. La regla 3 se conserva como candidata experimental y la opción sigue desactivada por defecto.

| UHD, 24 cuadros | Predicciones intra antes y después | Ahorro de píxeles en este grupo | Bytes CPU / regla 3 | PSNR de regla 3 | Δ VMAF |
|---|---:|---:|---:|---:|---:|
| tip96 | 479 539 → 370 672 | 19,28 % | 423 707 / 444 021 (+4,79 %) | 50,862 dB | −0,182 |
| action240 | 535 021 → 428 405 | 19,89 % | 202 197 / 209 124 (+3,43 %) | 53,289 dB | −0,026 |

Las pruebas usaron preset 5, CRF 132, LP 0, contest5, rank17, angle1, key3, SwiftShader con validación de sincronización y CDEF en SVT. Se verificaron los flujos de entrada por SHA-256. Las dos ejecuciones completaron 77 envíos y AVM verificó todos los cuadros, 10 bits, rango limitado, CICP 9/16/9 y masterización. El VMAF usa una representación SDR de 1080p. El recuento de predicciones y píxeles se compara con angle1 sin key3. Las métricas de calidad y tamaño se comparan con CPU SIMD. Cada muestra incluía una imagen intra. No se extrapola el ahorro a la velocidad de una película.

En la API de fotogramas se verificaron las cuatro políticas con un vídeo de 642×362. Las dos auditorías preservaron el flujo de control, con cinco ganadores locales expuestos por la regla 1 y ninguno por la regla 3. Cuatro rampas y una imagen plana en 628×564 probaron los bordes, los centinelas y la integridad de las ocho ranuras residentes. El validador rechazó 60 perfiles corruptos.

En dos diagnósticos de 16 cuadros de 1920×1088 sobre la RTX 5070 Laptop, con la API por cuadros, LP 3 y CDEF completo (subida separada, mapa compacto y lotes de cuatro bandas), se completaron 108/108 envíos por prueba. Las dos salidas de 140 943 bytes coincidieron con SwiftShader por SHA-256 y preservaron la masterización al decodificarlas con AVM. Ninguna produjo eventos de controlador durante la ventana vigilada.

En la segunda prueba se separó la creación de la tubería de búsqueda de los tiempos por imagen. Se observó una creación de 3,021 ms para una imagen intra y 15 inter. La pasada intra, incluida la copia desde el anfitrión hasta obtener el mapa, ocupó 0,668 ms y descartó 67 895 candidatos. La inicialización global contabilizada fue de 1006,17 ms e incluye los 3,021 ms. Los tiempos de la primera prueba mezclaban la creación y el trabajo por imagen. Las cachés pueden variar entre ejecuciones. No se infiere una aceleración por comparar ambos valores.

El diagnóstico de 1920×1088 no descarta nuevas pérdidas del dispositivo en 4K. Las pruebas UHD físicas siguen pendientes de resolver la inestabilidad. Conservar siempre el tiempo completo al comparar la velocidad de codificación.

```powershell
& ./tests/av2_key_angle.ps1
& ./tests/av2_cdef_isolation.ps1 -KeyAudit -Driver $rutaIcdSoftware -Source $clip -OutputDir $directorioNuevo
```

El banco admite los sufijos -key1 a -key4 después de -contest5-angle1 u otra política contest impar con angle1. Para medir la variante conservadora se usa -key3 y para auditarla -key4 junto a su control sin sufijo.

## 3.01 · Transferencias CDEF por bandas

El ajuste experimental VKCF_AV2_CDEF_STAGE=2 divide las copias de entrada y salida entre los envíos existentes. Requiere el kernel fusionado (VKCF_AV2_CDEF_FUSED de 1 a 8). El valor 0 mantiene la entrada compartida y el valor 1 conserva las transferencias dedicadas de imagen completa. Los diagnósticos aceptan -StreamBands.

En el modo 2 se copian hasta seis intervalos de entrada por envío. Para las reconstrucciones Y, U y V se añaden dos filas inferiores de contexto, excepto al llegar al borde. La siguiente banda empieza a transferir después de esas filas. Los planos originales solo se leen para evaluar el error de los píxeles centrales. Las regiones adyacentes se combinan antes de grabar el comando. En el retorno se copia el segmento de direcciones y, cuando se calculan, los segmentos de costes Y y UV. La distribución del mapa, los índices absolutos y las barreras entre copia y cómputo se mantienen. El consumidor de SVT recibe el mapa una vez completada la última banda.

Las métricas uploads y copies cuentan mapas completos. Los contadores upload_commands y readback_commands cuentan los comandos Vulkan. Los máximos peak_upload_bytes y peak_readback_bytes corresponden al mayor volumen transferido en un envío. Se comprueba que se haya transferido cada mapa completo y se validan las longitudes según geometría, incluidos los bordes. Sigue reservada la capacidad de fotograma completo en memoria. El objetivo del cambio es reducir los máximos por envío, a costa de grabar más comandos de copia dentro de los mismos lotes.

Con SwiftShader, las pruebas diferenciales de geometrías pequeñas y UHD verificaron respectivamente 2 269 220 y 13 815 620 valores de la ruta por bandas frente a los kernels separados. Se probaron planos individuales, imágenes 4:2:0 de 10 bits, distribución densa y compacta, bandas mínimas y parciales, memoria de trabajo independiente, centinelas y 18 errores de parámetros. Se rechazaron 70 perfiles de distribución o transferencia incoherentes. Las cuatro combinaciones de ejecución de CDEF y selección conjunta en CPU o Vulkan produjeron el mismo flujo para 642×362.

En la muestra 4K de 24 cuadros de tip96, SwiftShader terminó los 233 envíos bajo validación. Con lotes de cuatro bandas de seis filas de bloques, los 12 mapas usaron 144 envíos. El máximo de entrada fue de 4 454 400 bytes en lugar de 49 766 400 para un mapa de tres planos (−91,05 %). El máximo de lectura fue de 737 280 bytes. Los totales fueron de 464 486 400 y 62 208 000 bytes. El resultado coincidió por SHA-256 con la referencia de 3.00 con CDEF en SVT, de 444 021 bytes. AVM verificó los 24 cuadros con profundidad y masterización intactas.

### Comprobación física de la RTX 5070 Laptop

Cada prueba usó un flujo de control SwiftShader, la API por fotogramas, LP 3, preset 5, CRF 132, contest5, rank17, angle1, key3, CDEF compacto, seis filas de bloques por banda, validación Khronos y vigilancia de eventos de Windows. Se redujo el lote conforme aumentó la anchura, para limitar los píxeles procesados y transferidos en cada envío.

| Resolución | Cuadros | Bandas por lote | Mapas | Envíos totales | Máxima subida CDEF | Máxima lectura CDEF |
|---|---:|---:|---:|---:|---:|---:|
| 1920×1088 | 16 | 4 | 8 | 108 | 2 227 200 B | 368 640 B |
| 2560×1440 | 16 | 2 | 8 | 180 | 1 495 040 B | 245 760 B |
| 3840×2160 | 8 | 1 | 4 | 210 | 1 136 640 B | 184 320 B |
| 3840×2160 | 16 | 1 | 8 | 420 | 1 136 640 B | 184 320 B |

Las cuatro pruebas fueron idénticas por SHA-256 a sus controles, AVM verificó los cuadros, la profundidad de 10 bits, CICP 9/16/9, rango limitado y masterización. Se descartó antes de cualquier prueba física el control de cuatro cuadros UHD porque SVT no utilizó costes de luminancia de CDEF. La prueba de 16 cuadros UHD completó el séptimo mapa y el siguiente sin incidentes. El máximo de GPU registrado en CDEF fue de 3,668 ms. No se cambió la configuración de energía ni del controlador.

Este resultado no identifica la causa del fallo de 2.93. Además de las transferencias, cambiaron el tamaño de lote, las políticas de predicción y otras partes del codificador. La ausencia de fallos en muestras cortas deja pendiente la estabilidad sostenida.

### Medición corta en la RTX frente a CPU SIMD

La primera comparación de 24 cuadros reveló que el banco aún exigía una marca de movimiento por imagen inter. Se corrigió para contar también una por cada imagen intra analizada y se añadió una prueba de regresión. El control rechazó después la muestra de 24 cuadros porque SVT desactivó TIP en todos ellos. Se mantuvo el requisito y se pasó a tip96. Se excluyeron las dos pruebas de 24 cuadros de los resultados de rendimiento.

Resultado de loop301-96, una ronda con tip96 a 3840×2160, FFmpeg, LP 0, preset 5, CRF 132, memoria mapeada, política de memoria 2, una banda por lote, mapa compacto y transferencias por bandas. El tiempo se mide de extremo a extremo, incluida la inicialización.

| Ruta | Segundos | fps | Bytes de vídeo | PSNR dB | VMAF |
|---|---:|---:|---:|---:|---:|
| CPU SIMD | 83,430 | 1,151 | 1 047 909 | 53,035 | 97,226 |
| AV2 3.01 híbrido | 54,324 | 1,767 | 1 091 870 | 52,424 | 96,652 |

La mejora de velocidad fue del 53,58 %, el tamaño aumentó un 4,20 % y el VMAF bajó 0,573 puntos tras el mapeo a SDR de 1080p. AVM confirmó los 96 cuadros híbridos de 10 bits con CICP 9/16/9, rango limitado y masterización HDR10. Se completaron 48 mapas CDEF en 2160 envíos más 48 búsquedas conjuntas. Sin incidentes registrados durante las dos pasadas. Se obtuvieron 105 lecturas válidas de la RTX en el híbrido, utilización global media del 4,09 %, máxima del 36 % y pico de memoria de 508 MiB. La cobertura válida de telemetría del control CPU fue del 37,63 %. Los datos de dispositivo incluyen otros procesos.

El motor híbrido tardó 1,79 segundos menos que en la prueba anterior de 96 cuadros. La CPU tardó 9,63 segundos menos. El cociente de velocidades pasó de 1,66× a 1,54× en rondas separadas. Se requieren muestras alternadas bajo las mismas condiciones para atribuir la diferencia a un cambio del motor.

La selección de modos de SVT estuvo activa durante 31,18 s, de los cuales 15,77 s fueron exclusivos de esa etapa. La segunda pasada de particionado PD1 realizó 13 335 llamadas en ambas rutas y acumuló 77,04 segundos entre trabajadores en el híbrido. Los intervalos de GPU sumaron 2,28 s y las esperas registradas fuera de selección de modos fueron 2,67 s. La reducción necesaria para alcanzar el doble en la muestra es de 12,61 s. Acelerar únicamente las transferencias sería insuficiente.

El banco conserva screenPassed=false. Quedan pendientes dos o más rondas sostenidas por escena, varias escenas y alcanzar 2×. Las cifras de esta prueba no autorizan automáticamente una conversión completa.

```powershell
& ./tests/av2_cdef_layout.ps1
& ./tests/av2_cdef_isolation.ps1 -Driver $rutaIcdSoftware -Source $clip -StreamBands -FusedBatch 4 -Compact -OutputDir $directorioNuevo
```

## AV2 3.02 · Filtrado de referencias antes de la búsqueda fraccionaria

En la pasada de movimiento, el shader empaqueta en un byte por cuadrante de 32×32 las referencias que pierden frente a la mejor alternativa del cuadrante y en sus hijos de 16×16. Se usan los costes ya calculados y el espacio reservado a transformadas cuando esa ruta está inactiva. La máscara de movimiento afín conserva su propio byte. El nuevo cálculo evita añadir otro envío o una espera. Se leen cuatro bytes adicionales por baldosa de 64×64.

El control de SVT se sitúa en la segunda pasada de particionado, después de su filtro normal y antes del refinamiento diferido y de la búsqueda predictiva. Se exige acuerdo de todos los cuadrantes cubiertos, dimensiones de 16×16 o superiores, predicción inter admisible y al menos una referencia superviviente por grupo. Se conservan las referencias con coste de píxel entero desconocido o cercano al mejor sobre reconstrucciones. El modo 1 protege las dos primeras referencias y usa un margen del 12,5 % más área/64. El 3 protege la primera y usa un margen del 6,25 % más área/64. En 2 y 4 se registran las propuestas de 1 y 3 sin aplicarlas, y se coteja cada máscara con C++. El valor predeterminado es cero.

Para reproducir la comparación se añade `-early1` o `-early3` tras `-rank17-contest5-angle1-key3`. Para auditar, incluir la variante sin sufijo en la misma ronda y añadir `-early2` o `-early4`. El banco comprueba la identidad binaria de las auditorías y las excluye de las candidatas de rendimiento. El campo `hits` cuenta ganadores locales inter que usan alguna referencia marcada en uno o más grupos. Otros caminos de SVT pueden seguir utilizándola. Un acierto de este contador no demuestra por sí solo un cambio en el ganador final.

### Comprobaciones

- Las pruebas sintéticas Vulkan con validación y sincronización obtuvieron 72 máscaras no vacías en cada política, con coincidencia exacta con C++. Las pruebas del lector de perfiles rechazaron 68 historiales inconsistentes de referencias.
- En 642×362 y 16 cuadros, el control y ambas auditorías produjeron el mismo vídeo de 20 939 bytes. Cada auditoría contrastó 990 máscaras. Los modos activos 1 y 3 produjeron 20 951 y 20 991 bytes.
- En los primeros 24 cuadros de tip96 a 3840×2160, SwiftShader con CDEF en SVT, la auditoría 4 coincidió con C++ en 46 920 máscaras y conservó exactamente el vídeo de control con key3. Se propusieron 221 625 descartes, se protegieron 21 436 y quedaron 172 741 que se aplicarían al menos en un grupo. Hubo 6 697 coincidencias con 47 744 ganadores locales inter en los bloques afectados.

Al activar el modo 3 se marcaron 173 410 referencias en 504 339 combinaciones de grupo y referencia. AVM comprobó 24 cuadros HDR10. El vídeo pesó 443 395 bytes y obtuvo 98,296 VMAF y 50,850 dB PSNR. Con el mismo segmento el control CPU pesó 423 707 bytes y obtuvo 98,563 VMAF y 51,369 dB PSNR. La comparación de calidad usa 1080p SDR tras el mapeo tonal. La diferencia fue de +4,65 % de tamaño y −0,267 VMAF.

En PD1 de imágenes inter el contador de candidatos generados solo bajó de 3 897 169 a 3 881 192 (−0,41 %), mientras que los bloques pasaron de 80 661 a 81 146. En particular, SVT preserva referencias cercanas en algunos grupos incluso con la marca de descarte. La cantidad de marcas no equivale al trabajo que se evita. Los tiempos de SwiftShader se excluyen de la comparación con la RTX.

### Verificación de la ruta completa en la RTX

Con el modo 3, la API de fotogramas, LP 3 y los primeros 16 cuadros de tip96, la referencia de SwiftShader bajo validación y la RTX generaron el mismo IVF de 297 777 bytes (SHA-256 `53B053AEAB15A6A84153DF3756D05FD990B3A683F06047951928739F03407FDA`). AVM verificó 16 cuadros de 10 bits, CICP 9/16/9, rango limitado y masterización HDR10 sin errores. Terminaron los 420 envíos, incluidos los 360 de mapa CDEF y ocho búsquedas conjuntas. CDEF transfirió como máximo 1 136 640 bytes de subida y 184 320 de retorno por envío. El máximo de trabajo GPU medido por intervalo fue 15,184 ms. No se detectó un reinicio durante esta prueba. Este resultado comprueba corrección sobre la muestra corta y no mide aceleración sostenida.

```powershell
& ./tests/av2_early_ref.ps1
& ./tests/av2_cdef_isolation.ps1 -Driver $rutaIcdSoftware -Source $clip -EarlyAudit -OutputDir $directorioNuevo
```

### AV2 3.02 frente a CPU SIMD en la RTX 5070 Laptop

Una ronda con tip96, 96 fotogramas de 3840×2160, preset 5, CRF 132 y LP 0. Se mantuvo el plan de energía del equipo. La primera serie se canceló por falta de memoria antes de codificar. La segunda pasó el control de memoria tras una espera fuera del cronómetro. Se midió la codificación de extremo a extremo con la inicialización incluida.

| Ruta | Segundos | fps | Bytes de vídeo | PSNR dB | VMAF |
|---|---:|---:|---:|---:|---:|
| CPU SIMD | 89,618 | 1,071 | 1 047 909 | 53,035 | 97,226 |
| AV2 híbrido con early3 | 56,909 | 1,687 | 1 092 835 | 52,426 | 96,720 |

La velocidad aumentó un 57,48 %, equivalente a ahorrar un 36,50 % del tiempo. El tamaño subió un 4,29 % y el VMAF bajó 0,505 puntos. Las métricas se calcularon tras el mapeo a SDR de 1080p. AVM verificó los 96 fotogramas híbridos a 10 bits, con CICP 9/16/9, rango limitado y masterización HDR10. El banco no detectó errores de dispositivo durante la prueba. Se registraron 106 muestras de la RTX en el híbrido, con uso medio del 4,63 %, pico del 37 % y máximo de memoria de 506 MiB. Es telemetría de todo el dispositivo. En la pasada CPU solo el 25 % de las lecturas de GPU fueron válidas.

La GPU marcó 690 792 referencias en 182 288 bloques. La protección por coste conservó 64 574. Se filtraron 457 179 referencias en uno o más grupos. La selección de modos de SVT estuvo activa durante 31,76 s, de los cuales 15,50 s fueron exclusivos de esa etapa. Los intervalos de GPU sumaron 2,23 s. Para duplicar la velocidad en esta muestra hace falta bajar a 44,81 s, una reducción adicional de 12,10 s.

La prueba anterior con key3 sin filtrado anticipado tardó 54,32 s y su CPU tardó 83,43 s. Ambas rutas tardaron más en esta ronda. El cociente mejoró de 1,54× a 1,57×, pero estas mediciones separadas no permiten atribuir una mejora al filtrado. Se mantiene desactivado por defecto. El banco marcó `screenPassed=false`. Faltan rondas alternadas, varias escenas, al menos 60 s por pasada y 2× de forma sostenida.

## AV2 3.03 · Cuándo detener la evaluación rápida de candidatos

El shader calcula el error de la predicción entera ganadora sobre las referencias de preanálisis y la energía de la fuente, ambas centradas sobre la media. Se conserva un byte por cuadrante de 32×32. Los siete bits bajos guardan uno más el techo de la varianza del error por píxel. Cero indica una región parcial o una varianza superior a 126. El bit alto indica que el doble de la energía residual más 2048 es menor que la energía de la fuente. Con acumuladores de 32 bits, el término del cuadrado de la suma se obtiene por cociente y resto de la división entre 1024. La referencia de C++ usa 64 bits. El mapa usa cuatro bytes por baldosa en una región libre de la salida existente y reutiliza la memoria de trabajo de la búsqueda. No añade envíos.

En PD1, SVT toma la cota más alta de los cuadrantes de cada bloque de al menos 16×16 y desactiva la regla si algún cuadrante carece de datos o supera el máximo de la política. Se compara con la distorsión de luminancia del mejor candidato rápido de la clase en los píxeles reconstruidos. En inter se exige una alternativa superviviente con error suficientemente bajo. En intra se exige la ventaja temporal en todos los cuadrantes y un error espacial superior al umbral. Se mantienen las pruebas de skip, TIP e intraBC. Se excluyen imágenes intra, regiones forzadas, raíces de región, segmentos sin pérdidas y árboles separados de croma.

| Opción | Auditoría | Capa mínima | Varianza máxima | Margen por píxel | Intentos sin mejora |
|---|---|---:|---:|---:|---:|
| stop1 | stop2 | 2 o última | 24 | 2 | 4 |
| stop3 | stop4 | 1 o última | 64 | 6 | 2 |

Se usa el sufijo tras `-rank17-contest5-angle1-key3` y se excluyen las pruebas con transformadas y `early`. Las auditorías comparan cada byte con C++, dejan actuar a SVT y registran el tiempo de los candidatos que se omitirían. El recuento de ganadores se refiere a decisiones locales del bloque. La marca se asigna por índice del candidato y se comprueba al terminar la decisión. Los tiempos sumados de trabajadores se solapan entre sí. No representan segundos de vídeo ahorrados.

La prueba sintética comprobó 720 cuadrantes, 576 con estimación válida, en dos órdenes de referencias, sin diferencias ni avisos de sincronización. El lector de perfiles rechazó 96 historiales inconsistentes. Con 16 cuadros de 642×362 cada auditoría contrastó 3960 cuadrantes y reprodujo los 20 939 bytes de control. Las opciones activas 1 y 3 dieron 20 999 y 21 211 bytes respectivamente.

### Auditoría en los primeros 24 cuadros de tip96 a 3840×2160

SwiftShader con validación, CDEF en SVT y stop4 reprodujo el vídeo de control con key3 byte por byte. Las 187 680 estimaciones coincidieron con el cálculo independiente en C++.

| Clase | Candidatos elegibles | Omitibles | Ya descartados por SVT | Mejoraban su clase | Ganadores locales | Tiempo acumulado omitible |
|---|---:|---:|---:|---:|---:|---:|
| Intra sin líneas adicionales | 51 408 | 15 305 | 13 031 | 2 148 | 318 | 19,69 ms |
| Inter sin vector nuevo | 227 510 | 66 706 | 47 167 | 12 540 | 8 893 | 290,29 ms |
| Inter con vector nuevo | 435 017 | 86 981 | 53 091 | 9 023 | 2 265 | 180,01 ms |

La auditoría marcó 168 992 de 713 935 candidatos elegibles. De ellos, 11 476 ganaron la decisión local en SVT. La clase inter sin un vector nuevo aporta la mayoría de esas coincidencias. El trabajo de evaluación rápida marcado sumó 0,490 s de los 25,63 s acumulados entre trabajadores de PD1. La auditoría mide qué pasaría sobre el recorrido original. Activar el recorte puede cambiar las decisiones posteriores y el árbol de particiones.

### Resultado al activar la parada

La herramienta `benchmarks/av2-work.ps1` compara contadores de PD1 en imágenes inter. Requiere perfiles con `VKCF_AV2_DETAIL=1`, vídeo IVF, JSON de perfil y clip.mkv en cada directorio. Verifica el flujo de vídeo de entrada con FFmpeg mediante copia de paquetes. Los cuatro clips coincidieron en el hash SHA-256 `94cbc92186abc3343e65bd5b0ac38b1e8a76e35c46b56191c1a20e9a4b48aabd`. El modo de auditoría conservó los recuentos del control.

| Ruta en 24 cuadros | Vídeo en bytes | VMAF SDR 1080p | PSNR 4K | Candidatos evaluados en PD1 inter | Finalistas |
|---|---:|---:|---:|---:|---:|
| CPU SIMD | 423 707 | 98,563 | 51,369 | — | — |
| key3 de control | 444 021 | 98,381 | — | 2 991 184 | 88 619 |
| stop1 | 444 613 | 98,230 | 50,859 | 2 991 934 | 89 323 |
| stop3 | 449 806 | 98,290 | 50,829 | 2 876 593 | 90 419 |

El modo 1 omitió 27 519 intentos pero el recorrido resultante produjo 576 bloques, 750 evaluaciones rápidas y 704 finalistas adicionales respecto a key3. El modo 3 omitió 184 903 intentos y redujo el total neto en 114 591 evaluaciones y 353 435 520 píxeles. A la vez añadió 1 700 bloques y 1 800 finalistas. Frente a CPU aumentó un 6,16 % el tamaño y se descartó para producción. El modo 1 subió un 4,93 % y perdió 0,333 VMAF. Ambas opciones quedan desactivadas por defecto.

Se añadieron 1080 comparaciones sintéticas adicionales con diferencias de −255, +255 y columnas alternas, reutilizando identidades y direcciones de memoria. Se comprobaron tanto los límites aritméticos como la invalidación de datos previos.

### Verificación física y comparación con CPU SIMD

La API de fotogramas con stop1 produjo un IVF idéntico en SwiftShader y en la RTX 5070 Laptop para los primeros 16 cuadros 4K de tip96, LP 3, CRF 132 y preset 5. El vídeo de 298 064 bytes tiene SHA-256 `C5A42FAFF844F03865E0B82FA3500E17A235FB9E83E03807E6BA4E1501E9126C`. Se completaron los 420 envíos. El mayor intervalo de GPU registrado fue 13,82 ms. AVM confirmó los 16 cuadros con 10 bits, rango limitado, CICP 9/16/9 y masterización HDR10.

Se midieron después 96 cuadros de tip96 a 3840×2160 en la misma serie, por orden CPU, key3 y key3-stop1. Se usó FFmpeg con LP 0, preset 5, CRF 132, memoria mapeada y filtro CDEF por bandas. Los tiempos incluyen el arranque de cada proceso y excluyen la evaluación posterior de calidad. La comparación de PSNR se hizo en resolución original y la de VMAF tras el mapeo a SDR de 1080p.

| Ruta | Segundos | fps | Velocidad frente a CPU | Bytes de vídeo | PSNR 4K | VMAF |
|---|---:|---:|---:|---:|---:|---:|
| CPU SIMD | 81,773 | 1,174 | 1,000× | 1 047 909 | 53,035 | 97,226 |
| key3 | 53,036 | 1,810 | 1,542× | 1 091 870 | 52,424 | 96,652 |
| key3-stop1 | 55,798 | 1,720 | 1,466× | 1 093 918 | 52,426 | 96,696 |

La salida de CPU y la de key3 conservaron los respectivos hashes de la serie 3.01. AVM verificó los dos vídeos híbridos de 96 cuadros con 10 bits, rango limitado y masterización HDR10 sin errores. Frente a CPU, key3 subió un 4,20 % de tamaño y perdió 0,573 VMAF. Con stop1 subió un 4,39 % y perdió 0,530 VMAF. La cobertura válida de las muestras de GPU durante el control CPU fue del 37,78 %.

Con stop1 se omitieron 75 209 candidatos, pero la selección de modos estuvo activa 31,61 s frente a 29,89 s de la ruta habitual. El tiempo total subió un 5,21 % y el tamaño creció en 2048 bytes. Esta ronda no demuestra una ventaja de stop1. Para mejorar el tiempo total conviene evitar ramas completas de la evaluación final y medir cambios en el número de finalistas. Las dos variantes siguen siendo experimentales.

La telemetría de la RTX para key3 tuvo 102 muestras válidas, media del 4,60 %, pico del 38 % y máximo de 508 MiB. En stop1 tuvo 105 muestras válidas, media del 4,51 %, pico del 37 % y máximo de 506 MiB. Son lecturas de todo el dispositivo. En la GPU los intervalos medidos sumaron 2,35 y 2,22 s respectivamente.

Para 2× con este control CPU se requiere bajar a 40,89 s. Al perfil más rápido de la serie le faltan 12,15 s. La prueba fue una sola ronda en una escena y ambas pasadas híbridas duraron menos de un minuto. El objetivo de velocidad y estabilidad sostenidas sigue pendiente.

## AV2 3.04 · Árboles de partición adicionales para PD0

El objetivo es sustituir búsquedas iniciales completas en los superbloques de referencia que el perfil habitual devuelve a SVT. La regla de parada de la lista de candidatos de 3.03 queda desactivada. Se reutiliza su cálculo de varianza del error de movimiento sobre la luminancia de preanálisis. La comparación con los píxeles reconstruidos y la decisión final de partición siguen en SVT.

### Implementación

En Vulkan cada grupo de 128 hilos prepara hasta 32 árboles. Un hilo combina los cuatro SAD mínimos de 32×32, el SAD de la mejor opción de 64×64 y el máximo de las cuatro varianzas de error. Las regiones de varianza alta, con un hijo difícil o con una ventaja suficiente de los hijos se dividen en cuatro hojas de 32×32. Cuatro hilos pueden unir las regiones de 64×64 en una sola de 128×128 cuando coinciden la referencia y el vector y todos tienen error bajo. La salida de cuatro bytes por árbol indica la división y la cantidad de regiones difíciles. Las raíces parciales devuelven cero. Una barrera entre cómputos hace visibles las varianzas antes de la reducción. La operación añade un despacho dentro del mismo envío. Solo regresan las palabras del árbol adicional, sin leer a la CPU el mapa de varianzas.

En el codificador se intenta primero el camino habitual de PD0. Solo ante un rechazo se considera la nueva propuesta para un superbloque completo de 128×128 o 256×256. Se validan todos los nodos antes de modificar el mapa que usa PD1. Las imágenes intra, de capa cero, de capa máxima y los superbloques parciales mantienen su recorrido habitual. El contador `field.restored_trees` sigue describiendo los rechazos del filtro previo. Para calcular la cobertura final se usan `field.pd0_replaced` y `pd0.calls`.

- `-seed1` exige capa temporal 2 o superior y ningún nodo difícil de 64×64.
- `-seed3` también admite capa 1 sin nodos difíciles. En capas superiores admite hasta uno por superbloque de 128×128 o dos en 256×256.
- `-seed5` conserva los requisitos de admisión de seed3. En nodos de 64×64 que no se consideran difíciles solo divide cuando el SAD más bajo supera la suma de los hijos más 2400 y un cuarto de dicha suma. Así se limita el crecimiento de la segunda búsqueda. En seed1 y seed3 basta con superar la suma más 768 y un doceavo de ella o una varianza mayor que 20.
- `-seed2`, `-seed4` y `-seed6` mantienen PD0 en SVT cuando la propuesta es nueva. Comparan el cálculo Vulkan con una referencia de C++ y muestrean el tamaño de bloque elegido por SVT cada 16 píxeles en ambas direcciones. El tiempo de PD0 de estas regiones suma el trabajo de hilos que pueden solaparse.

Se añade el sufijo a `-rank17-contest5-angle1-key3`. El banco rechaza una auditoría sin el control idéntico en la misma ronda. Las opciones quedan desactivadas por defecto. El modo de sesión se controla también con `VKCF_AV2_SEED`.

### Validación de la propuesta

La validación Vulkan y de sincronización con SwiftShader pasó 125 árboles sintéticos de regiones uniformes, mixtas, difíciles y bordes parciales, incluidos 50 casos de comparación de umbrales. El lector de resultados rechazó 162 perfiles alterados. En 16 cuadros de 642×362 cada auditoría cotejó 270 raíces y reprodujo los mismos 20 939 bytes del control. Los modos activos 1 y 3 aplicaron respectivamente 1 y 15 superbloques y produjeron 21 016 y 20 835 bytes.

En los primeros 24 cuadros UHD de tip96, con LP 0 y CDEF en SVT, seed4 conservó la salida binaria del control key3. Se verificaron 11 730 raíces sin diferencias entre la GPU por software y C++. En 893 superbloques consultados hubo 256 propuestas, equivalentes al 12,14 % de las 2108 llamadas de PD0 restantes. Se propusieron 5588 hojas de 32×32, 2679 de 64×64 y 5 de 128×128. Coincidieron con el tamaño de SVT 20 616 de 65 536 posiciones muestreadas (31,46 %). Los tiempos de CPU de estas propuestas sumaron 607,62 ms de los 5550,98 ms de PD0 en esta auditoría.

### Resultados en la prueba corta

Sobre 24 cuadros de tip96 se evaluaron las políticas 1, 3 y 5. Las tres ejecuciones activas se realizaron con Vulkan por software y validación de sincronización, con CDEF en SVT, CRF 132 y preset 5. Los cambios de trabajo se calcularon con `benchmarks/av2-work.ps1` respecto a key3 sin el nuevo árbol. Todos los perfiles cubrieron 3615 búsquedas iniciales entre CPU y GPU. Para cada fila activa AVM verificó 24 cuadros de 10 bits, CICP 9/16/9, rango limitado y masterización HDR10. VMAF se calcula en SDR de 1080p, PSNR en 4K.

| Perfil | PD0 CPU | PD0 GPU | Δ candidatos rápidos | Δ finalistas | Bytes | Δ tamaño frente a CPU | VMAF |
|---|---:|---:|---:|---:|---:|---:|---:|
| CPU SIMD | — | — | — | — | 423 707 | 0 % | 98,563 |
| key3 | 2108 | 1507 | 0 | 0 | 444 021 | +4,79 % | 98,381 |
| seed1 | 1981 | 1634 | +24 227 | +1792 | 445 292 | +5,09 % | 98,317 |
| seed3 | 1852 | 1763 | +74 672 | +4223 | 447 325 | +5,57 % | 98,301 |
| seed5 | 1852 | 1763 | +62 686 | +2022 | 445 079 | +5,04 % | 98,292 |

Al pasar de seed3 a seed5 las hojas nuevas de 32×32 bajaron de 5588 a 1584 y las de 64×64 subieron de 2679 a 3680. Las de 128×128 siguieron en cinco. El número de píxeles evaluados rápidamente creció en 45 610 624 respecto al control key3. Ninguna política nueva respetó el margen del 5 % en los 24 cuadros. En esta prueba SVT desactiva TIP y el uso de Vulkan por software excluye una conclusión de rendimiento en la RTX.

En el clip de 642×362, seed6 comprobó 270 raíces y conservó el hash de control. Hubo 564 coincidencias con SVT en los 15 superbloques propuestos, frente a 532 con seed4. En modo activo seed5 produjo 21 008 bytes. La suma de búsquedas iniciales permaneció en 288 para los siete perfiles, incluidos el control y las auditorías.

### Comprobación física en la RTX 5070 Laptop

En 16 cuadros 4K con la API de fotogramas, LP 3 y seed5, la referencia por software y la RTX coincidieron en la salida y en los contadores de partición por capa. El SHA-256 del IVF de 298 442 bytes fue `92F3E76D2060EF822A6877C18141C672A1536F3A1AC3F6EAD28045A72940E014`. Hubo 133 superbloques nuevos de 419 consultados, con 412 hojas de 32×32, 2013 de 64×64 y tres de 128×128. El total delegado fue 1154 de 2535 búsquedas PD0. Terminaron los 420 envíos, incluidos 360 para los mapas de CDEF y ocho para búsquedas conjuntas. El intervalo de GPU más largo fue de 10,61 ms. El decodificador confirmó 16 cuadros, profundidad de 10 bits, rango limitado, CICP 9/16/9 y masterización HDR10.

### Comparación en 96 cuadros 4K

Una ronda consecutiva de CPU SIMD, key3 y key3-seed5 sobre tip96. Se usó preset 5, CRF 132, LP 0 y la ruta de FFmpeg con CDEF por bandas para Vulkan. El plan de energía se conservó. Los tiempos de extremo a extremo incluyen la preparación de cada proceso y excluyen el cálculo posterior de métricas. La columna de VMAF usa el mapeo tonal a SDR de 1080p. El PSNR se mide en resolución original.

| Motor | Tiempo (s) | fps | Frente a CPU | Bytes de vídeo | PSNR 4K | VMAF |
|---|---:|---:|---:|---:|---:|---:|
| CPU SIMD | 84,123 | 1,141 | 1,000× | 1 047 909 | 53,035 | 97,226 |
| key3 | 54,892 | 1,749 | 1,533× | 1 091 870 | 52,424 | 96,652 |
| key3-seed5 | 52,739 | 1,820 | 1,595× | 1 100 769 | 52,415 | 96,675 |

Los controles de CPU y key3 coincidieron byte por byte con los controles de 3.01. AVM verificó los dos vídeos híbridos de 96 cuadros con CICP 9/16/9, rango limitado, profundidad de 10 bits y masterización HDR10. Seed5 dio +59,51 % de velocidad frente a CPU, −0,551 VMAF y +5,044 % de tamaño. El límite de 1 100 304 bytes se superó en 465 bytes. La ronda no cumple el criterio de tamaño ni el de velocidad sostenida.

Seed5 preparó 48 450 raíces. Aceptó 1564 de 3900 superbloques adicionales consultados, con 8404 hojas de 32×32, 22 827 de 64×64 y 24 de 128×128. La cobertura de PD0 pasó de 6780 a 8344 de 13 335 búsquedas (50,84 % a 62,57 %). La CPU pasó de 6555 a 4991 llamadas de PD0. Los tiempos acumulados de los trabajadores cambiaron de 18,78 a 15,02 s en PD0 y de 77,55 a 78,28 s en PD1.

El tiempo total bajó 2,153 s respecto a key3. La preparación registrada bajó de 2,195 a 0,443 s. Si se descuenta esta preparación a ambas variantes, la diferencia de velocidad estimada es de solo +0,77 %. El orden de una única ronda impide atribuir ese ahorro únicamente a los cambios de particionado.

La telemetría de todo el dispositivo alcanzó 105 muestras válidas en key3, con uso medio del 5,54 %, máximo del 39 % y 508 MiB de pico. Seed5 tuvo 102 muestras válidas, 5,35 % de media, 50 % de pico y 508 MiB. Los intervalos de GPU registrados sumaron 2,46 y 2,32 s respectivamente. En el control de CPU la cobertura válida de GPU fue del 36,96 %.

### Escena de acción de 240 fotogramas 4K

Ronda consecutiva sobre action240 con los mismos ajustes. Se verificó el flujo de entrada con ffprobe. La fuente FFV1 es de 3840×2160, luminancia de 10 bits, PQ y primarias BT.2020. Cada codificación duró más de 60 s. El fragmento contiene 240 fotogramas y dura 10,01 s de reproducción.

| Motor | Tiempo (s) | fps | Frente a CPU | Bytes de vídeo | PSNR 4K | VMAF SDR 1080p |
|---|---:|---:|---:|---:|---:|---:|
| CPU SIMD | 152,445 | 1,574 | 1,000× | 984 448 | 54,089 | 95,507 |
| key3 | 76,457 | 3,139 | 1,994× | 1 030 120 | 53,632 | 94,818 |
| key3-seed5 | 93,877 | 2,557 | 1,624× | 1 049 341 | 53,594 | 94,670 |

El perfil habitual dio +99,39 % de velocidad, +4,64 % de tamaño y −0,690 VMAF. Le faltaron 0,234 s para duplicar la velocidad del control. Seed5 dio +62,39 % frente a CPU, +6,59 % de tamaño y −0,838 VMAF. Tardó un 22,78 % más que key3.

Seed5 sustituyó 1904 búsquedas adicionales de 2383 consultadas. La cobertura de PD0 pasó de 24 977 a 26 881 de 33 150. Los trabajadores de PD0 acumularon 15,35 s en key3 y 12,62 s en seed5. En PD1 aumentaron de 86,26 a 104,65 s. La selección de modos estuvo activa durante 38,21 y 44,90 s respectivamente. El mínimo de RAM libre fue 4096 MiB en key3 y 781 MiB en seed5. La presión de memoria y el orden de la ronda impiden aislar por completo el coste del cambio.

La RTX registró 146 muestras válidas en key3, con media del 6,68 %, máximo del 49 % y 506 MiB de pico. En seed5 registró 177 muestras, 5,68 % de media, 48 % de máximo y 506 MiB de pico. Los intervalos de GPU sumaron 4,99 y 5,02 s. La cobertura válida de telemetría de GPU en el control CPU fue del 37,80 %. Las lecturas incluyen toda la actividad del dispositivo.

AVM verificó los tres IVF de principio a fin. Cada uno devolvió 240 cuadros, cero errores y dos registros de masterización idénticos a los de la fuente, con CICP 9/16/9, rango limitado y profundidad de 10 bits. La comprobación inicial esperaba un único registro como en tip96. Se corrigió la expectativa a los dos que tiene el control de 240 cuadros y se mantuvo la verificación de cada valor mediante `benchmarks/av2-color.cpp`.

Se conserva key3 sin árboles adicionales como referencia experimental. Ninguna variante cumple el conjunto de requisitos. Queda pendiente demostrar al menos 2× en todas las rondas en distintas escenas, con una pérdida de VMAF inferior a un punto y un tamaño hasta un 5 % mayor. Las cifras no justifican iniciar la conversión completa.

## 3.05 · Acceso directo a los planos de CDEF

La opción de sesión `VKCF_AV2_CDEF_DIRECT=1` permite al filtro CDEF leer directamente los planos de SVT cuando procesa las pruebas de luma y croma en Vulkan. Se limita a los modos 69 y 71 con YUV 4:2:0 de 10 bits, anchura alineada a 16 muestras, paso suficiente por plano y CCSO inactivo. La preparación copia cada fila desde la imagen original o reconstruida a la memoria de subida con su propio paso. Los segmentos de búsqueda consultan la misma imagen inmutable. Tras la barrera del último segmento, el filtro escribe en la reconstrucción de SVT. Se conserva la transferencia por bandas y el mapa compacto de resultados.

SVT solo libera memoria propia. En la ruta directa la primera reserva contiene el mapa y las cinco restantes quedan vacías. Las vistas de los píxeles duran hasta que termina el filtro de esa imagen. El contador `cdef_view.host_copy_bytes_saved` expresa el volumen útil de copias evitadas en RAM, sin duplicar lectura y escritura. Cada preparación ahorra seis bytes por píxel de luma y la aplicación otros tres. Los fotogramas sin pruebas de croma quedan fuera del contador. El dato no estima el tráfico PCIe ni el consumo de VRAM.

El banco admite el sufijo `-direct1` tras `-rank17-contest5-angle1-key3` o `-key1`. Requiere el perfil sin sufijo en la misma ronda y comprueba el SHA-256 de los archivos, el número de envíos y la contabilidad de bytes. La ruta queda desactivada por defecto.

### Comprobaciones

- En 642 × 362 el ancho interno sin alineación de 16 mantuvo las copias. Cuatro preparaciones de croma usaron el camino de reserva. El primer ensayo identificó correctamente que no se estaba acelerando nada. Se repitió con `-DirectAudit -ExpectFallback -StreamBands -FusedBatch 1 -Compact` y los dos archivos dieron el mismo SHA-256.
- En 16 imágenes UHD con LP 3 y la API de fotogramas, SwiftShader y la RTX produjeron exactamente el archivo de control anterior. El verificador AVM confirmó 10 bits, BT.2020, PQ, rango limitado, MDCV y 16 imágenes sin errores. Se evitaron 298 598 400 bytes en RAM y todavía se subieron 265 420 800 bytes de CDEF.
- La prueba física completó 420 lotes, 360 de mapa CDEF y 8 búsquedas conjuntas. El mayor intervalo de GPU fue de 10,38 ms. Con seis filas de bloques, fusión de un grupo y transferencia compacta por bandas, los máximos de subida y lectura fueron 1 136 640 y 184 320 bytes por envío. No se observaron errores de validación ni de sincronización en esta prueba.

### Primera comparación en 4K

Se midieron tres pasadas consecutivas de tip96 en modo Silent, una por ruta, con 96 imágenes UHD, preset 5, LP 0, CRF 132, la misma fuente y el mismo FFmpeg. El tiempo incluye el arranque. Las dos variantes Vulkan siguen trabajando con la CPU.

| Ruta | Segundos | FPS | Velocidad frente a SIMD | Bytes | PSNR 4K | VMAF |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 86,907 | 1,105 | 1,000× | 1 047 909 | 53,035 | 97,226 |
| Vulkan key3 | 66,371 | 1,446 | 1,309× | 1 091 870 | 52,424 | 96,652 |
| Vulkan key3 directo | 62,415 | 1,538 | 1,392× | 1 091 870 | 52,424 | 96,652 |

VMAF se calcula en 1080p tras el mapeo de tonos. Ambos flujos híbridos coincidieron byte por byte, también con la referencia guardada. AVM decodificó los 96 fotogramas de cada salida híbrida sin errores y verificó CICP 9/16/9, 10 bits y un registro MDCV por salida. El coste frente a CPU fue de 0,573 VMAF y un 4,195 % más de tamaño.

De las 48 preparaciones de CDEF, 41 hicieron pruebas de croma. Se usaron 38 vistas y tres reservas. En las 38 aplicaciones directas se evitaron en total 2 836 684 800 bytes en RAM. Los trabajadores de preparación bajaron de 2359 a 1809 ms. La aplicación pasó de 1375 a 1425 ms. El tiempo de pared dedicado a selección de modos aún fue de 36,24 s. No se puede atribuir toda la diferencia de 3,96 s entre ejecuciones a las copias.

Se registraron 128 muestras de GPU en key3 y 121 en directo. Las medias del dispositivo fueron 5,41 % y 4,69 %, con picos del 42 % y 508 MiB en ambos casos. La cobertura de telemetría de la CPU fue del 36,46 %. Los intervalos medidos en GPU sumaron 2607 y 2403 ms. El mínimo de RAM libre fue 2897 y 2518 MiB respectivamente. La variante directa esperó 27,32 s antes de la medición para recuperar margen de memoria.

Con 1,392× en esta escena ya se incumple la meta de 2× en todas las escenas. Una ronda no demuestra estabilidad. La ruta permanece experimental.

### Escena de acción de 240 fotogramas

Se mantuvieron las opciones de la prueba anterior y el orden CPU, key3 y key3 directo. El banco esperó a que hubiera al menos 9500 MiB de RAM y 8400 MiB de margen de memoria comprometida antes de cada ejecución. Las esperas previas fueron de 131,35 s, 154,54 s y 0 s. Se excluyen del tiempo de codificación. Las tres mediciones temporales resultaron válidas.

| Ruta | Segundos | FPS | Velocidad frente a SIMD | Bytes | PSNR 4K | VMAF |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 171,230 | 1,402 | 1,000× | 984 448 | 54,089 | 95,507 |
| Vulkan key3 | 77,528 | 3,096 | 2,209× | 1 030 120 | 53,632 | 94,818 |
| Vulkan key3 directo | 75,118 | 3,195 | 2,279× | 1 030 120 | 53,632 | 94,818 |

Los tres archivos coinciden con sus controles verificados en 3.04, usando la salida key3 para ambas variantes híbridas. La ruta directa conserva exactamente el vídeo del híbrido anterior. La pérdida frente a CPU fue de 0,690 VMAF y el aumento de tamaño fue del 4,639 %. La comprobación adicional de la salida directa con AVM devolvió 240 fotogramas sin errores y dos mensajes MDCV correctos, con CICP 9/16/9, 10 bits y rango limitado.

De 98 preparaciones, 86 realizaron pruebas de croma, 79 con vistas directas y siete con copias. Se evitaron 5 897 318 400 bytes en RAM. El tiempo acumulado de preparación bajó de 3317 a 2955 ms y el de aplicación de 1292 a 1106 ms. La selección de modos pasó de 38,67 a 38,92 s de pared. El rendimiento total observado mejoró un 3,21 % sobre key3 en esta pasada.

La RTX registró 144 y 147 muestras, con medias del 7,51 % y 8,48 %, máximos del 40 % y 52 % y picos de 506 MiB en las dos rutas. La suma de intervalos de GPU pasó de 5010 a 5476 ms. El muestreo del dispositivo durante CPU cubrió un 38,80 %. Los mínimos de RAM libre fueron 556, 3730 y 3377 MiB. La presión de memoria fue mayor en CPU y su tiempo creció respecto a la versión anterior. El incremento sobre SIMD no puede atribuirse solo a la optimización de CDEF.

En los dos clips juntos, 258,138 s en CPU y 137,533 s en híbrido directo equivalen a 1,877×. Es una comparación de una ronda por escena en orden fijo. Ningún perfil supera el requisito de 2× reproducible en ambas escenas. Shang-Chi permanece pendiente. El siguiente trabajo se centra en el coste de las predicciones de la segunda etapa de selección de modos en los bloques inter.

## 3.06 · Selección de movimiento afín en la segunda etapa de decisión

Se extendió la pasada de movimiento de Vulkan para estimar, por referencia, si compensa evaluar una deformación. En cada región de 64 × 64, 28 invocaciones procesan hasta siete referencias en cuatro cuadrantes. Cada una lee los 16 vectores de los bloques de 8 × 8 de un cuadrante de 32 × 32. El shader calcula cuánta variación explica un modelo afín después de quitar el desplazamiento medio y cuánto mejora el error al subdividir. Si la señal afín es débil y la división gana poco, propone limitar las deformaciones de esa referencia. La decisión se basa en originales y es aproximada.

El resultado ocupa un bit por referencia y cuadrante. Se reutiliza el espacio del mapa de terminación anticipada. No se añade otro envío a Vulkan. La selección requiere acuerdo en todos los cuadrantes del bloque y un candidato superviviente de la misma clase con error de luma bajo. Se protegen el primer candidato, las predicciones compuestas, los bloques sin pérdidas, los bordes parciales y los modos de copia interna. El filtro no afecta a candidatos intra.

| Opción de sesión VKCF_AV2_STOP | Selección | Uso |
| --- | --- | --- |
| 5 | Conservadora | Descarte activo |
| 6 | Conservadora | Auditoría sin descartar |
| 7 | Amplia | Descarte activo |
| 8 | Amplia | Auditoría sin descartar |

Las políticas nuevas reemplazan la terminación anticipada anterior mientras están activas. Se usan tras `-rank17-contest5-angle1-key3` con `-stop5` o `-stop7`. Ambos modos activos pueden añadir `-direct1`. El banco exige el control de la misma ronda para contrastar cada auditoría y cada ejecución de CDEF directo. La ruta base sigue disponible sin los sufijos.

### Validación de los cálculos

El cálculo independiente de C++ utiliza diferencias por parejas en lugar de la identidad de varianza que usa el shader. Las dos variantes coincidieron en las 90 regiones sintéticas, incluidas 18 de borde. Las pruebas de integridad rechazaron 192 perfiles de terminación inconsistentes y descartes intra indebidos. El shader pasó la validación SPIR-V para Vulkan 1.1.

En la prueba de 642 × 362 con SwiftShader y CDEF a cargo de SVT, las dos auditorías comprobaron 3960 cuadrantes cada una. La regla conservadora habría omitido 20 candidatos y ningún ganador local. La amplia habría omitido 126 candidatos y un ganador local. Control, auditorías y modos activos generaron el mismo archivo. Un ganador local puede formar parte de una partición que el codificador termina descartando.

### Muestra 4K de 16 fotogramas

En la auditoría amplia, 122 400 cuadrantes coincidieron con C++. Se propuso omitir 18 139 candidatos. SVT rechazó 14 068 de ellos por distorsión, 1451 mejoraron el coste de su clase y 420 acabaron ganando la decisión local. Los trabajadores dedicaron 64,72 ms en conjunto a los candidatos señalados. La auditoría conservó la salida de control y todos los recuentos de trabajo.

| Medida de PD1 en imágenes inter | Control | Opción 7 |
| --- | ---: | ---: |
| Candidatos evaluados | 2 110 606 | 2 081 553 |
| Predicciones con deformación u otros modos complejos | 354 007 | 334 351 |
| Píxeles evaluados en estos modos | 1 001 838 336 | 984 168 704 |
| Bloques evaluados | 49 607 | 49 425 |
| Finalistas | 56 335 | 56 226 |
| Bytes de vídeo | 297 054 | 298 859 |

La opción 7 omitió directamente 25 710 candidatos en la selección de 16 imágenes. Al cambiar decisiones cambian también los bloques y candidatos posteriores. El descenso neto en predicciones complejas fue del 5,55 %, pero el de píxeles en esas predicciones fue solo del 1,76 %. La reducción total de candidatos fue del 1,38 %. Los contadores de ganadores perdidos solo se miden en las auditorías.

SwiftShader y la RTX, tanto con CDEF directo como con copias, coincidieron en el archivo de la opción 7. En la RTX se validaron 420 lotes por ruta, con 360 envíos de mapa CDEF, ocho búsquedas conjuntas y máximos de 1 136 640 bytes de subida y 184 320 de lectura por envío. Los máximos de tiempo GPU fueron 13,09 y 13,91 ms. La salida directa pasó la decodificación AVM de los 16 fotogramas con BT.2020, PQ, rango limitado, 10 bits y MDCV. El equipo permaneció en Silent.

### Calidad y límites de la medición

En la muestra con LP 3, preset 5 y CRF 132, la versión anterior obtuvo 97,9758 VMAF y 50,7062 dB de PSNR. La opción 7 con CDEF directo obtuvo 97,9111 VMAF y 50,7078 dB. El tamaño aumentó un 0,608 %. VMAF se midió en 1080p tras mapear a SDR y PSNR en 4K. Esta comparación aislada usa el control híbrido y no certifica el objetivo frente a CPU SIMD.

En loop306-96, la CPU SIMD con LP 0 completó las 96 imágenes en 104,531 s y generó el mismo archivo que en 3.05. El banco interrumpió la ronda antes de la primera prueba Vulkan. Tras 190 s de espera quedaban 4745 MiB de margen de memoria comprometida y 7488 MiB de RAM libre, frente a los 7700 y 7100 MiB previstos. La serie se conserva como incompleta. La RTX estaba libre después y no se encontró ningún proceso de conversión activo. La restricción fue la memoria del sistema. No se utiliza ese tiempo de CPU para calcular un cociente con otra ronda.

Para reproducir el análisis, `tests/av2_cdef_isolation.ps1 -AffineAudit` compara el control y las cuatro políticas sobre el controlador Vulkan de software indicado por el usuario. `benchmarks/av2-work.ps1` con perfiles detallados permite separar la cantidad de candidatos señalados del cambio real de bloques, predicciones, píxeles y finalistas. Las opciones siguen desactivadas por defecto.

## 3.07 · Memoria de las imágenes y los bloques finales

La opción `VKCF_AV2_FRAME_STORAGE=1` requiere `VKCF_AV2_MAPPED=1`. Mantiene las colas, referencias, trabajadores y parámetros de SVT. Las tablas de movimiento, estimación de tasa, costes CDEF y mapas del framework se asignan en las vistas de archivos temporales de la sesión. Los bloques finales se reservan a medida que se necesitan. La sesión conserva sus direcciones hasta que SVT termina, incluso si otro hilo libera la imagen. La alineación de cada reserva pasa de 64 KiB a 4 KiB. Los archivos se siguen creando por tramos con eliminación automática al cerrar. Esta opción usa almacenamiento local y memoria del sistema, no incrementa la VRAM de la GPU.

Se evita reservar el arreglo heredado `cdef_dir_data`. En esta versión del código de SVT solo aparecen su declaración, reserva y liberación. El parche comprueba los usos antes de modificar el código. Los mapas que realmente utiliza el filtro se mantienen.

La primera integración por software falló al ampliar el mapa de movimiento en el productor de imágenes. Esa ruta aún llamaba a la liberación estándar del heap al sustituir la vista mapeada. Se corrigió la propiedad tanto al ampliar como al destruir el mapa. Se repitió la prueba de 642 × 362, que amplió 16 de los mapas iniciales y terminó con cero reservas pendientes en las dos configuraciones de CDEF.

### Verificación

- La prueba C++ asignó desde cuatro hilos 256 grupos del tamaño de un grupo real de bloques finales. Verificó las distancias entre reservas, los datos escritos y la liberación en otro hilo. Pasó tres ejecuciones.
- La validación de perfiles rechazó 17 mediciones incompletas o contradictorias. El banco exige la misma política de memoria en los dos lados de la comparación. La tabla de resultados registra tanto los máximos de memoria comprometida como de RAM residente.
- Con `benchmarks/av2-frame-storage.ps1 -Control <ruta sin extensión> -Packed <ruta sin extensión>` se comprueban los contadores de ambas ejecuciones y la igualdad exacta de los dos archivos IVF. Se debe utilizar la misma compilación, fuente y configuración. Las pruebas físicas se repiten con el modificador `-FrameStorage` en `tests/av2_device_probe.ps1`.

| Medición | Control | Tablas mapeadas | Ahorro |
| --- | ---: | ---: | ---: |
| CPU, 642 × 362, memoria privada máxima | 270,72 MiB | 234,04 MiB | 36,68 MiB |
| CPU, 642 × 362, RAM residente máxima | 255,39 MiB | 251,64 MiB | 3,75 MiB |
| RTX híbrida, 4K, memoria privada máxima | 2023,48 MiB | 1724,29 MiB | 299,18 MiB |
| RTX híbrida, 4K, RAM residente máxima | 2746,44 MiB | 2742,57 MiB | 3,88 MiB |
| RTX híbrida, 4K, reserva de archivos temporales | 7052,75 MiB | 7308,75 MiB | −256 MiB |

En la muestra 4K de 16 imágenes se usó la API por fotogramas, preset 5, LP 3, CRF 132, stop7 y CDEF directo. La memoria privada al terminar la inicialización bajó 226,29 MiB. El ahorro del 14,79 % en el pico privado incluye 39,84 MiB de tablas CDEF omitidas. El cambio en la memoria residente fue del 0,14 %. Los archivos temporales reservaron un tramo adicional. Estos datos miden memoria y no demuestran una mejora de velocidad.

Las dos pasadas físicas produjeron el mismo SHA-256 que SwiftShader y la referencia anterior. Cada una completó 420 lotes, con 360 envíos de mapa CDEF y ocho búsquedas conjuntas. Los máximos fueron 1 136 640 bytes de subida y 184 320 de lectura por envío. No se observaron errores de Vulkan, reservas sin devolver ni necesidad de recurrir al heap en la ruta compacta. AVM confirmó 16 fotogramas sin errores, CICP 9/16/9, rango limitado, 10 bits y un mensaje MDCV correcto.

### Calidad de la muestra corta

El banco detectó que en LP 3 no se descuenta el grupo extra de imágenes, porque SVT ya lo omite con ese nivel de paralelismo. Se corrigió esa comprobación solo para el caso documentado de LP 1 a 3 con política 2, verificando el nivel anunciado por SVT y las referencias diferidas. Se mantiene el requisito anterior para LP 0.

La repetición corta no cubrió las búsquedas amplias de TPL. Hubo 603 846 consumos de TPL en el control Vulkan pero cero de tipo amplio. El banco la rechazó como medición de velocidad. Se conservaron las salidas verificadas para comparar calidad con la misma entrada de 16 fotogramas, LP 3, preset 5, CRF 132 y la API de fotogramas. Se comprobó mediante SHA-256 que las dos ejecuciones cortas de CPU coincidían y que los vídeos híbridos reproducían sus referencias anteriores. La salida combinada procede de la prueba física con validación. Los tres archivos se decodificaron con AVM sin errores y conservaron los metadatos HDR10.

| Variante | Bytes de vídeo | VMAF tras mapeo a 1080p | PSNR 4K |
| --- | ---: | ---: | ---: |
| CPU SIMD | 288 571 | 98,367 | 51,296 dB |
| Vulkan key3 | 297 054 | 97,976 | 50,706 dB |
| Vulkan key3 con stop7 y direct1 | 298 859 | 97,911 | 50,708 dB |

Respecto a CPU, la última fila ocupa un 3,57 % más y pierde 0,456 puntos VMAF. Estas cifras no permiten extrapolar el resultado de toda la película.

### Admisión de la prueba larga

El primer intento de 96 imágenes con LP 0, loop307-96, quedó sin mediciones al agotarse la espera previa de 260 s. Quedaban 5456 MiB de margen de memoria comprometida y 7830 MiB de RAM frente a 7700 y 7100 MiB solicitados. En las series previas de 96 imágenes la mayor caída del margen comprometido fue de 4714 MiB y la mayor caída de RAM libre de 8521 MiB. Para el segundo intento, loop307b-96, se elevaron las exigencias de RAM a 9300 MiB y se usaron 7050 MiB para el margen de memoria comprometida, con una espera de hasta 180 s por ejecución. Los máximos anteriores describen las pruebas y no aseguran que todas las cargas futuras queden dentro de esos límites.

El segundo intento terminó antes de iniciar la CPU tras 182 s, con 6848 MiB de margen comprometible y 8936 MiB de RAM libre. Ninguno de los dos intentos largos aporta tiempos utilizables. El objetivo de 2× en 4K con CPU SIMD optimizada sigue pendiente y no se inició la conversión de Shang-Chi.

## 3.08 · Residencia física de la tabla de modos en AV2

Con la memoria mapeada y las tablas de 3.07 activas, `VKCF_AV2_MI_LAYOUT=1` mide la distribución normal y `2` activa la variante experimental. El valor predeterminado sigue siendo cero, sin consulta de páginas. La tabla de punteros sigue en orden de lectura. El modo 2 reordena los registros de 552 bytes dentro de cada región de 128 × 128 píxeles. Los orígenes alineados a 16 × 16 ocupan las primeras 64 posiciones y los alineados a 8 × 8 las primeras 256. Se mantienen los demás índices de SVT. Si la geometría o la asignación no son compatibles, se mantiene el orden normal y el banco rechaza la prueba.

`K32QueryWorkingSetEx` consulta las páginas en grupos de 4096 después de terminar los trabajadores, antes de desmontar los archivos. Es una instantánea final de la RAM del proceso, no un máximo ni una medida de la VRAM. Para repetir la comparación de dos perfiles obtenidos con igual compilación, fuente y parámetros se usa `benchmarks/av2-frame-storage.ps1 -Control <ruta sin extensión> -Packed <ruta sin extensión> -MiLayout`. El script exige iguales reservas, geometrías e idéntico SHA-256 del vídeo.

| Prueba de 16 imágenes | Normal | Reordenada |
| --- | ---: | ---: |
| CPU, 642 × 362, tabla residente al cierre | 8,18 MiB | 8,81 MiB |
| RTX, 3840 × 2160, tabla residente al cierre | 272,90 MiB | 274,69 MiB |
| RTX, 3840 × 2160, RAM máxima del proceso | 2738,78 MiB | 2741,08 MiB |
| RTX, 3840 × 2160, memoria comprometida máxima del proceso | 1727,82 MiB | 1728,89 MiB |

En la pasada 4K de LP 3 solo se tocaron páginas de una de las cuatro tablas. De sus 74 520 páginas, 69 863 estaban residentes con el orden normal y 70 320 con el experimental. SVT tiene rutas que materializan copias de luminancia para cada celda de 4 × 4, como `svt_av2_sdp_copy_luma_mi_per_4x4`. Una alta densidad de páginas ocupadas limita el ahorro posible. No se ha medido la contribución individual de esa función. La variante 2 queda fuera del perfil recomendado.

El test C++ verificó cobertura y ausencia de colisiones en 28 geometrías y se ejecutó tres veces. Los controles rechazaron 12 perfiles de residencia inválidos. En 642 × 362 ambas rutas de CDEF por software conservaron el archivo de referencia. En 4K se usó preset 5, CRF 132, stop7, CDEF directo, API por fotogramas y bandas de seis filas. Tanto SwiftShader con validación de sincronización como la RTX en ambos diseños produjeron el mismo IVF de 298 859 bytes que en 3.06. Cada pasada física completó 420 lotes y mantuvo los máximos por banda en 1 136 640 bytes de subida y 184 320 de retorno. Estos ensayos de diagnóstico no miden aceleración sostenida.

### Rendimiento en 4K con el orden normal

La prueba inicial `loop308-96` midió CPU en 90,806 s y Vulkan directo en 66,096 s. Se omitió la ruta de control CDEF y el verificador rechazó la serie. Se añadió una comprobación previa de los controles obligatorios por sufijo y las opciones de memoria. Se mantienen las comprobaciones posteriores de los hashes, las filas y el número de envíos. Cinco configuraciones inválidas se rechazaron antes de codificar.

Se repitió desde cero en `loop308b-96` con `tip96.mkv`, 96 imágenes 3840 × 2160 PQ, preset 5, CRF 132, LP 0, sin reducir el GOP, FFmpeg y perfil de energía sin cambios. Se usaron tablas de 3.07 y `VKCF_AV2_MI_LAYOUT=1` en los tres casos.

| Ruta | Segundos | fps | Bytes IVF | VMAF 1080p con mapeo de tonos | PSNR 4K |
| --- | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 96,592 | 0,994 | 1 047 909 | 97,226 | 53,035 dB |
| Vulkan con stop7 | 85,326 | 1,125 | 1 093 513 | 96,695 | 52,425 dB |
| Vulkan con stop7 y direct1 | 64,651 | 1,485 | 1 093 513 | 96,695 | 52,425 dB |

Los dos vídeos híbridos tienen el mismo SHA-256, también idéntico al de la primera serie. La CPU coincide con el control de 3.01. El banco mide la calidad una vez por contenido distinto. AVM verificó la salida híbrida con 96 imágenes, cero errores, profundidad 10, CICP 9/16/9 y un mensaje MDCV idéntico al esperado.

La ruta directa gana un 49,41 % en fps frente a CPU y tarda un 33,07 % menos. El tamaño aumenta un 4,35 % y la pérdida es de 0,531 puntos VMAF en la métrica convertida a SDR. La ruta directa evitó 2 836 684 800 bytes de copias de CPU durante 38 imágenes. El tiempo de decisión de modos también varió de 46,79 a 36,54 s entre las dos rutas Vulkan, de modo que el ahorro total de tiempo no se puede atribuir solo a las copias. La actividad registrada de toda la RTX tuvo una media del 3,6 %, un máximo del 42 % y un máximo de memoria de 500 MiB. La cobertura de muestras de utilización válidas durante el control CPU fue del 42,6 %.

En la ruta rápida, la decisión de modos estuvo activa durante 36,54 s y fue la única etapa instrumentada activa durante 18,01 s. PD1 sumó 89,93 s de trabajo entre hilos, que se solapan. El objetivo de 2× en esta serie requería 48,30 s o menos. Solo se completó una ronda con los tres controles. La serie no supera la validación de rendimiento ni demuestra repetibilidad. Shang-Chi sigue pendiente.

## 3.09 · Competencia entre referencias para predicciones complejas

En el perfil detallado de 16 imágenes 4K de 3.08, los modos complejos de una sola referencia consumieron 2107 de 2487 ms de predicción inter rápida en PD1. Son tiempos acumulados de trabajadores de SVT en la prueba con SwiftShader. El grupo incluye otras predicciones además de las afines.

Las políticas experimentales `VKCF_AV2_STOP=9` y `10` añaden a las de 3.06 una comparación de hasta siete referencias por cuadrante. Se reutilizan los costes de búsqueda de movimiento de 8 × 8, 16 × 16 y 32 × 32 del mismo grupo de trabajo. No se añaden envíos ni copias. Cada candidato nuevo a descarte debe pasar la protección de inclinación coherente y el límite de error del bloque. Se acepta una ganancia pequeña en regiones con poco error. Para los demás, una misma referencia alternativa debe ganar en los cuatro sectores de 16 × 16 y superar un margen frente a la suma de las 16 búsquedas de 8 × 8. Los empates de sector impiden ese descarte. Es una heurística con originales, sin garantía de preservar el ganador sobre reconstrucciones.

SVT sigue exigiendo acuerdo en todos los cuadrantes cubiertos, una alternativa previa válida en la clase y error bajo en luminancia. El modo 9 aplica los descartes y el 10 ejecuta la búsqueda original, comprueba cada voto frente a C++ y cuenta los ganadores que se habrían omitido. Los ensayos de velocidad excluyen las auditorías. Se admiten los sufijos `-stop9`, `-stop10` y `-stop9-direct1` en el banco de pruebas. El modo 10 requiere el control sin la regla y CDEF directo requiere el control correspondiente con copias.

### Pruebas de corrección y cobertura

Las pruebas C++ cubrieron la protección ante empate, falta de referencias, pendiente de movimiento coherente y el umbral exacto de ventaja. SwiftShader con validación de sincronización coincidió con la implementación independiente en 90 regiones de prueba por política. Se rechazaron 240 perfiles incoherentes y las dos configuraciones nuevas sin control.

En el fragmento de 16 fotogramas 4K, LP 3, preset 5 y CRF 132, la auditoría comprobó 122 400 cuadrantes de 15 imágenes inter sin diferencias. Se verificó el mismo vídeo de entrada, el mismo SHA-256 de salida y los mismos contadores de candidatos que en el control sin la regla. Se usó `benchmarks/av2-work.ps1` sobre los perfiles detallados.

| Medida | Regla anterior | Nueva regla |
| --- | ---: | ---: |
| Candidatos marcados en auditoría | 18 139 | 21 016 |
| Ganadores locales entre los marcados | 420 | 475 |
| Trabajo de evaluación marcado entre hilos | 64,72 ms | 74,52 ms |
| Candidatos omitidos con la regla activa | 25 710 | 29 899 |
| Candidatos totales evaluados en PD1 inter | 2 081 553 | 2 100 492 |
| Predicciones complejas evaluadas | 334 351 | 335 358 |
| Píxeles en las predicciones complejas | 984 168 704 | 963 806 976 |
| Tamaño de vídeo | 298 859 bytes | 297 607 bytes |
| VMAF tras mapeo de tonos a 1080p | 97,911 | 97,888 |
| PSNR 4K | 50,708 dB | 50,701 dB |

Las decisiones posteriores cambian el árbol recorrido. Aunque la nueva regla redujo un 2,07 % los píxeles de los modos complejos, subió un 0,91 % el total de candidatos evaluados. El ahorro de trabajo marcado es demasiado pequeño por sí solo para duplicar la velocidad.

La RTX produjo el mismo vídeo que SwiftShader con la regla activa. Se completaron 420 lotes, incluidos 360 envíos de mapa CDEF y ocho búsquedas conjuntas. El máximo registrado de GPU por lote fue de 12,88 ms, con los límites de transferencia por banda de 1 136 640 y 184 320 bytes. AVM confirmó los 16 fotogramas, CICP 9/16/9, 10 bits y el MDCV esperado sin errores.

### Prueba de 96 imágenes y memoria de los trabajadores

En `loop309-96`, LP 0, preset 5, CRF 132, el control CPU SIMD codificó 96 fotogramas en 97,644 s. Su archivo de 1 047 909 bytes conservó la huella de 3.01. La espera de 180 s previa a Vulkan terminó con 3381 MiB disponibles para comprometer y 10 164 MiB de RAM física libre. La prueba con la API de fotogramas `loop309b-96` no llegó a iniciar el control CPU tras 125 s de espera. Quedaban 3612 MiB y 9969 MiB respectivamente. La caída de margen durante la ruta con copias en la serie 3.08 había alcanzado 5474 MiB. No hay comparación de velocidad válida para 3.09.

Se compilaron mediciones de tamaño con los indicadores de Release y la cabecera de SVT utilizada por el proyecto. Cada uno de los 20 trabajadores de decisión de modos reserva una tabla de costes de 7 509 136 bytes, 143,23 MiB en total. El caché de modos equivale a 16,14 MiB con superbloques de 128 o 64,58 MiB con superbloques de 256. Estos son tamaños lógicos, no ahorros verificados. Se usan las tablas en `enc_dec_process.c` para refrescar costes en función del estado de entropía. Los costes adaptativos requieren almacenamiento independiente. Sigue pendiente la validación de velocidad y se conserva el original de Shang-Chi.

## 3.10 · Tablas de decisión privadas por trabajador

Con `VKCF_AV2_MAPPED=1`, `VKCF_AV2_FRAME_STORAGE=1` y `VKCF_AV2_WORKER_STORAGE=1`, la construcción de cada trabajador de SVT asigna cuatro áreas independientes en los archivos temporales de la sesión. Cada una conserva la vida útil y los requisitos de inicialización de SVT. El valor por defecto de la opción nueva es cero. Las tablas de costes se modifican durante el análisis, por lo que no se comparten datos entre hilos. La asignación normal de SVT queda disponible como alternativa y el banco descarta las pruebas si se necesitó recurrir a ella. La destrucción de los búferes interiores del macrobloque precede a la devolución del bloque exterior. El cierre de sesión verifica que no queden vistas prestadas.

| Grupo en 4K con LP 0 | Reservas | Bytes totales |
| --- | ---: | ---: |
| Costes de modos, vectores y coeficientes | 20 | 150 182 720 |
| Cachés de modos | 20 | 67 712 000 |
| Macrobloques de trabajo | 20 | 40 858 240 |
| Candidatos rápidos | 20 | 16 072 000 |

La opción `-WorkerStorage` de `benchmarks/av2-frame-storage.ps1` compara dos perfiles con igual número de trabajadores y la misma huella SHA-256 de salida. Comprueba la diferencia en reservas y bytes solicitados. Los diagnósticos de CPU con cuatro trabajadores se hicieron con la misma compilación. Los de 4K se compararon con 3.09, sin cambios de shader. El control de 96 imágenes de CPU usó el proceso FFmpeg y los de 16 imágenes usaron la API directa. Las mediciones del proceso FFmpeg corresponden al codificador hijo.

| Prueba | Pico privado anterior | Pico privado nuevo | Pico de RAM anterior | Pico de RAM nuevo |
| --- | ---: | ---: | ---: | ---: |
| CPU, 642 × 362, 16 imágenes | 234,03 MiB | 191,17 MiB | 252,04 MiB | 249,80 MiB |
| CPU SIMD, 4K, 96 imágenes | 2008,82 MiB | 1736,50 MiB | 6443,45 MiB | 6440,04 MiB |
| Híbrido RTX, 4K, 16 imágenes | 1796,64 MiB | 1643,89 MiB | 2831,37 MiB | 2738,16 MiB |

En CPU 4K se desviaron 262,09 MiB hacia archivos mapeados y el máximo privado se redujo 272,32 MiB (13,56 %). Los archivos temporales reservaron 256 MiB adicionales. En la RTX, con seis trabajadores, se desviaron 78,63 MiB. El máximo privado bajó un 8,50 %. Las diferencias entre picos también incluyen el resto de las asignaciones y la variación entre ejecuciones. El almacenamiento mapeado sigue consumiendo RAM cuando se accede a sus páginas. No es un aumento de VRAM ni una prueba de aceleración.

Los controles rechazaron 16 perfiles de trabajadores inconsistentes. Los diagnósticos de 642 × 362 por CPU y en las dos rutas de CDEF de SwiftShader conservaron el vídeo de control. En 4K la repetición de SwiftShader no comenzó por falta de margen de memoria. El shader de 3.09 se mantuvo idéntico. Se comparó la salida de la RTX con el IVF de SwiftShader 3.09 ya verificado. Los 297 607 bytes coincidieron. Los 420 lotes de la RTX terminaron, con un máximo de 14,54 ms de GPU por lote. AVM confirmó los 16 fotogramas, CICP 9/16/9, 10 bits y MDCV sin errores. El vídeo de CPU de 96 fotogramas conservó los 1 047 909 bytes y la huella del control de 3.01.

### Comparación 4K con las tablas activadas en ambas rutas

Serie `loop310-96` de una ronda, `tip96.mkv`, preset 5, CRF 132, LP 0, GOP normal, plan Silent sin cambios. Se usó la API de fotogramas de FFmpeg para las tres pasadas. Cada una tomó prestados los 96 fotogramas, sin conversiones. El banco verificó los 20 trabajadores, la identidad de la entrada y las políticas de memoria. La CPU mantuvo la salida de referencia. Los tiempos excluyen la espera de admisión e incluyen la inicialización del codificador.

| Ruta | Segundos | fps | Ventaja en fps | Bytes de vídeo | VMAF SDR 1080p | PSNR 4K |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 84,113 | 1,141 | — | 1 047 909 | 97,226 | 53,035 dB |
| Vulkan stop9 | 55,421 | 1,732 | +51,77 % | 1 092 716 | 96,684 | 52,425 dB |
| Vulkan stop9 con CDEF directo | 58,273 | 1,647 | +44,34 % | 1 092 716 | 96,684 | 52,425 dB |

Ambas variantes híbridas dieron la misma huella SHA-256. AVM decodificó los 96 fotogramas sin errores y confirmó 10 bits, BT.2020, PQ, rango limitado y el MDCV esperado. La pérdida de 0,542 puntos VMAF tras mapear a SDR y el incremento de tamaño del 4,28 % pasan los límites de esta escena. No es una evaluación perceptual HDR nativa.

La variante más rápida registró un uso de toda la RTX del 4 % de media, un 38 % de pico y 632 MiB máximos, frente al 5,28 %, 66 % y 652 MiB con CDEF directo. El margen mínimo de memoria comprometida del sistema bajó a 961 MiB en la ruta más rápida. El control CPU registró 0 % de GPU con cobertura válida del 95,97 %. CDEF directo evitó 2 836 684 800 bytes de copias de CPU pero la selección de modos estuvo activa 34,03 s frente a 31,40 s en la otra ejecución. Esta serie no aísla el efecto de CDEF ni el de la memoria sobre la velocidad. También cambió el mecanismo de entrega de fotogramas respecto de la comparación de 3.08.

En la ejecución de 55,421 s el intervalo instrumentado fue de 52,654 s. La selección de modos estuvo activa durante el 59,64 % de ese intervalo y fue la única etapa registrada durante 15,93 s. Las esperas de GPU fuera de selección de modos ocuparon 2,79 s. Para llegar al doble de velocidad faltaba reducir 13,36 s. La serie no pasa el umbral de 2×, ni el mínimo de 60 segundos por pasada, ni la exigencia de repetición. Se mantiene la conversión completa de Shang-Chi pendiente.

## 3.11 · Votos de Vulkan para el refinamiento de modos inter

`VKCF_AV2_FINAL` está desactivado por defecto. Requiere la variante dual-flujo con `rank17-contest5-angle1-key3-stop9` sin revisión. Los sufijos `-final1` y `-final3` aplican la política estricta o amplia. `-final2` y `-final4` solo auditan las propuestas y requieren el control sin sufijo en la misma serie. El banco no admite una auditoría como candidata a producción.

La búsqueda ya calcula los SAD de 32 × 32 y de sus cuatro subdivisiones de 16 × 16 para hasta siete referencias. El shader aprovecha esos datos y compara el coste por referencia con el mínimo del cuadrante y con la suma de los mejores costes de sus hijos. Empaqueta cuatro máscaras en una palabra de 32 bits por región de 64 × 64 en el área 11 del mapa. Se copia una palabra adicional por región sin nuevos envíos. En auditoría, C++ reconstruye las máscaras y cuenta las discrepancias. Los ensayos sintéticos con SwiftShader y validación de sincronización cubrieron ambas políticas y el control. La prueba de perfiles rechazó 84 inconsistencias.

En PD1, SVT conserva la búsqueda rápida MDS0 con las referencias reconstruidas. Solo se considera un ganador de traslación simple, en bloques de al menos 16 × 16, con varios supervivientes y refinamiento habilitado. La política estricta requiere apoyo en todos los cuadrantes para todas sus referencias, margen de coste del 25 % truncado, distorsión rápida de luma por píxel de hasta 64 y capa temporal ≥2 o superior del GOP. La amplia acepta una referencia común a todos los cuadrantes, margen truncado del 6,25 %, distorsión hasta 256 y capa ≥1 o superior del GOP. Los empates siguen el camino habitual. En modo activo se conserva un superviviente y se omite MDS1. La evaluación final y la reconstrucción siguen en SVT. La auditoría comprueba la identidad del candidato ganador. La identidad por sí sola no garantiza que sus parámetros permanezcan inalterados.

### Verificación de la política amplia

Fragmento 4K HDR10 de 16 fotogramas, preset 5, CRF 132, LP 3, CDEF directo. La auditoría verificó 122 400 cuadrantes en 15 imágenes inter sin diferencias de máscara. Reprodujo los 297 607 bytes del control. De 15 405 bloques elegibles propuso 2 659 atajos. En 798 de esos casos (30,01 %) SVT terminó seleccionando otro candidato. Los 152,19 ms acumulados por los trabajadores tras esos votos incluyen cálculo que sigue siendo necesario y no representan ahorro de tiempo de pared.

| Ruta | Bloques inter PD1 | Evaluaciones finales | Bytes | VMAF SDR 1080p | PSNR 4K |
| --- | ---: | ---: | ---: | ---: | ---: |
| Control y auditoría | 49 734 | 56 631 | 297 607 | 97,8880 | 50,701 dB |
| Activa | 50 252 | 56 993 | 298 472 | 97,8790 | 50,703 dB |

La política activa retiró 3 789 candidatos intermedios en 2 704 bloques, pero la trayectoria de particiones cambió y hubo 362 evaluaciones finales adicionales. La RTX 5070 Laptop completó 420 de 420 lotes con un máximo de 16,30 ms GPU por lote y reprodujo el SHA-256 de SwiftShader. AVM verificó los 16 fotogramas, BT.2020, PQ, rango limitado, 10 bits y MDCV sin errores.

### Serie de 96 fotogramas

El primer intento `loop311-96` terminó con error en CPU antes de publicar el perfil. El IVF temporal coincide por SHA-256 con el control de 3.10. Se excluyó la pasada completa. El banco ahora registra código de salida, reloj y memoria en `*.failed.json` para los errores del codificador. El registro de SVT indica el índice interno 180 asociado al CRF 132 solicitado y al desplazamiento de 48 por profundidad de 10 bits.

Repetición `loop311b-96` sobre `tip96.mkv`, 3840 × 2160, LP 0, preset 5, CRF 132, GOP normal, API de fotogramas y política de energía sin cambios. Los tiempos incluyen inicialización, excluyen la espera de memoria previa y corresponden a una sola ronda.

| Ruta | Segundos | fps | Ventaja en fps | Bytes de vídeo | VMAF SDR 1080p | PSNR 4K |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 80,847 | 1,187 | — | 1 047 909 | 97,226 | 53,035 dB |
| Vulkan stop9 | 45,008 | 2,133 | +79,63 % | 1 092 716 | 96,684 | 52,425 dB |
| Vulkan stop9-final3 | 47,985 | 2,001 | +68,48 % | 1 093 203 | 96,728 | 52,427 dB |

AVM decodificó ambas salidas híbridas completas sin errores, con CICP 9/16/9, 10 bits, rango limitado y un MDCV con los valores de origen. CPU y stop9 conservaron las huellas de 3.01 y 3.10 respectivamente. La ruta stop9 creció un 4,28 % y perdió 0,542 puntos VMAF respecto de CPU. La variante final3 creció un 4,32 % y perdió 0,498 puntos. VMAF se midió tras el mapeo tonal a SDR 1080p, sin evaluar la percepción en HDR nativo.

En 95 imágenes inter la variante amplia aplicó 7 644 atajos de 73 295 oportunidades y retiró 10 605 candidatos intermedios. El tiempo con selección de modos activa pasó de 23,85 a 27,67 s, y su tiempo sin solapamiento con otras etapas registradas pasó de 11,57 a 13,54 s. El tiempo GPU registrado bajó de 2,23 a 2,10 s. El uso medio y máximo de la tarjeta completa fue del 6,14 % y 48 % con stop9 (954 MiB máximos), y del 9,16 % y 50 % con final3 (1 054 MiB máximos).

**Resultado orientativo.** El codificador CPU informó cero regiones GPU pero el uso medio global de la tarjeta fue del 9,73 %, por encima del 5 % permitido. Faltan repeticiones, las pasadas híbridas duraron menos de 60 s y ninguna alcanzó 2×. Los 45,008 s de stop9 aún exceden en 4,585 s la mitad del tiempo CPU. No se atribuye a la nueva regla una mejora frente a la serie de 3.10. Se conserva stop9 como referencia híbrida y final3 queda experimental. La siguiente medición debe centrarse en los costes de predicción anteriores al refinamiento y en evitar generar predicciones repetidas. La conversión de Shang-Chi sigue pendiente.

## 3.12 · Reutilizar el voto de Vulkan antes de subdividir un bloque

El análisis de movimiento ya detecta referencias competitivas para las que usar vectores independientes de 16 × 16 mejora poco el SAD de 32 × 32. Se reutiliza esa máscara en la búsqueda recursiva de particiones de SVT sin nuevos envíos ni transferencias respecto del ensayo de 3.11. En lugar de retirar candidatos de MDS1 se intenta evitar toda la búsqueda de las subdivisiones opcionales de un bloque. La opción sigue desactivada por defecto.

La decisión se toma después de las comprobaciones de SVT para abrir la primera rama opcional. Se exige una alternativa inter sin dividir, ya reconstruida y con coste RD válido en PD1. Se conservan las particiones obligatorias, las raíces de región, el orden que prueba rectángulos antes del bloque entero, las regiones intra, el árbol de croma, los segmentos sin pérdidas, TIP y los bordes parciales. La búsqueda de regiones intra de SDP posterior sigue activa.

| Sufijos tras `-key3-stop9` | Criterio |
| --- | --- |
| `-final5` y auditoría `-final6` | Máscara estricta para todas las referencias del ganador en cada cuadrante, sin coeficientes, capa 2 en adelante o superior del GOP |
| `-final7` y auditoría `-final8` | Máscara amplia, una referencia común del ganador en todos los cuadrantes, capa 1 en adelante o superior del GOP. Con coeficientes se exige capa 2 en adelante o superior del GOP |

Cada lado debe medir entre 16 y 128 píxeles. Las auditorías conservan la evaluación original y miden en cuántas ocasiones SVT prefirió dividir, antes de SDP. El tiempo y el área de los nodos incluyen descendientes y pueden solaparse. No son tiempo de pared ahorrado ni píxeles únicos. `Assert-Av2Final` separa las unidades de los modos 1 a 4 y de los modos 5 a 8. Las pruebas rechazaron 184 perfiles incoherentes. La comparación de trabajo usa `benchmarks/av2-work.ps1 -Final` con un control stop9.

### Auditoría y activación en 16 imágenes 4K HDR10

SwiftShader con validación de sincronización, LP 3, preset 5, CRF 132 y CDEF directo. La auditoría amplia comprobó 122 400 cuadrantes de 15 imágenes inter con el cálculo de C++ y cero diferencias. Se conservó el SHA-256 del control, con el mismo número de evaluaciones. De 3 897 nodos considerados hubo 1 212 propuestas y en 589 SVT eligió subdividir (48,60 %). Las propuestas abarcaron 1 570 304 píxeles acumulados y 317,98 ms inclusivos entre trabajadores.

| Medida | stop9 | stop9-final7 |
| --- | ---: | ---: |
| Nodos cerrados por la nueva regla | 0 | 462 |
| Evaluaciones rápidas en PD1 inter | 2 100 492 | 2 038 365 |
| Bloques de PD1 inter | 49 734 | 47 132 |
| Evaluaciones finales | 56 631 | 53 614 |
| Bytes de vídeo | 297 607 | 299 168 |
| PSNR 4K | 50,701 dB | 50,686 dB |
| VMAF SDR 1080p | 97,888 | 97,857 |

Los 462 nodos cerrados abarcaron 900 864 píxeles acumulados. La trayectoria activa cambió y se consultaron 3 138 nodos. Se redujeron las evaluaciones finales un 5,33 % y los píxeles de predicción rápida en 40 532 992. De las 3 017 evaluaciones finales evitadas, 2 909 correspondieron a los dos grupos de tamaño hasta 32 × 32. La categoría de referencias simples con movimiento deformable u otros modelos complejos aumentó en 652 evaluaciones y 11 885 696 píxeles. Sigue siendo un objetivo para el perfilado.

La RTX 5070 Laptop completó 420 de 420 lotes con un máximo de 12,98 ms por lote, 360 envíos de mapas de CDEF y 8 de selección conjunta. La salida coincidió por SHA-256 con SwiftShader (`ACC6BA97C6E7BEDDAFFC27734F4AA3F09DD4D73C8AA3D106EF40F7995692BA76`). AVM verificó los 16 cuadros, profundidad de 10 bits, CICP 9/16/9, rango limitado y MDCV esperado sin errores.

### Comparación en la RTX con 96 imágenes

En `loop312-96` se usó `tip96.mkv`, 3840 × 2160, preset 5, CRF 132, LP 0, API de fotogramas, GOP normal, CDEF por bandas y el mismo plan de energía. En el inicio no había suficiente margen para la serie de 240 imágenes con los umbrales previstos de 6 600 MiB libres de memoria comprometible y 10 600 MiB de RAM disponible. La serie de 96 pasó sus controles previos y de reloj. El control SIMD tuvo un 0 % de actividad de la tarjeta con cobertura completa de la telemetría.

| Ruta | Tiempo | fps | Ventaja en fps | Bytes | VMAF SDR 1080p | PSNR 4K |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 71,908 s | 1,335 | — | 1 047 909 | 97,226 | 53,035 dB |
| Vulkan stop9 | 42,583 s | 2,254 | +68,87 % | 1 092 716 | 96,684 | 52,425 dB |
| Vulkan stop9-final7 | 49,220 s | 1,950 | +46,10 % | 1 093 620 | 96,673 | 52,414 dB |

En 95 imágenes inter, final7 cerró 2 931 de 11 606 nodos consultados, con un área acumulada de 5 197 312 píxeles. La selección de modos ocupó 25,88 s frente a 22,23 s en stop9. Sin solapamiento con otras etapas registradas fueron 13,57 s frente a 10,69 s. La ejecución GPU medida pasó de 2,16 a 2,36 s. El uso global de la RTX fue del 4,98 % de media y 37 % máximo con stop9 (681 MiB de pico), y del 4,90 % y 40 % con final7 (666 MiB de pico). La comparación entre variantes corresponde a una ronda y puede incluir variaciones de carga. Los recuentos de trabajo de la prueba corta no se pueden extrapolar al GOP de 96 imágenes.

La ruta stop9 añadió el 4,28 % de bytes y perdió 0,542 puntos VMAF frente a SIMD. Final7 añadió el 4,36 % y perdió 0,553 puntos. VMAF evalúa una copia convertida a SDR 1080p. AVM verificó los 96 fotogramas de ambos archivos híbridos con 10 bits, CICP 9/16/9, rango limitado y el MDCV esperado, sin errores. El vídeo CPU conserva la huella de 3.01 y stop9 la de 3.10.

**Se conserva stop9 como referencia.** La prueba no demuestra una mejora sostenida del doble. Faltan 6,63 s en la mejor ruta para alcanzar los 35,95 s requeridos, además de repeticiones y pasadas de 60 s o más en distintas escenas. La regla nueva queda como opción experimental y Shang-Chi sigue sin convertirse.

## 3.13 · Consistencia del movimiento afín y reutilización de WARP_DELTA

La selección de modelos de movimiento recibe dos políticas experimentales tras `-rank17-contest5-angle1-key3`. `-stop11` usa la regla conservadora y `-stop13` la amplia. `-stop12` y `-stop14` auditan sus propuestas sobre la trayectoria sin stop, con un control obligatorio. Las reglas no están activadas por defecto.

En el mismo grupo de trabajo de la búsqueda Vulkan, cada invocación evalúa una referencia y un cuadrante de 32 × 32. El shader separa los 16 vectores de 8 × 8 en dos grupos alternos tipo tablero de ajedrez. Ambas muestras están centradas en el mismo punto. Para cada componente de desplazamiento y dirección calcula la suma normal y la suma alterna de las proyecciones. La diferencia entre sus normas al cuadrado equivale a cuatro veces el producto escalar de las pendientes de ambas muestras. La implementación C++ de auditoría forma las dos muestras por separado. Se reutilizan el mismo mapa de siete referencias, el mismo envío y la misma lectura de stop9.

Se conserva la protección de stop9 ante una pendiente marcada y coherente. La regla adicional compara la concordancia de ambas muestras con la energía centrada y limita la mejora que consiguen las subdivisiones. La versión conservadora exige un SAD principal de hasta 32 768 y una mejora de los hijos de hasta la mitad del SAD más 128. La amplia admite hasta 49 152 y tres cuartos más 256. Se mantiene la primera alternativa viable de la clase. El umbral de distorsión de luma ya medido en las referencias reconstruidas es 64 por píxel para stop11 y 512 para stop13. El criterio sobre los originales es heurístico.

La sección `warp_motion` del perfil detallado desglosa las predicciones simples complejas en seis grupos disjuntos. El banco coteja el número de pruebas, rechazos y píxeles con el total anterior. Para WARP_NEWMV con WARP_DELTA se recuerdan hasta ocho varianzas por clase y bloque en la primera evaluación rápida. La coincidencia requiere los mismos parámetros de deformación, vector de 64 bits, referencia y filtro. Se excluyen modos con otras herramientas, búsquedas de filtro, croma y predicciones compuestas. El cálculo de tasa sigue en SVT. Si sobrevive un candidato, se generan los píxeles que necesitarán las etapas posteriores. En auditoría se mide de nuevo cada predicción repetida y se compara su varianza. Los campos de rechazos y píxeles de la caché en auditoría son oportunidades, no ahorros efectivos.

El módulo SPIR-V de 125 832 bytes extraído del código generado pasó `spirv-val` con Vulkan 1.1. Los ensayos de C++ incluyeron un límite exacto de SAD, una decisión exclusiva de la política amplia y una pendiente con ruido. Con SwiftShader y validación de sincronización se cotejaron 90 regiones sintéticas por política. Las pruebas del banco rechazaron 376 perfiles de parada incoherentes.

### Resultados de la muestra detallada de 16 fotogramas

Clip 3840 × 2160 HDR10 de tip96, LP 3, CRF 132, preset 5, CDEF directo, SwiftShader y validación de sincronización. Las medidas de tiempo en esta tabla corresponden a la predicción dentro de la fase rápida, acumuladas entre trabajadores. No representan el tiempo de conversión.

| Familia de predicción simple | Consultas en auditoría | Rechazos rápidos | Predicción acumulada |
| --- | ---: | ---: | ---: |
| WARPMV de la pila | 75 641 | 69 733 | 356,53 ms |
| WARPMV con diferencia de vector | 22 223 | 20 109 | 95,59 ms |
| WARP_CAUSAL | 22 546 | 16 507 | 172,28 ms |
| WARP_DELTA | 214 643 | 177 863 | 1 009,83 ms |
| WARP_EXTEND | 18 954 | 15 397 | 111,44 ms |
| Otros | 0 | 0 | 0 ms |

La auditoría stop14 conservó los 297 054 bytes de la referencia sin stop, con idéntica huella y contadores de trabajo. Comprobó 122 400 cuadrantes sin discrepancias. De las 27 982 predicciones que el filtro heurístico habría omitido, 606 ganaron la decisión local (2,17 %). La caché de varianza se evaluó por separado sobre ese recorrido. En sus 98 138 coincidencias, SVT obtuvo exactamente el mismo valor. La auditoría no demuestra que toda poda de candidatos sea exacta.

En stop13 la caché encontró 93 501 coincidencias en 199 173 consultas. Se evitaron 76 162 predicciones y 217 316 352 píxeles, el 39,48 % de los píxeles de WARP_DELTA evaluados en ese recorrido. Incluyendo predicción, distorsión y decisión, WARP_DELTA acumuló 659,27 ms frente a 1 065,73 ms en la auditoría. Los supervivientes regenerados se contabilizan en decisión. La diferencia del 38,14 % incluye el cambio de candidatos y la instrumentación de la auditoría. No aísla el efecto de la caché. En el total de PD1 los tiempos de los trabajadores fueron 18,75 s en modo activo y 17,51 s en auditoría.

| Medida | stop9 | stop13 |
| --- | ---: | ---: |
| Descartes por la política de movimiento | 29 899 | 37 679 |
| Predicciones simples complejas evaluadas | 335 358 | 326 280 |
| Evaluaciones rápidas de PD1 inter | 2 100 492 | 2 094 633 |
| Evaluaciones finales de PD1 inter | 56 631 | 56 622 |
| Bytes de vídeo | 297 607 | 298 599 |
| VMAF SDR 1080p | 97,888 | 97,898 |
| PSNR 4K | 50,701 dB | 50,704 dB |

En la RTX 5070 Laptop se repitió stop13 con el mismo resultado y los mismos contadores de reutilización. La prueba física completó 420 de 420 lotes, 360 envíos de mapas CDEF, 8 selecciones conjuntas y un máximo de 16,80 ms por lote. El SHA-256 del vídeo en ambos dispositivos fue `F36B23B04BF2313FE656F05369004D1D21C0FBEE009E66649164514A6E36E474`. AVM verificó 16 imágenes sin errores, CICP 9/16/9, rango limitado, 10 bits y MDCV de origen.

### Prueba en la RTX con 96 fotogramas

Se descartaron dos series incompletas. En `loop313-96` no había RAM suficiente para iniciar CPU tras 155 s. En `loop313-48` la escena tip48 no activó los momentos de TIP. El banco interrumpió la comparación antes de probar stop13. No se mezclaron controles de distintas series. Con memoria suficiente se ejecutó `loop313b-96`, una ronda con tip96 3840 × 2160, CRF 132, preset 5, LP 0, API de fotogramas, GOP normal y CDEF por bandas. Se mantuvo el plan de energía. El tiempo incluye inicialización y excluye la espera previa por memoria.

| Ruta | Tiempo | fps | Ventaja en fps | Bytes | VMAF SDR 1080p | PSNR 4K |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 100,256 s | 0,958 | — | 1 047 909 | 97,226 | 53,035 dB |
| Vulkan stop9 | 54,928 s | 1,748 | +82,52 % | 1 092 716 | 96,684 | 52,425 dB |
| Vulkan stop13 | 52,516 s | 1,828 | +90,91 % | 1 092 824 | 96,675 | 52,428 dB |

Stop13 consiguió un 4,59 % más de fps que stop9 en esta ronda y redujo el tiempo frente a CPU en un 47,62 %. La nueva ruta produjo un 4,29 % más de bytes y perdió 0,551 puntos VMAF respecto de CPU. VMAF se evalúa en SDR 1080p tras mapeo tonal. AVM decodificó ambas salidas híbridas con 96 fotogramas, sin errores y con el rango limitado, 10 bits, CICP 9/16/9 y el MDCV esperado. Los controles CPU y stop9 conservaron las huellas históricas.

Stop13 encontró 125 477 coincidencias en 243 010 consultas de la caché local, con 96 558 predicciones omitidas y 314 811 456 píxeles ahorrados. Los descartes de la regla afín sobre la máscara de Vulkan pasaron de 20 594 a 26 378. La selección de modos estuvo activa 29,88 s frente a 30,41 s en stop9. El tiempo GPU medido aumentó de 2,14 a 2,50 s y el tiempo de espera de envíos de 2,94 a 3,36 s. El uso global de la RTX fue del 5,04 % de media y 39 % máximo con stop13, frente al 3,45 % y 39 % con stop9. Ambas rondaron los 515 MiB máximos de memoria de la tarjeta según el muestreo.

**Resultado experimental.** En el control CPU, 125 de 132 muestras de GPU fueron válidas y marcaron 0 %. El mínimo de RAM libre fue de 1 468 MiB, con tiempos de CPU muy variables entre sesiones (71,91 s en 3.12). La ruta híbrida tardó 2,39 s más que la mitad del tiempo de CPU. Ninguna de las dos completó 60 s de codificación y faltan repeticiones en distintas escenas. Se mantiene stop13 como candidato experimental. La siguiente comparación debe aislar la caché de varianza de las decisiones de poda y comprobar que la caché por sí sola conserva la salida bit a bit. Shang-Chi sigue pendiente.

### Ampliación de 3.13 a 240 fotogramas 4K

Una ronda de `scene240.mkv` (10,01 s de vídeo, HDR10) con los binarios de 3.13 y la misma entrada FFV1 para las tres rutas. API de fotogramas, LP 0, preset 5, CRF 132, GOP normal y CDEF compacto por bandas de seis filas. El reloj mide la conversión con inicialización y vaciado. Se excluyen la espera previa de memoria y las métricas posteriores. La comparación utiliza la CPU SIMD de la misma ronda. Una huella CPU anterior con otro flujo de entrada difiere y queda fuera de esta comparación.

| Ruta | Tiempo | fps | Ventaja en fps | Bytes | VMAF SDR 1080p | PSNR 4K |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 177,620 s | 1,351 | — | 1 801 234 | 96,534 | 53,638 dB |
| Vulkan stop9 | 98,272 s | 2,442 | +80,74 % | 1 876 222 | 95,568 | 52,862 dB |
| Vulkan stop13 | 92,748 s | 2,588 | +91,51 % | 1 878 745 | 95,572 | 52,859 dB |

AVM mostró las 240 imágenes de cada archivo sin errores, con 10 bits en rango limitado, CICP 9/16/9 y dos apariciones del MDCV esperado. VMAF se calculó tras mapeo tonal a SDR y reducción a 1080p. La pérdida de stop13 fue de 0,962 puntos y el tamaño creció un 4,30 %. El margen para descartar más candidatos es estrecho. Para alcanzar 2× faltó ahorrar 3,94 s en esta ronda. Falta repetir cada escena al menos dos veces, con dos escenas independientes y un mínimo de 60 s de codificación por ruta.

Stop13 registró 668 780 consultas de varianza, 354 310 coincidencias y 280 584 predicciones omitidas (570 200 192 píxeles). La selección de modos estuvo activa 50,51 s, con 20,64 s exclusivos. Los tiempos de GPU y de envío hasta señalización fueron de 5,35 s y 7,08 s. Estos intervalos se solapan. La utilización global de la RTX fue del 5,56 % de media y 51 % máximo. El control CPU marcó 0 % en 321 muestras válidas de 332. El descenso del tiempo del híbrido combina trabajo de Vulkan, poda y cambios de CPU. La medición no aísla la aportación de cada componente.

### 3.14 · Reutilización exacta de la varianza afín

La variable experimental `VKCF_AV2_WARP_CACHE` separa la reutilización de varianza en SVT de las decisiones de poda guiadas por Vulkan. Se aplica a stop9, stop11 y stop13 sin refinamiento final ni revisión. Al omitirla se conserva la configuración de 3.13.

| Sufijo de prueba | Política |
| --- | --- |
| `-warp0` | Control sin caché |
| `-warp1` | Ocho entradas para WARP_NEWMV con WARP_DELTA |
| `-warp2` | Recalcular todas las coincidencias de la primera familia |
| `-warp3` | Añadir otras ocho entradas independientes para el resto de modos afines elegibles |
| `-warp4` | Recalcular las coincidencias de ambas familias |

La caché vive en la CPU, dentro de la misma clase de candidatos y bloque de luminancia. Exige una referencia única, el mismo filtro, vector, modo de predicción, modo de movimiento y modelo afín. Se excluyen la mezcla inter/intra y otras herramientas que pueden alterar la predicción. Para los supervivientes se vuelven a generar los píxeles. `stop_gpu.reuse` cuenta ambas familias y `stop_gpu.extra` mide el subconjunto añadido. La auditoría informa del trabajo que se habría evitado. El banco exige una pareja con `-warp0` y la misma huella SHA-256. Los modos de auditoría quedan fuera de la calificación de velocidad.

**Diagnóstico 4K de 16 imágenes.** SwiftShader con validación de sincronización verificó las 116 061 coincidencias sin divergencias. En la RTX 5070 Laptop, los modos 0, 1 y 3 completaron cada uno 420 envíos con validación, sin pérdida de dispositivo. Los cuatro resultados coincidieron con la salida de 3.13 de 298 599 bytes. AVM confirmó 16 imágenes, CICP 9/16/9 limitado, 10 bits y MDCV correcto. El análisis detallado conservó 49 718 bloques, 326 280 candidatos afines, 56 622 finalistas y 37 679 exclusiones. La primera familia evitó 76 162 predicciones y la ampliación elevó el total a 95 352, con 55 710 592 píxeles adicionales evitados.

**Comprobación de 96 imágenes.** En `loop314-tip96` se repitió la escena de `loop313b-96` con LP 0 y la API de fotogramas. La huella de la fuente y la de cada salida coinciden con sus controles respectivos en 3.13. Las tres configuraciones stop13 produjeron 1 092 824 bytes con SHA-256 `C8B1FD5C0CC855C4C2A6F255C745A4B258CAF99B0BE3C5848E79C1E33521BA94` y 26 378 exclusiones de la regla afín. El control CPU mantuvo 1 047 909 bytes.

| Caché | Coincidencias | Predicciones omitidas | Píxeles evitados |
| --- | ---: | ---: | ---: |
| Desactivada | 0 | 0 | 0 |
| Primera familia | 125 477 | 96 558 | 314 811 456 |
| Ampliada | 159 653 | 121 265 | 404 779 456 |

La ampliación evitó otras 24 707 predicciones y 89 968 000 píxeles a costa de 193 465 consultas adicionales. El incremento del 25,59 % en predicciones omitidas mide trabajo local. El reloj detectó una suspensión de 97,84 s durante CPU y se excluye la ronda entera de la comparación de velocidad. El coste de consultar la caché y el impacto neto en fps quedan por medir con carga estable. La opción ampliada continúa siendo experimental.

## 3.15 · Preparación del filtro GDF por fotograma en Vulkan

En la prueba de 240 imágenes de 3.13, el filtro de detalle guiado (GDF) recibió 246 840 unidades en 121 imágenes. Preparar sus datos de entrada consumió 2,04 s y la búsqueda completa del filtro registró 4,71 s. Las mediciones de etapas se solapan con otras tareas.

La nueva ruta `VKCF_AV2_GDF_PLANES=1` entrega al shader los planos visibles, las filas de referencia de las franjas y un directorio de posiciones y tamaños. Cada grupo de trabajo reconstruye los bordes que necesita. La imagen guía precede a la restauración y puede diferir de la reconstrucción utilizada para calcular la distorsión. Se comparan todos los píxeles visibles antes de compartir ese plano. Si difieren, se transfieren ambos. El modo 2 calcula también los costes de SVT para comprobarlos. El modo 0 conserva la preparación por unidades. Los casos que exceden la capacidad de 2 048 unidades, las geometrías incompatibles y los fotogramas con varias teselas conservan la ruta por unidades.

La aplicación de la corrección se compila como un segundo shader, separado del cálculo de costes. Para ambas rutas con reutilización de errores, el motor intenta reservar una vez 16 MiB en VRAM. Allí reúne las unidades elegidas y copia el intervalo resultante a memoria de lectura con una barrera de cómputo a transferencia y otra de transferencia a host. Si falta presupuesto, mantiene la escritura directa. El perfil informa de las unidades y la capacidad del búfer. Los bytes de entrada comparan los datos que empaqueta la aplicación y excluyen los coeficientes comunes. No miden todo el tráfico físico del bus.

### Verificación en la RTX 5070 Laptop

En el mismo clip HDR10 de 16 imágenes, el control por unidades, la auditoría y la ruta por planos completaron 420 envíos cada uno con validación de sincronización, sin pérdida del dispositivo. La auditoría de SVT verificó 16 320 unidades y 44 924 928 píxeles reconstruidos sin divergencias. Las tres variantes produjeron el mismo IVF de 298 599 bytes que 3.14, con SHA-256 `F36B23B04BF2313FE656F05369004D1D21C0FBEE009E66649164514A6E36E474`. En los ocho fotogramas filtrados se compartió el plano de reconstrucción. Los datos de entrada pasaron de 456 437 760 a 273 907 200 bytes (−39,99 %). El búfer de lectura procesó las 11 048 unidades elegidas.

El diagnóstico de 16 imágenes mide la corrección. Para aislar el coste del filtro, `benchmarks/av2-gdf.ps1 -OutputDir <directorio-nuevo>` ejecuta el binario `av2_gdf_test.exe --4k` con validación Vulkan y reloj supervisado. Compara cinco pares por tipo de imagen, alternando el orden, con planos idénticos y con una diferencia en el último píxel. Comprueba los cinco costes por unidad y los píxeles finales. Los datos sintéticos se preparan fuera del intervalo medido, incluidos los bordes del control por unidades. Las pruebas pequeñas incluyen dimensiones de 130 × 122, filas con rellenos distintos, dos píxeles finales, reuso parcial y vaciado entre grupos.

| Medianas de diez imágenes por ruta | Preparación | Costes | Aplicación y lectura | Total GDF |
| --- | ---: | ---: | ---: | ---: |
| Por unidades y búfer local | 11,864 ms | 1,874 ms | 4,141 ms | 17,929 ms |
| Por planos y búfer local | 5,616 ms | 1,889 ms | 4,129 ms | 11,704 ms |

En esta prueba el tiempo mediano de GDF bajó un 34,72 %. Las medianas de las fases se calculan por separado. En el prototipo con escritura directa la latencia era muy variable. Se repitió la comparación final con el mismo búfer local en ambos casos. La mejora del filtro por sí sola no determina la velocidad de codificación.

### Comparación de la conversión completa

Una ronda de 240 imágenes de `scene240.mkv` con preset 5, CRF 132, LP 0, GOP normal y la API de fotogramas en las tres rutas. Las dos variantes híbridas emplearon stop13 con GDF por planos y solo cambiaron la política de caché de varianza. La medición incluye el inicio y vaciado del codificador.

| Ruta | Tiempo | fps | Relación con CPU | Bytes | VMAF SDR 1080p | PSNR 4K |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 162,801 s | 1,474 | 1,0000× | 1 801 234 | 96,534 | 53,638 dB |
| Vulkan warp0 | 81,449 s | 2,947 | 1,9988× | 1 878 745 | 95,572 | 52,859 dB |
| Vulkan warp3 | 84,682 s | 2,834 | 1,9225× | 1 878 745 | 95,572 | 52,859 dB |

El control CPU y las dos variantes coincidieron por SHA-256 con las salidas respectivas ya decodificadas y verificadas en 3.13. Se recalcularon las métricas. El VMAF después del mapeo tonal bajó 0,962 puntos y el tamaño aumentó un 4,30 %. La opción warp3 requirió 1 167 088 consultas para evitar 351 151 predicciones. Quedó detrás de warp0 en esta ronda. Se prioriza warp0 para las repeticiones.

En 117 de las 121 imágenes filtradas se compartió el plano. Las otras cuatro conservaron la guía y la reconstrucción independientes. Las entradas de GDF se redujeron de 6 903 621 120 a 4 209 201 600 bytes. Las 161 484 unidades elegidas para la aplicación pasaron por el búfer local. La preparación de warp0 tardó 0,936 s y la búsqueda GDF completa 2,233 s, frente a 20,146 s en el control SIMD para la búsqueda. Los tiempos de las etapas pueden solaparse.

**Estado experimental.** El mejor resultado quedó a 0,048 s de la mitad del tiempo CPU. La actividad global media de la GPU bajo CPU fue de 8,65 %, superior al límite de 5 % del banco. El reloj fue válido, pero la ronda se excluye de la demostración de rendimiento sostenido. Se requieren dos rondas por escena, dos escenas, al menos 60 s por codificación, una salida estable, velocidad mínima 2×, tamaño como máximo un 5 % mayor y pérdida inferior a un punto VMAF.

### Dos rondas con la segunda escena 4K

La segunda escena `action240.mkv` se codificó con los mismos ajustes de warp0, alternando el orden CPU y Vulkan. En ambas rondas la carga global de GPU del control fue del 0 % y la cobertura mínima de telemetría fue del 98,56 %. Cada ruta produjo su mismo archivo en ambas repeticiones.

| Ronda | CPU SIMD | Híbrido Vulkan | Mejora en fps |
| --- | ---: | ---: | ---: |
| 1 | 146,478 s | 78,796 s | +85,90 % |
| 2 | 141,295 s | 74,623 s | +89,34 % |
| Ambas, 480 imágenes por ruta | 287,773 s | 153,419 s | +87,57 % |

El rendimiento agregado fue de 1,668 fps en CPU y 3,129 fps en la ruta híbrida. El tiempo de codificación se redujo un 46,69 %. El archivo CPU ocupó 984 448 bytes y el híbrido 1 029 766 (+4,60 %). El VMAF SDR 1080p fue de 95,507 y 94,760 (−0,747) y el PSNR 4K fue de 54,089 y 53,633 dB. AVM verificó ambas huellas con 240 imágenes, cero errores, CICP 9/16/9, rango limitado, 10 bits y dos apariciones del MDCV esperado. Se superaron los controles de calidad, tamaño, repetibilidad y duración de esta escena. Ninguna ronda alcanzó 2×. Para conseguirlo en la primera faltaba ahorrar 5,56 s y en la segunda 3,98 s.

El comparador ahora mantiene separado el identificador del plan de energía de la política de particionado. Se comprobó el análisis de ambas escenas con el mismo plan Silent y el rechazo de una copia de prueba con otra identidad de energía. El banco reutiliza el plazo de espera restante si la memoria cae al arrancar la telemetría. Reinicia las muestras antes de medir la conversión. En el último intento de repetir la primera escena, tras 155 s quedaron 3 678 MiB de memoria comprometible y 8 537 MiB de RAM libre frente a los 5 200 y 9 300 MiB previstos para la serie. El codificador no arrancó en ese intento.

El coste acumulado de decisión de modos fue de 147,20 s de trabajadores en la primera pasada híbrida de la segunda escena. PD1 acumuló 89,28 s de trabajadores mientras que el filtro GDF ya bajó a 2,15 s desde los 21,56 s del control. La siguiente prioridad es aprovechar las predicciones inter en PD1 y reducir trabajo de selección de modos. El uso global medio de GPU fue de 6,73 % y 7,08 % en las pasadas híbridas. La migración y la validación de 2× siguen pendientes.

## 3.16 — Selección intra con predicciones temporales de Vulkan

El selector experimental añade dos SAD espaciales al mismo grupo de trabajo 8×8 de `av2_tip.comp`. Usa el borde superior y el izquierdo del original como aproximación, con coordenadas saturadas en el borde. Compara la mejor predicción temporal entre pasado, futuro y promedio con la mejor espacial, la textura local y el desacuerdo entre referencias. El resultado de dos bits viaja en la palabra de costes existente. Cuatro resultados ocupan los bits 20 a 27 de cada celda de 16×16 del mapa de reconstrucción. No cambia el tamaño de las transferencias ni el número de envíos. Las referencias y la decisión final de tasa y distorsión siguen bajo control de SVT.

El valor predeterminado sigue siendo 0. El banco admite el sufijo `-intraN` sobre `-rank17-contest5-angle1-key3-stop13-warp0`, en dual-flujo con TIP 3, recon 1 y moments 1. La variable equivalente es `VKCF_AV2_INTRA_GATE`. Los modos 1, 3 y 5 permiten omitir la clase intra y MRL en PD1 únicamente si siguen disponibles candidatos inter. Se excluyen bloques de croma independiente, segmentación sin pérdida, raíces de región y bloques sin cobertura. Los modos 2, 4 y 6 auditan las mismas reglas sin descartar nada. Comprueban con C++ las puntuaciones de la GPU, cuentan ganadores intra y exigen una referencia sin selector con idéntica huella SHA-256.

| Modos | Condición para omitir intra |
| --- | --- |
| 1 y 2 | Todos los 8×8 con confianza máxima en capas rápidas |
| 3 y 4 | Al menos 75 % con grado 2 o 3, ninguno con 0 |
| 5 y 6 | Al menos 50 % con grado 2 o 3 y 25 % con 3, o las reglas anteriores. Solo la capa más alta admite hasta 1/8 con grado 0 en bloques de al menos 16×16. La capa 1 exige todos con grado 3 cuando no es rápida. |

Las cifras de candidatos describen las entradas disponibles de clase 0 antes del filtrado interno de SVT. La temporización de la auditoría acumula tiempo de trabajadores. La comprobación compara los ganadores originales con la propuesta local. Para detectar cambios en las decisiones posteriores se vuelve a codificar con la política activa, se decodifica y se evalúa la calidad. El comparador rechaza como prueba de rendimiento cualquier auditoría o serie activa sin descartes efectivos.

### Cobertura

La prueba sintética de 128×128 con SwiftShader y validación de sincronización cubre predicciones fraccionarias, paso de fila irregular, límites de capacidad, un patrón de discrepancia en un cuadrante y un centinela después del búfer. El clip 4K de 16 imágenes con la primera revisión conservó la huella `F36B23B04BF2313FE656F05369004D1D21C0FBEE009E66649164514A6E36E474`. Ninguna de esas imágenes activó los momentos temporales, por lo que la prueba de cobertura se rechazó. El banco exige mapas no vacíos, recuentos completos y cero discrepancias. Las pruebas de PowerShell incluyen 90 informes inválidos del selector.

La primera revisión excluía bloques menores de 16×16. En `loop316-tipHD96`, 96 imágenes 1920×1088, LP 0, la RTX y C++ coincidieron en 1 925 760 celdas de 59 imágenes. Solo se encontraron dos bloques adicionales con 36 candidatos y ningún ganador intra. Las tres salidas híbridas coincidieron por SHA-256. CPU tardó 26,675 s, el híbrido original 18,181 s, la auditoría 20,247 s y la política activa 19,543 s. El híbrido perdió 2,084 puntos VMAF SDR y agregó 3,80 % de bytes frente a CPU en esta escena. Se descartó esa revisión como mejora de rendimiento. Se amplió la elegibilidad a bloques alineados de 8 píxeles con al menos un voto positivo en cada celda de los bloques estrechos.

### Validación 4K de la revisión ampliada

La corrida LP 0 de 96 imágenes se canceló en la admisión de memoria antes de iniciar CPU. Para evaluar el selector se hizo una ronda independiente en `loop316b-tip96` con `tip96.mkv`, 3840×2160, LP 3 en todas las rutas, preset 5, CRF 132, API de fotogramas, GOP normal, GDF por planos y caché de varianza desactivada. Se exigieron al menos 4 900 MiB de memoria comprometible y 8 200 MiB de RAM libre antes de cada proceso. El mínimo observado de RAM libre fue de 2 480 MiB.

| Ruta | Tiempo | fps | Variación frente a CPU | Bytes | VMAF SDR 1080p | PSNR 4K |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 71,686 s | 1,339 | — | 1 047 909 | 97,226 | 53,035 dB |
| Vulkan de control | 42,988 s | 2,233 | +66,76 % | 1 092 824 | 96,675 | 52,428 dB |
| Vulkan con auditoría 6 | 49,860 s | 1,925 | diagnóstico | 1 092 824 | 96,675 | 52,428 dB |
| Vulkan con descarte 5 | 42,790 s | 2,243 | +67,53 % | 1 092 824 | 96,675 | 52,428 dB |

La auditoría comprobó 7 128 000 grupos de 8×8 en 55 imágenes y contó 3 110 596, 2 863 176, 672 021 y 482 207 grupos en los grados 0 a 3. Cero diferencias. Solo quedaban 22 bloques elegibles en PD1 después de aplicar las reglas ya existentes. En 15 de grado 1 y 7 de grado 2 había 396 candidatos de clase 0 y ningún ganador intra. El trabajo medido para los candidatos omitidos sumó 0,264 ms de trabajadores. La diferencia de 0,198 s entre híbridos es mucho mayor que ese coste. Una sola pasada no acredita una ganancia del selector, que permanece desactivado por defecto.

La huella CPU fue `2D77477E665EDF7CFFA715D6DF54B5C08F5EB7FE365B865AF184E0F1905A1055` y las tres híbridas coincidieron en `C8B1FD5C0CC855C4C2A6F255C745A4B258CAF99B0BE3C5848E79C1E33521BA94`. AVM verificó cada salida distinta con 96 imágenes, cero errores, CICP 9/16/9, rango limitado, profundidad de 10 bits y el MDCV esperado. El tamaño aumentó un 4,29 % y el VMAF de la copia SDR cayó 0,551 puntos. No se midió VMAF HDR nativo.

NVIDIA informó una media global de uso de 5,08 % con el selector activo, un máximo del 39 % y hasta 553 MiB ocupados en todo el dispositivo. Las 84 muestras de esa pasada fueron válidas. En CPU se excluyeron 5 de 129 filas con error del monitor. El control híbrido sin selector tuvo una media global de 5,45 % y un máximo del 42 %. Las cifras no representan uso exclusivo del proceso.

La tanda no se acepta para 2× por el paralelismo limitado, la duración inferior a 60 s por ruta híbrida, la falta de repeticiones y la velocidad observada. En el control híbrido, la decisión de modos se ejecutó durante 22,93 s, de los cuales 10,58 s sin otras etapas instrumentadas. PD1 acumuló 54,01 s de trabajadores. La política contest ya retiraba los candidatos intra de 33 250 bloques. La capa temporal 0 concentró 773 696 de 970 368 candidatos direccionales intra en imágenes inter, de los que la regla angular existente excluyó 292 814. Conviene priorizar los candidatos restantes de la capa base y medir la pérdida de ganadores antes de ampliar el descarte.

## 3.17 — Ocho direcciones en la capa temporal base

En la ronda LP 3 de 3.16, 773 696 de 970 368 intentos direccionales intra en imágenes inter correspondieron a la capa 0. En esta versión el shader de movimiento añade a las cuatro direcciones principales cuatro aproximaciones de pendiente 1/2 para D67, D113, D157 y D203. Cada una usa el borde superior o izquierdo original de un cuadrante de 32×32. La prolongación de la dirección cambia de borde si cruza la esquina. Las columnas suman como máximo 8160 por dirección, por lo que caben en los 16 bits superiores libres de los acumuladores. El cálculo conserva la memoria compartida y el número de envíos.

La máscara de ocho bits señala costes superiores al mejor de las ocho direcciones y DC más un octavo y 128. Se combinan por intersección los cuadrantes de un bloque. Las regiones parciales y las que no disponen de ambos bordes se protegen. Se usa la sección 11 del mapa únicamente con stop13, sin caché de varianza ni otras políticas que ocupen esa sección. Se añade una palabra por región de 64×64 al copiar el resultado de la capa 0. La marca de capa se pasa al preparar la búsqueda, manteniendo la función anterior para los demás consumidores.

### Configuración y controles

La variable `VKCF_AV2_FAN` vale 0 por defecto. El banco admite el sufijo `-fanN` en la configuración de 3.16 terminada en `-rank17-contest5-angle1-key3-stop13-warp0`. Se aplica después del filtro angular original. Requiere un coste válido y una alternativa ya evaluada en el bloque. Mantiene el ángulo central y todas las direcciones con algún superviviente. En los modos pares la CPU calcula las ocho puntuaciones de referencia, se compara cada máscara y se miden los candidatos propuestos sin omitirlos. Los modos impares activan el descarte.

| Modos | Evidencia previa | Distancia angular mínima |
| --- | --- | ---: |
| 1 y 2 | Rechazo en la familia correspondiente | 2 |
| 3 y 4 | Rechazo en la familia o dos rechazos acumulados | 1 |
| 5 y 6 | Un rechazo en cualquier familia | 1 |

El banco exige cobertura real, separa los descartes originales de los añadidos y compara el SHA-256 de la auditoría con el control de la misma ronda. La auditoría queda excluida de la calificación de velocidad. Se probaron 120 perfiles alterados. En SwiftShader con validación de sincronización se comprobaron 720 cuadrantes, las ocho direcciones, referencias permutadas, regiones de borde y la identidad de los demás mapas.

### 96 fotogramas de tip96

Una ronda 4K PQ, preset 5, CRF 132, paralelismo automático LP 0 y API de fotogramas. Los tiempos incluyen arranque y vaciado. Las métricas VMAF corresponden a una copia SDR de 1080p tras mapeo tonal y PSNR a 4K.

| Ruta | Tiempo | fps | Mejora frente a CPU | Bytes | VMAF | PSNR |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 80,264 s | 1,196 | — | 1 047 909 | 97,226 | 53,035 dB |
| Vulkan de control | 50,536 s | 1,900 | +58,82 % | 1 092 824 | 96,675 | 52,428 dB |
| Auditoría 6 | 47,709 s | 2,012 | diagnóstico | 1 092 824 | 96,675 | 52,428 dB |
| Vulkan con fan5 | 49,268 s | 1,949 | +62,91 % | 1 093 608 | 96,688 | 52,421 dB |

La auditoría 6 contó 196 185 candidatos adicionales en las seis imágenes inter de capa 0. SVT rechazó 194 344 en la primera evaluación, 147 ganaron su bloque y el tiempo de trabajadores asociado a las propuestas fue de 541,70 ms. La auditoría 2 con validación de sincronización en la RTX contó 127 568 propuestas, 126 130 rechazos y 121 ganadores, con 417,32 ms de trabajadores. Se completaron los 2564 lotes del diagnóstico sin pérdida de dispositivo. En ambas auditorías se comprobaron 48 960 cuadrantes sin discrepancias y se conservó el SHA-256 del control.

En la trayectoria activa fan5 se omitieron 199 427 candidatos en 14 901 bloques consultados. El cambio de las decisiones anteriores modifica las siguientes. AVM verificó las tres salidas distintas con 96 imágenes, cero errores, CICP 9/16/9, 10 bits, rango limitado y el MDCV esperado. Frente a CPU, fan5 agregó 4,36 % de bytes y perdió 0,538 puntos VMAF. El uso global medio de GPU fue 3,10 %, con un pico del 37 % y hasta 724 MiB de memoria dedicada ocupada en el dispositivo. La auditoría sin descartes fue más rápida que fan5. Con esta variación no se puede atribuir al selector la mejora observada en una ronda.

### 240 fotogramas de action240

El primer ensayo `loop317-action240` obtuvo 142,025 s en CPU, 68,881 s en el híbrido anterior y 67,638 s con fan5. La actividad media del dispositivo gráfico durante el control CPU llegó al 6,86 %, por encima del máximo del 5 %. Las lecturas de 2,062× y 2,100× se excluyeron. No hay evidencia válida de una ventaja sostenida de fan5 frente al híbrido anterior.

En `loop317b-action240` se esperaron diez muestras consecutivas de baja actividad de GPU antes de comenzar y se alternó el orden. Los ejecutables y la fuente coinciden con la primera serie por SHA-256. Se mantuvieron los parámetros de tip96. El clip contiene 240 fotogramas de contenido, unos diez segundos. Cada ejecución duró más de 60 segundos de reloj.

| Ronda y orden | CPU SIMD | Vulkan fan5 | Mejora en fps | Tiempo que aún falta ahorrar para 2× |
| --- | ---: | ---: | ---: | ---: |
| 1 · CPU primero | 128,357 s | 68,168 s | +88,30 % | 3,989 s |
| 2 · Vulkan primero | 135,347 s | 70,225 s | +92,73 % | 2,551 s |
| Ambas | 263,704 s | 138,393 s | +90,55 % | 6,541 s |

El rendimiento agregado fue de 1,820 fps en CPU y 3,468 fps en Vulkan. El tiempo se redujo un 47,52 %. La GPU tuvo una actividad media del 2,65 % y 3,23 % en los controles CPU. Durante las dos pasadas híbridas el dispositivo completo promedió 11,16 % y 12,86 % de uso con máximos de 52 % y 48 % y picos de 878 y 998 MiB de memoria dedicada ocupada. Estos valores pueden incluir otras aplicaciones.

Las tres ejecuciones de fan5 descartaron 387 510 de 1 085 231 candidatos adicionales considerados en 31 914 bloques, con 81 600 cuadrantes en diez imágenes de capa base. Las salidas coincidieron por SHA-256 en `44A5A52A2D690EA9B474D6DDCAA114355BE71796A4F0B4854031D238BA18253B`. La salida CPU y la del híbrido previo coinciden con las referencias verificadas en 3.15.1. AVM comprobó las 240 imágenes de la nueva salida con cero errores, CICP 9/16/9, rango limitado, 10 bits y dos apariciones del MDCV esperado.

| Ruta | Bytes | VMAF SDR 1080p | PSNR 4K |
| --- | ---: | ---: | ---: |
| CPU SIMD | 984 448 | 95,507 | 54,089 dB |
| Vulkan de control | 1 029 766 | 94,760 | 53,633 dB |
| Vulkan fan5 | 1 031 460 | 94,773 | 53,634 dB |

El incremento de tamaño fue del 4,78 % y la caída de VMAF SDR fue de 0,734 puntos frente a CPU. El control automático aceptó la estabilidad y el nivel de actividad de fondo de la repetición. Ninguna pasada cumplió 2×, por lo que fan5 permanece experimental. Sigue pendiente la migración completa de la codificación a GPU. Shang-Chi conserva su archivo AV1.

### Perfil de PD1 en imágenes inter

`benchmarks/av2-pd1.ps1 -Profile diagnostic.json` requiere un perfil detallado con `VKCF_AV2_DETAIL=1`. Agrupa las familias de predicción disjuntas. Verifica las sumas de conteos, píxeles y tiempos contra las clases principales. Desglosa la deformación geométrica una vez y excluye las anotaciones de coincidencia o clasificación que ya están en los totales. Se ensayaron diez perfiles manipulados. Las cifras siguientes proceden de `probe317-fan2`, con validación Vulkan activa. Son milisegundos acumulados de trabajadores, que pueden solaparse.

| Etapa PD1 | ms acumulados |
| --- | ---: |
| Preparación y vectores | 16 384,51 |
| Selección inicial | 23 387,69 |
| Refinamiento | 4 124,28 |
| Evaluación final de tasa y distorsión | 21 965,72 |
| Ganador | 802,52 |

La evaluación rápida ocupa 18 537,77 ms dentro de la selección inicial. De 6 884 079 evaluaciones, se descartaron 5 131 999 que acumularon 12 888,45 ms. El coste se conoce después de probar el candidato. Evitarlo sin alterar las decisiones requiere una preselección fiable. Los 541,70 ms de la auditoría amplia son una fracción del trabajo total. La preparación de movimiento y el coste RD final suman 38 350,23 ms. Ahí queda un margen mayor para trasladar operaciones completas.

| Familia | Evaluaciones | Descartadas | ms de las descartadas |
| --- | ---: | ---: | ---: |
| Intra no direccional | 2 086 630 | 1 465 694 | 2 188,99 |
| Intra direccional | 886 382 | 776 487 | 2 187,35 |
| Compuesta con refinamiento de vectores | 193 984 | 140 407 | 2 072,44 |
| Deformación con delta | 243 010 | 194 078 | 1 149,35 |
| Compuesta con skip | 423 571 | 239 728 | 713,66 |

## 3.18 — Estimación de coste de las particiones incompletas

En las imágenes inter, el shader de movimiento agrega los mínimos entre referencias de cuatro SAD de 8×8 por celda de 16×16. Reserva dos bits por celda. El 0 protege las regiones parciales y los códigos 1, 2 y 3 corresponden a sumas inferiores a 256, entre 256 y 639 y de 640 en adelante. El mapa organiza 16 códigos por región de 64×64 en la sección 11, compartida con otros modos excluyentes. No hay un segundo envío. SVT asigna pesos 1, 2 y 4, ponderados por el área de solapamiento de cada hijo.

El control se aplica a PD1 después de los cortes nativos y de evaluar al menos un hijo. Requiere un bloque inter sin dividir con coste válido que siga ganando la comparación. No se usa en particiones obligatorias, segmentos sin pérdida, regiones intra, árboles de croma, raíces de región ni bordes incompletos. Solo se consideran divisiones horizontales, verticales o en cuatro. El coste previsto para los hijos pendientes es la fracción de peso restante multiplicada por el coste del bloque entero y un factor. Si la previsión cubre el margen que aún queda hasta el mejor coste, se propone cerrar esa rama. Es una estimación y puede descartar un ganador. La multiplicación se separa en cociente y resto para proteger la aritmética de 64 bits.

Los sufijos `-quota1` a `-quota6` requieren el híbrido de 3.17 terminado en `-rank17-contest5-angle1-key3-stop13-warp0` sin otro selector. La opción equivalente es `VKCF_AV2_QUOTA`, desactivada por defecto. Los pares 1/2, 3/4 y 5/6 aplican factores de 55 %, 78 % y 96 %. Solo 5/6 incluyen la capa temporal 0 salvo que sea también la capa más alta. Los modos pares miden las propuestas manteniendo la búsqueda original. Los impares realizan los cortes.

### Verificación en tip96

SwiftShader con validación de sincronización comprobó en dos órdenes de referencias 180 regiones de 64×64, los cuatro códigos, el orden Morton, el borde y los mapas vecinos. Las auditorías en la RTX cotejaron con C++ las 193 800 regiones de 95 imágenes inter en cada prueba sin errores, con salida idéntica por SHA-256 a la referencia. Los tiempos de trabajadores incluyen descendientes y se solapan entre sí. Los ganadores se miden antes de la evaluación posterior de SDP.

| Auditoría | Ramas detenibles | Ganadoras | Tiempo inclusivo acumulado |
| --- | ---: | ---: | ---: |
| 2 | 569 | 105 | 56,37 ms |
| 6 | 6 166 | 1 844 | 791,03 ms |

En `loop318-tip96` se convirtió la escena de 96 imágenes 4K PQ, CRF 132, preset 5, LP 0, GOP normal y API de fotogramas. Los cuatro modos se midieron en serie. VMAF se calculó en una copia SDR de 1080p con mapeo tonal. La referencia de tamaño es CPU SIMD.

| Ruta | Tiempo | Mejora en fps | Bytes | VMAF | PSNR 4K |
| --- | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 79,719 s | — | 1 047 909 | 97,226 | 53,035 dB |
| Híbrido de control | 44,450 s | +79,34 % | 1 092 824 | 96,675 | 52,428 dB |
| quota1 | 40,763 s | +95,57 % | 1 091 024 | 96,657 | 52,428 dB |
| quota5 | 41,971 s | +89,94 % | 1 093 090 | 96,702 | 52,424 dB |

En la trayectoria activa de quota1 se cerraron 599 ramas frente a 5386 en quota5. El cambio de decisiones altera el árbol posterior. El tiempo que separa el control de quota1 supera con mucho el tiempo de trabajo identificado por la auditoría. El orden de prueba y la variación de carga impiden atribuir la diferencia al nuevo código. Una ronda de menos de 60 segundos por híbrido no acredita 2×. El banco rechazó 120 perfiles alterados de particionado y las combinaciones de selectores incompatibles.

AVM verificó las cuatro salidas de 96 imágenes sin errores, con CICP 9/16/9, rango limitado, profundidad de 10 bits y el MDCV esperado.

## 3.18.1 — Separación de las etapas de PD1

Con `VKCF_AV2_DETAIL=1`, el registro `pd1_phases` desglosa la preparación de cada bloque inter de PD1 y el trabajo del bucle final por área. El grupo intra incluye el croma en su tiempo conjunto. Los otros dos grupos separan los candidatos inter e intrabc según tengan o no coeficientes al final. El lector `benchmarks/av2-pd1.ps1` comprueba el recuento y la suma de tiempos contra el intervalo superior. Los datos detallados de la sonda y la velocidad sin instrumentación se obtienen por separado.

La sonda `probe318p-quota1` en RTX reprodujo la salida de quota1, con 599 cierres de ramas, sin diferencias de validación y con un lote máximo de 21,42 ms. Los 218 560 bloques sumaron 14 057,21 ms de preparación de los trabajadores. Preparar predictores y refinar vectores ocupó 8151,35 ms. Buscar alrededor de predictores ocupó 4043,67 ms. Ambas etapas reunieron el 86,75 % de la preparación. En la evaluación final, 69 836 candidatos intra acumularon 6848,37 ms de procesamiento de planos. En los 48 776 inter sin coeficientes, la predicción acumuló 2688,52 ms. En los 117 377 con coeficientes acumuló 2478,01 ms y el procesamiento de luma, 2913,68 ms. Los tiempos de los trabajadores pueden solaparse.

### Repetición con orden invertido

En `loop318p-tip96`, las seis ejecuciones usaron el mismo clip de 96 imágenes, CRF 132, preset 5 y LP 0. Se invirtió el orden de CPU, control híbrido y quota1 en la segunda ronda. La mejora conjunta compara los tiempos totales de codificación para las mismas 192 imágenes.

| Ruta | Primera | Segunda | Mejora conjunta en fps | Tamaño frente a CPU | Pérdida VMAF SDR |
| --- | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 69,825 s | 83,120 s | — | — | — |
| Híbrido de control | 43,044 s | 51,850 s | +61,17 % | +4,29 % | 0,551 |
| quota1 | 52,716 s | 52,734 s | +45,04 % | +4,11 % | 0,568 |

Las seis huellas SHA-256 coinciden con las respectivas salidas decodificadas de 3.18, incluidos los metadatos de HDR10. Cada control CPU registró menos del 0,01 % de uso medio de GPU. Los promedios globales de GPU en los híbridos fueron del 3,60 % al 5,21 %, con un máximo observado del 41 %. Son muestras del dispositivo completo.

La mejora del 95,57 % de la primera prueba aislada de quota1 no se reprodujo. El control híbrido ganó las dos comparaciones frente a quota1, que sigue siendo opcional. Ninguna de las rutas híbridas alcanzó 2× ni los 60 segundos mínimos por ejecución.

## 3.19 — Coste de las búsquedas de movimiento en PD1

La instrumentación opcional de `VKCF_AV2_DETAIL=1` registra las llamadas por referencia y área, la suma del área de los bloques, los cambios de vector y los tiempos acumulados totales y sin cambio. El lector valida cada grupo contra su fase superior y acepta los informes históricos. La prueba de PD1 rechazó 24 informes alterados en total.

La sonda `probe319-quota1` sobre las mismas 96 imágenes 4K de 10 bits reprodujo el SHA-256 de quota1 en la RTX 5070 Laptop. El lote más largo midió 17,68 ms. El diagnóstico se ejecutó separado de las mediciones de velocidad y conserva la selección de candidatos.

| Operación | Llamadas | Vector distinto al terminar | Trabajo acumulado | Trabajo sin cambio |
| --- | ---: | ---: | ---: | ---: |
| Refinamiento entero de ME | 121 562 | 110 208 | 1291,19 ms | 165,25 ms |
| ME con parada en el centro | 46 596 | 5248 | 214,92 ms | 156,03 ms |
| ME con precisión fraccionaria habilitada | 343 552 | 310 445 | 5906,09 ms | 480,17 ms |
| ME posterior al descarte de referencias | 0 | 0 | 0 | 0 |
| Búsqueda entera sobre el predictor | 410 662 | 396 403 | 1434,83 ms | 44,95 ms |
| Refinamiento del predictor | 338 414 | 268 964 | 3799,72 ms | 434,22 ms |

La comparación se hace entre el vector de entrada y el de salida. SVT prepara el centro con redondeo y ajuste de fase en `md_subpel_search` antes de comprobar la parada en `vkcf_seed_search`. De ahí que el centro pueda diferir de la entrada aun con cero rondas de vecinos. Un vector que no cambia también puede aportar un coste necesario para descartar referencias.

Las dos rutas de refinamiento fraccionario sumaron 9705,81 de 12 646,75 ms en las seis categorías. Incluyen la preparación y la prueba del centro. Las áreas superiores a 1024 píxeles reunieron el 80,03 % de esos 9705,81 ms. La prioridad para el siguiente experimento Vulkan es medir cuántos de estos centros reales y sus vecinos se pueden anticipar para cada referencia reconstruida. La versión 3.19 mide la carga pendiente y conserva la ruta híbrida actual.

## 3.20 — Selección de medio píxel a partir de las referencias de Vulkan

El selector experimental `-phase1` a `-phase6` usa las posiciones calculadas por `probeSubpel` en `av2_open_me.comp`. Cada referencia completa de 64×64 ya contiene la mejor de nueve posiciones muestreadas. El selector comprueba la proximidad al centro de SVT, la dispersión entre regiones y el error. Proyecta el desplazamiento sobre la cuadrícula real con la fase del predictor. En bloques PD1 de 10 bits y más de 1024 píxeles, sustituye la primera ronda por el centro y, como máximo, un vecino. SVT evalúa el coste de señalización y la distorsión en la reconstrucción de 10 bits y conserva las rondas más finas. Las regiones parciales y referencias no disponibles conservan su búsqueda. Este cambio reutiliza los datos de Vulkan sin nuevos envíos.

Las parejas 1/2, 3/4 y 5/6 amplían el radio de medio píxel a uno y a uno y medio. La primera se restringe a la capa más alta y la segunda protege la capa base. Las opciones pares calculan una propuesta sin modificar el resultado y verifican vector y coste contra la primera ronda de SVT. Las impares aplican la selección. El ajuste `VKCF_AV2_PHASE` se habilita con el perfil que termina en `-rank17-contest5-angle1-key3-stop13-warp0` y excluye otros selectores de partición.

En `probe320-phase6` la RTX 5070 Laptop reprodujo la huella de control con validación de Vulkan, 2160 envíos de CDEF y 48 de búsqueda conjunta. El lote máximo fue de 31,18 ms. En 95 imágenes inter, Vulkan produjo 1 221 660 vectores y evaluó 10 994 940 posiciones. El selector cubrió 23 554 de 264 945 búsquedas elegibles, el 7,91 % de los píxeles de estas consultas. Coincidieron vector y coste en 4913 propuestas, un 20,86 %. El desplazamiento estimado sobre las referencias de preanálisis tiene poca capacidad de predecir por sí solo el mínimo de la reconstrucción.

| Una ronda de tip96 | Segundos | Mejora en fps | Bytes | VMAF SDR | PSNR 4K |
| --- | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 78,587 | — | 1 047 909 | 97,226 | 53,035 dB |
| Híbrido de control | 49,691 | +58,15 % | 1 092 824 | 96,675 | 52,428 dB |
| phase5 | 52,724 | +49,05 % | 1 092 977 | 96,698 | 52,423 dB |

En `loop320-tip96` con preset 5, LP 0, API de fotogramas y CRF 132, phase5 aplicó 23 586 propuestas. Con el mapeo tonal a SDR 1080p perdió 0,527 puntos de VMAF frente a CPU y añadió un 4,30 % de bytes. Su tiempo superó al del híbrido de control. Una sola ronda no acredita estabilidad ni permite atribuir con precisión la diferencia. La opción sigue desactivada por defecto. La prueba C++ cubre referencias, movimiento negativo, redondeo, consenso y capacidad. El validador rechazó 114 informes alterados. AVM decodificó cada salida de 96 imágenes sin errores, en 10 bits de rango limitado, CICP 9/16/9 y con el MDCV esperado.

## 3.21 — Precisión adaptativa para las rondas de cuarto y octavo de píxel

El nuevo modo de `av2_open_me.comp` calcula el intervalo de los nueve SAD muestreados a medio píxel y su mínimo por referencia. Dos bits por referencia indican la precisión sugerida. Se almacena una palabra por región de 64×64 en la sección 11 del búfer de salida existente. Se transfiere únicamente esa sección adicional, sin otro envío. Cada comparación requiere un bloque PD1 de 10 bits con más de 1024 píxeles, al menos 16 por eje, y referencias válidas en todas las regiones que cubre. Los bordes parciales anulan el voto.

| Nivel | Máximo del mínimo SAD | Máximo del intervalo | Capa base | Otras capas |
| --- | ---: | ---: | --- | --- |
| 3 | 448 | 32 | Cuarto | Medio |
| 2 | 1024 | 96 | Completa | Medio |
| 1 | 2048 | 256 | Completa | Cuarto |
| 0 | Resto | Resto | Completa | Completa |

Se usa el nivel más restrictivo entre las regiones. SVT conserva el coste del centro y realiza al menos una ronda de medio píxel sobre la reconstrucción. La política respeta los límites de precisión ya fijados por SVT. El sufijo `-phase8` mantiene la búsqueda completa y comprueba cuántas propuestas reproducen el coste y el vector finales. `-phase7` detiene la búsqueda después de la ronda elegida. Ambas son experimentales y requieren el mismo perfil base de 3.20.

### Verificación

La prueba inicial de textura aleatoria solo activó el nivel cero y se rechazó por cobertura insuficiente. Se añadieron franjas planas con diferencias de luma controladas. Dos órdenes de siete referencias, pasos de fila irregulares y bordes parciales cubrieron los cuatro niveles en 180 regiones con SwiftShader y validación de sincronización. Todas las regiones coincidieron con el cálculo escalar de C++ y las demás secciones permanecieron idénticas. El validador de perfiles rechazó 192 informes alterados.

En la RTX 5070 Laptop, `probe321-phase8` produjo la misma huella que el control. El shader escribió 193 800 regiones de 95 imágenes inter. Se cotejaron con C++ 25 270 regiones de borde o muestreadas, sin discrepancias. De 264 945 búsquedas, se propuso acortar 70 046. Cubrieron el 30,22 % del área consultada. Los 29 124 resultados idénticos en coste y vector corresponden al 41,58 % de esas propuestas. Es una aproximación al buscador de SVT. La verificación del cálculo del mapa y la coincidencia del resultado final son mediciones distintas.

### Prueba de velocidad

En `loop321-tip96` se ejecutó una ronda de 96 imágenes 4K HDR10 con LP 0, preset 5, CRF 132, API de fotogramas y GOP normal. Los tiempos incluyen la preparación de cada proceso y excluyen la posterior decodificación para las métricas. El VMAF usa mapeo tonal a SDR de 1080p.

| Ruta | Segundos | Mejora en fps | Bytes | VMAF SDR | PSNR 4K |
| --- | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 82,471 | — | 1 047 909 | 97,226 | 53,035 dB |
| Híbrido de control | 51,708 | +59,49 % | 1 092 824 | 96,675 | 52,428 dB |
| phase7 | 53,147 | +55,18 % | 1 094 366 | 96,694 | 52,420 dB |

En la ruta activa se acortaron 39 915 búsquedas ME y 30 400 PME. El tamaño aumentó un 4,43 % frente a CPU y la pérdida fue de 0,532 puntos de VMAF. El control y phase7 realizaron 2563 envíos Vulkan cada uno. Open ME ocupó 350,97 y 355,19 ms de GPU respectivamente. En phase7 se midieron 2042,66 ms totales en la cola y un 3,76 % medio de actividad de todo el dispositivo, con pico del 30 %. Los tiempos de decisión de modos fueron 30,02 y 30,84 segundos de actividad en tiempo real, incluidos solapamientos. El objetivo de duplicar los fps en esta ronda exigía acabar en 41,235 segundos. No se promociona este perfil.

AVM decodificó los 96 fotogramas de phase7 sin errores, CICP 9/16/9, 10 bits de rango limitado y MDCV esperado. Las salidas de CPU y control tienen las huellas de 3.20.

### Repetición con perfil detallado

La sonda activa `probe321-phase7` reprodujo los 70 315 cortes y la misma salida SHA-256 que la conversión de velocidad. El lote máximo en esta repetición fue de 17,72 ms. Estas cifras de trabajo de los hilos se solapan. La auditoría además ejecuta una comprobación escalar del mapa, por lo que no sirve como referencia de velocidad.

| Medida | Auditoría phase8 | Activa phase7 |
| --- | ---: | ---: |
| ME y PME fraccionarios acumulados | 9296,86 ms | 7955,44 ms |
| Nanosegundos por píxel de bloque consultado | 4,615 | 3,957 |
| Bloques de preparación PD1 inter | 219 026 | 219 181 |
| Candidatos del bucle final instrumentado | 236 155 | 236 596 |
| PD1 acumulado | 76 529,02 ms | 71 540,21 ms |
| Aplicación del desbloqueo | 1719,63 ms | 1456,75 ms |

En estas sondas también bajaron etapas que el cambio no acelera directamente. Los tiempos de los trabajadores por sí solos no aíslan el efecto del nuevo mapa. La diferencia de 441 candidatos en la etapa final muestra que el cambio de precisión también modifica trabajo posterior. Para la siguiente iteración conviene medir los candidatos que llegan a evaluación rápida y final, cuyo trabajo en phase7 sumó 23,19 y 22,43 segundos de trabajadores respectivamente.

## 3.22 · Comparación espacial con candidatos reales de SVT-AV2

El shader de movimiento reutiliza nueve SAD y guarda el mínimo por región de 32×32 en un byte. En 4K son 8.160 bytes por fotograma inter y ningún envío adicional. SVT compara esta estimación con el error de movimiento y, en el sentido inverso, con un candidato intra ya evaluado. Los modos impares aplican el descarte experimental y los pares registran qué habría ganado sin cambiar la salida. Por defecto sigue desactivado.

La auditoría inicial encontró que incluso en el grupo de mayor confianza, intra ganaba 518 de 877 decisiones de la capa base y 10 de 3.079 en la capa 5. Por eso se limita la omisión de intra a la capa más alta. El descarte inverso conserva el competidor intra. En la segunda auditoría de la RTX 5070, 775.200 cuadrantes coincidieron con C++, el lote máximo duró 18,47 ms y la salida coincidió con el SHA-256 del control. Pasaron la prueba escalar, SwiftShader con validación de sincronización y las pruebas de perfiles, incluidos 240 casos inválidos de margen.

Prueba exploratoria loop322-tip96, 96 fotogramas 4K, preset 5, CRF 132, LP 0. VMAF se mide en SDR 1080p tras mapeo de tonos.

| Ruta | Segundos | Mejora sobre CPU SIMD | Bytes | VMAF |
| --- | ---: | ---: | ---: | ---: |
| CPU SIMD | 83,36 | — | 1.047.909 | 97,226 |
| Híbrido de control | 51,20 | +62,82 % | 1.092.824 | 96,675 |
| margin1 | 51,22 | +62,75 % | 1.093.788 | 96,710 |
| margin3 | 48,98 | +70,21 % | 1.092.097 | 96,720 |

margin3 omitió familias que reunían 834.981 candidatos generados antes de las podas internas. La media de uso global de GPU fue 3,43 % con pico del 36 % y 2.563 envíos. AVM verificó los 96 fotogramas de las cuatro salidas, 10 bits, CICP 9/16/9 y MDCV. Falta replicación para medir estabilidad y rendimiento sostenido.

## 3.23 · Dos decisiones por región en el mismo envío Vulkan

Los modos experimentales margin7 y margin8 combinan la máscara angular de la capa base con los márgenes de la versión 3.22. El shader calcula los nueve errores una vez. En la capa base escribe además una máscara de ocho direcciones en otra sección, si la capacidad permite mantener libre la última palabra. No cambia la cantidad de envíos. Se exige grado 2 para omitir intra en la capa 5 y grado 4, 5 y 6 para descartar movimiento en las capas 0–2, 3 y superiores, respectivamente.

Pasaron las pruebas escalares y de sincronización con SwiftShader, incluidos 720 cuadrantes con ambos órdenes de referencias, y las de perfiles con 336 casos de margen alterados. En la RTX 5070 Laptop, la auditoría margin8 sobre tip96 verificó 775.200 márgenes y 48.960 máscaras direccionales sin discrepancias y conservó la huella del control. El tiempo máximo de GPU por lote fue 24,67 ms en esa sonda.

### Escena de acción

Dos rondas alternadas en loop323-action240, 240 fotogramas por ejecución, 3840×2160 HDR10, preset 5, CRF 132, LP 0 y API de fotogramas. El tiempo incluye el arranque y el vaciado del codificador. La verificación posterior queda fuera.

| Ruta | Ronda 1 | Ronda 2 | Bytes | VMAF SDR 1080p | PSNR 4K |
| --- | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 141,274 s | 138,881 s | 984.448 | 95,507 | 54,089 dB |
| Híbrido margin7 | 68,647 s | 69,357 s | 1.030.841 | 94,769 | 53,630 dB |

La relación de fps fue 2,0580× y 2,0024×. El total de 480 fotogramas por ruta da 2,0300× (+103,00 %), +4,71 % de tamaño y −0,738 puntos VMAF tras mapeo de tonos. Las dos rondas de cada ruta coinciden por SHA-256. La segunda terminó solo 83 ms por debajo de la mitad del tiempo de CPU. Ninguna de las dos referencias CPU superó el 0,004 % medio de actividad global de GPU.

Cada ejecución híbrida empleó 5.342 envíos y excluyó 385.153 pruebas direccionales. Las clases descartadas por margen agrupaban 669.823 candidatos generados antes de los filtros internos. El trabajo de GPU cronometrado sumó 4,46 y 4,43 segundos. La utilización global media del dispositivo fue 6,86 % y 7,50 %, con picos de 46 % y 53 % y 546 MiB máximos registrados. La decisión de modos estuvo activa unos 36 segundos en cada ejecución. Sigue siendo una ruta híbrida.

Se comprobaron las huellas de los cuatro archivos. AVM decodificó las dos secuencias distintas de 240 fotogramas sin errores, con 10 bits, rango limitado, CICP 9/16/9 y MDCV correcto. La escena pasó los criterios individuales. La validación completa exige una segunda escena independiente.

### Segunda escena y balance de 3.23

En loop323-scene240, con idéntica configuración y orden alterno, los dos archivos de cada ruta coincidieron por SHA-256. La GPU registró 5,12 % y 6,93 % de uso medio global, picos de 55 % y 43 % y 541 MiB máximos.

| Ruta | Ronda 1 | Ronda 2 | Bytes | VMAF SDR 1080p | PSNR 4K |
| --- | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 165,471 s | 161,967 s | 1.801.234 | 96,534 | 53,638 dB |
| Híbrido margin7 | 92,347 s | 91,737 s | 1.879.621 | 95,556 | 52,866 dB |

Las mejoras fueron +79,19 % y +76,56 %. La segunda escena quedó en +77,87 % conjunto, +4,35 % de tamaño y −0,979 VMAF. Para alcanzar el doble faltó recortar 9,61 s y 10,75 s respectivamente. La decisión de modos estuvo activa 54,27 s, unos 23,3 s como única fase activa. AVM verificó ambas salidas de 240 fotogramas sin errores, 10 bits, CICP 9/16/9 y MDCV correcto.

En 960 fotogramas procesados por ruta entre ambas escenas y repeticiones, el rendimiento conjunto fue 1,8864× (+88,64 %). La validación global sigue pendiente. El método exige 2× en cada par de ejecuciones, al menos dos escenas, un máximo de +5 % de tamaño y una pérdida inferior a 1 VMAF. Cada fragmento de 240 fotogramas equivale a unos diez segundos de vídeo. Las ejecuciones de más de un minuto miden tiempo de proceso.

## 3.24 · Búferes privados para el filtro de desbloqueo

La opción experimental direct2 combina la lectura directa de planos de CDEF con la reutilización de los tres planos de respaldo de DLF en cada trabajador. Solo se utiliza en alta profundidad de bits con selección de filtro por cuantizador y VKCF_AV2_PLANES=1. Se restauran los bordes que la siguiente carga deja sin escribir, se separan los punteros antes de publicar la imagen, se renueva la reserva al cambiar de tamaño y se libera al destruir el trabajador. El modo de referencia conserva su comportamiento.

La sonda de 240 fotogramas con validación de Vulkan en la RTX 5070 finalizó sin discrepancias ni reinicios detectados. El lote más largo midió 19,70 ms. La salida fue idéntica por SHA-256 al archivo verificado de 3.23. Las pruebas de perfiles rechazaron ocho recuentos de DLF alterados. Pasaron la prueba escalar y la validación de sincronización por software.

En loop324-scene240 se midió una ronda adicional, con la misma segunda escena y los ajustes de 3.23. Los tiempos de preparación se acumulan dentro de tareas y pueden solaparse con otras etapas.

| Ruta | Tiempo total | Mejora sobre CPU | Preparación DLF | Preparación CDEF | Decisión de modos activa |
| --- | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 160,36 s | — | 3,49 s | 1,87 s | 85,53 s |
| margin7 | 92,16 s | +74,01 % | 1,55 s | 4,17 s | 54,15 s |
| margin7-direct2 | 94,40 s | +69,87 % | 1,02 s | 3,80 s | 56,25 s |

En direct2, seis reservas de 62.840.832 bytes en total se reutilizaron 678 veces, equivalentes a 7.101.014.016 bytes de reservas repetidas. El acceso directo CDEF evitó 7.041.945.600 bytes de copias acumuladas, con 96 imágenes directas y 7 que requirieron la ruta convencional. Son totales de trabajo a lo largo del clip, independientes de la capacidad de VRAM. La preparación de DLF bajó un 34,4 % y la de CDEF un 8,9 %. La velocidad total fue un 2,37 % inferior a margin7 en esta ronda. Se conserva el cambio como opción.

Los dos híbridos hicieron 6.183 envíos y alcanzaron un máximo registrado de 541 MiB en el dispositivo. Las medias de actividad global de GPU fueron 6,18 % y 5,72 % respectivamente. Los archivos de ambas rutas híbridas coinciden exactamente con la salida HDR10 de la segunda escena de 3.23. Se mantiene margin7 como referencia experimental. La siguiente investigación debe reducir el trabajo de la selección de modos en la segunda escena y conservar el margen de calidad.

## 3.25 · Selección de referencias antes del refinamiento

La pasada Vulkan de movimiento compara cada referencia con la mejor alternativa de la región, con las cuatro traslaciones hijas y con nueve posiciones de medio píxel. Devuelve por referencia un valor de cuatro bits en la sección 14 de las imágenes inter que no son de capa base. La capa base conserva su máscara de direcciones. En 4K se transfieren 8.160 bytes adicionales por imagen participante dentro del envío existente. No cambia el perfil por defecto.

El nuevo selector se aplica a bloques de PD1 de más de 1.024 píxeles. Exige acuerdo entre todas las regiones de 64×64 que intersectan el bloque. Cuando el error cambia poco con el desplazamiento también se exige cercanía entre el vector de SVT y la propuesta de GPU. Las referencias seleccionadas conservan un candidato con coste medido. Se evita la búsqueda entera adicional cuando corresponde y se limita la búsqueda fraccionaria. SVT mantiene sus reglas de precisión, redondeo, ajuste a la fase del predictor y coste de señalización.

Los perfiles scout1, scout3 y scout5 amplían progresivamente la cobertura. Las variantes pares auditan el resultado sin aplicar el recorte. Todos heredan margin7. La comparación de auditoría requiere una salida margin7 con la misma huella. Los contadores de trabajo entero y fraccionario se solapan cuando una misma referencia usa ambas etapas.

### Corrección en 4K

En probe325-scout6, el cálculo escalar independiente coincidió con la RTX 5070 en las 465.120 regiones de 228 imágenes. La salida coincidió por SHA-256 con el control margin7. El lote máximo midió 31,04 ms. De las 149.545 propuestas de la auditoría amplia, 66.080 correspondían a referencias presentes en la predicción ganadora para las que el refinamiento completo cambió el vector inicial. Ese recuento indica riesgo y no permite saber por sí solo si habría cambiado la decisión final.

Pasaron el ensayo escalar, la comparación de 180 regiones con SwiftShader bajo validación de sincronización, la auditoría con las capas de Vulkan en la RTX y las pruebas de informes, incluidos 120 perfiles alterados del selector.

### Prueba de velocidad en la segunda escena

loop325-scene240, una ronda exploratoria de 240 cuadros 3840×2160 HDR10, preset 5, CRF 132, LP 0 y API de fotogramas. VMAF tras mapeo de tonos a SDR 1080p. PSNR en 4K.

| Ruta | Tiempo | Mejora frente a CPU | Tamaño | VMAF | PSNR |
| --- | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 159,557 s | — | 1.801.234 B | 96,534 | 53,638 dB |
| margin7 | 90,204 s | +76,88 % | 1.879.621 B | 95,556 | 52,866 dB |
| scout1 | 93,128 s | +71,33 % | 1.878.983 B | 95,550 | 52,859 dB |
| scout5 | 91,678 s | +74,04 % | 1.894.915 B | 95,546 | 52,817 dB |

scout1 seleccionó 22.424 referencias y scout5 seleccionó 149.250. El perfil amplio evitó 71.344 refinamientos enteros y limitó 113.726 búsquedas fraccionarias. La suma de trabajo en PD1 descendió de 132,50 a 127,69 segundos de trabajadores. El tiempo de ejecución aumentó 1,47 segundos, con una imagen más procesada por CDEF y 48 envíos adicionales en el conjunto de la conversión. La actividad media del dispositivo pasó de 6,40 % a 6,76 %, con picos de 46 % y 48 % respectivamente.

La pérdida de scout5 fue de 0,989 puntos de VMAF y el tamaño creció un 5,20 %, por encima del 5 % admitido. scout1 perdió 0,985 puntos y creció un 4,32 %. Ninguna variante mejora el rendimiento total de margin7. Se conserva 3.23 como referencia experimental. La validación global de 2× sigue pendiente.

AVM decodificó los 240 fotogramas de cada una de las cuatro salidas sin errores y verificó CICP 9/16/9, rango limitado, profundidad de 10 bits y la información de masterización esperada en todos los casos.

## 3.26 · Coste exacto del centro de la búsqueda de movimiento

El perfil experimental origin1 reutiliza los resultados de Vulkan para el vector de movimiento cero en las búsquedas ME y PME. En las imágenes con predicción temporal interpolada (TIP), el shader ya calcula la suma de diferencias y la suma de sus cuadrados para las dos referencias reconstruidas, por regiones de 8×8. Se comprueba la identidad de las imágenes, la dirección y el paso de cada plano, la geometría y la presencia de los datos antes de consumirlos. Se acumulan las estadísticas en 64 bits y se redondea una vez por bloque. SVT calcula el coste de señalizar el vector y continúa con los pasos restantes. No se requieren nuevos envíos ni transferencias.

El perfil origin2 compara ambos resultados con el cálculo de SVT en cada acierto. En probe326-origin2 la RTX 5070 Laptop coincidió en 36.917 de 36.917 comparaciones de varianza y error cuadrático, que cubren 209.884.288 píxeles. Hubo 16.787 bloques de al menos 4.096 píxeles. Se publicaron mapas para 200 de los 240 fotogramas. El lote de GPU más largo duró 19,54 ms. Pasaron las pruebas escalares de límites, identidad y redondeo, la validación Vulkan con SwiftShader, la sonda física y las pruebas de informes, incluidos 32 casos alterados del selector.

### Segunda escena 4K HDR10

Una ronda exploratoria de loop326-scene240 con 240 fotogramas, preset 5, CRF 132, LP 0 y API por fotogramas. Se incluye el arranque y el vaciado. VMAF sobre una copia SDR 1080p con mapeo de tonos y PSNR en 4K.

| Ruta | Tiempo | Mejora frente a CPU | Tamaño | VMAF | PSNR |
| --- | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 127,128 s | — | 1.801.234 B | 96,534 | 53,638 dB |
| margin7 | 76,033 s | +67,20 % | 1.879.621 B | 95,556 | 52,866 dB |
| origin1 | 79,844 s | +59,22 % | 1.879.621 B | 95,556 | 52,866 dB |

Las salidas coinciden por SHA-256 con los archivos de CPU y margin7 ya decodificados y verificados en 3.23. Los dos híbridos produjeron exactamente el mismo vídeo, +4,35 % en tamaño y −0,979 puntos VMAF respecto a CPU. Ambos realizaron 6.183 envíos. La utilización global media del dispositivo fue del 7,03 % para margin7 y del 6,60 % para origin1. Los picos de uso de memoria del dispositivo fueron 753 y 737 MiB. El control CPU registró 0,37 % de actividad media de GPU con un pico de 43 %. La carga de otras aplicaciones y las diferencias de tiempo entre tandas impiden atribuir la variación solo al cambio de código.

origin1 evitó el cálculo central sobre 209.884.288 píxeles, pero en esta ronda tardó 3,81 s más que margin7. La selección de modos estuvo activa 43,62 s frente a 41,12 s y ocupó en exclusiva 19,51 s frente a 16,95 s. Se mantiene desactivada la reutilización por defecto. El objetivo de duplicar la tasa de la CPU en esta tanda exigía 63,564 s o menos.

## 3.27 · Concurrencia efectiva en la selección de modos

Con VKCF_AV2_ACTIVITY=1, SVT captura número de imagen, capa temporal y tipo intra antes de publicar la tarea al siguiente consumidor. La información cabe en los 16 bytes del evento original. Al cerrar la sesión se reconstruye la cronología de tareas terminadas en orden temporal. Se cuentan las imágenes distintas activas y se descuenta el trabajo en paralelo para medir la duración de cada tramo una sola vez. La capa 8 identifica imágenes intra. La traza conserva el límite de eventos del perfilador y rechaza resultados incompletos para este análisis.

Para consultar el perfil se puede ejecutar `./benchmarks/av2-md-frames.ps1 -Profile ruta/diagnostic.json -Frames 240`. Se contrastan tareas, trabajo acumulado, cobertura y tiempo exclusivo frente al perfil global. El tiempo exclusivo corresponde a intervalos en que solo estaba activa la selección de modos entre las etapas instrumentadas. Las filas por capa requieren además que todos los trabajadores de selección de modos estén procesando la misma imagen. La métrica sin espera de valla descuenta los intervalos señalizados de espera Vulkan. No mide por sí misma la inactividad de toda la tarjeta ni representa un ahorro garantizado.

### Resultados de diagnóstico

Sondas probe327-action y probe327-md en la RTX 5070 Laptop, margin7, 4K HDR10, preset 5, CRF 132, LP 0, trazas detalladas y validación Vulkan activadas. Estos tiempos sirven para localizar trabajo y se excluyen del banco de velocidad.

| Métrica de selección de modos | Acción | Segunda escena |
| --- | ---: | ---: |
| Fotogramas contabilizados | 240 | 240 |
| Tareas terminadas | 6.691 | 7.273 |
| Máximo de trabajadores simultáneos | 14 | 13 |
| Máximo de fotogramas simultáneos | 2 | 2 |
| Tiempo activo | 37,602 s | 47,400 s |
| Tiempo con dos fotogramas en paralelo | 5,721 s | 8,803 s |
| Tiempo exclusivo total | 14,886 s | 20,424 s |
| Tiempo exclusivo con dos fotogramas | 2,292 s | 4,586 s |
| Tiempo exclusivo de las 10 imágenes de capa 0 | 7,881 s | 7,387 s |
| Tiempo exclusivo de las 112 imágenes de capa 5 | 0,368 s | 0,396 s |

En las dos escenas, las cinco imágenes con mayor tiempo exclusivo sin espera de valla pertenecían a la capa 0. Esa capa concentró el 52,94 % y el 36,17 % del tiempo exclusivo total, respectivamente. En la segunda escena, las imágenes 96 y 128 sumaron 2,759 s de tiempo exclusivo. La capa 5 sumó más segundos de trabajadores que la capa 0 en ambos casos, pero gran parte de ese trabajo coincidió con otras tareas. La siguiente iteración GPU debe preevaluar candidatos de la capa base y comprobar su efecto sobre los fotogramas dependientes. Acelerar solo su tiempo exclusivo sería insuficiente para cerrar la diferencia de 12,47 s observada en la ronda de 3.26.

Ambas sondas reprodujeron byte por byte las salidas HDR10 verificadas de 3.23. No se perdieron eventos ni aparecieron discrepancias de identidad. El mayor tiempo de GPU por lote fue de 35,97 ms y 36,41 ms, respectivamente. Pasaron los ensayos de tareas fuera de orden, tareas coincidentes y disjuntas, fronteras de igual instante, identificación de imágenes, sincronización con SwiftShader y 15 perfiles alterados. El nuevo diagnóstico conserva la decisión del codificador.

## 3.28 · Predicción angular de la capa temporal base

La ruta ray calcula 56 costes direccionales en Vulkan a partir de la luma de preanálisis. Cada grupo de 128 hilos cubre una región de 32×32. Se usan 64 muestras, los bordes superior e izquierdo originales y ocho direcciones con siete desplazamientos de tres grados. Los costes son estimaciones para la selección inicial. SVT evalúa los candidatos restantes en las imágenes reconstruidas. Cada región devuelve dos palabras con 28 indicadores cada una, 65.280 bytes por fotograma 4K de capa base, dentro del mismo envío de la búsqueda de movimiento.

Los modos ray1, ray3 y ray5 proponen descartar alternativas por encima del mejor coste más (mejor coste + 64) dividido por 4, 8 y 16 respectivamente. ray1 conserva la dirección central y los dos vecinos inmediatos. ray3 y ray5 conservan la dirección central. También se conservan las alternativas si falta el borde superior o izquierdo, la región está incompleta o alguna de las regiones del bloque discrepa. Solo se evalúan alternativas que superaron las dos reglas angulares previas y cuando ya existe un resultado válido en PD1.

Las opciones pares ray2, ray4 y ray6 comparan los mapas con una implementación escalar que genera las pendientes mediante trigonometría. Mantienen las decisiones del control margin7 y señalan los candidatos que habrían sido descartados. El perfil de velocidad comprueba que las variantes de auditoría no se usen para acreditar rendimiento.

La validación con SwiftShader comprobó las tres políticas en dos órdenes de referencias, 360 regiones por política y orden, con centinelas y verificación de los mapas vecinos. Pasaron las pruebas de perfiles con 132 casos alterados. La sonda 4K probe328-ray6 en la RTX 5070 Laptop cotejó 81.600 regiones sin discrepancias y reprodujo la huella de margin7. El mayor lote de GPU duró 36,37 ms. De 593.892 candidatos medidos, ray6 habría descartado 379.406. SVT rechazó 340.119 en la primera etapa y 2.811 terminaron ganando. Estas evaluaciones sumaron 1,029 segundos de trabajo de los hilos. Se eligió la variante conservadora para el ensayo de velocidad.

### Segunda escena 4K

Una ronda de loop328-scene240, 240 fotogramas 3840×2160 HDR10, LP 0, preset 5, CRF 132 y API de fotogramas. VMAF con mapeo tonal a SDR 1080p, PSNR en 4K.

| Ruta | Tiempo | Mejora frente a CPU | Tamaño | VMAF | PSNR |
| --- | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 164,073 s | — | 1.801.234 B | 96,534 | 53,638 dB |
| margin7 | 94,097 s | +74,37 % | 1.879.621 B | 95,556 | 52,866 dB |
| ray1 | 91,498 s | +79,32 % | 1.872.233 B | 95,593 | 52,863 dB |

ray1 descartó 111.464 de 362.981 candidatos elegibles en 35.407 bloques. El tiempo exclusivo de la capa base bajó de 8,885 s a 8,678 s. Se redujeron las imágenes tratadas por CDEF de 115 a 113 y los envíos totales de 6.183 a 6.092. La actividad global media del dispositivo pasó de 6,02 % a 5,96 %, con picos de 45 % y 50 % y máximos de memoria de 650 y 698 MiB. Es una ronda exploratoria. El cambio de decisiones también afecta a los fotogramas posteriores, por lo que los 2,60 s de diferencia no pueden atribuirse solo a las pruebas direccionales omitidas.

La pérdida de ray1 fue de 0,941 puntos VMAF y el exceso de tamaño de 3,94 %. AVM decodificó las tres salidas completas sin errores con rango limitado, 10 bits, CICP 9/16/9 y el MDCV esperado. El objetivo de 2× requería 82,037 s en esta tanda. Se conserva ray1 como opción para pruebas posteriores y margin7 como control.

## 3.29 · Particiones iniciales para las imágenes de referencia

El shader prepara árboles de 128×128 usando los mínimos de los errores reales de la búsqueda entera a 64×64 y 32×32, y la estimación espacial de las nueve direcciones del perfil margin7. Cuando faltan bordes se usa solo la evidencia temporal. Cada grupo decide si divide un nodo en cuatro, mantiene bloques de 64 o une cuatro hermanos de movimiento coherente. Para unirlos se exige la misma referencia y el mismo vector. Los bordes incompletos quedan en SVT.

La reducción se ejecuta después de una barrera de cómputo en el mismo envío Vulkan. La GPU escribe en una zona separada del búfer y regresan 510 palabras por imagen inter 4K, 2.040 bytes. Se reutiliza el espacio libre a continuación de los 15 mapas y se protege la última palabra de presupuesto de la imagen. La ruta requiere capacidad suficiente y comprueba todos los nodos antes de aplicar el árbol. La segunda búsqueda PD1 sigue evaluando las decisiones de codificación en SVT.

Las políticas root1, root3 y root5 entran únicamente si el perfil margin7 no sustituyó ya la primera búsqueda de particiones PD0 de un superbloque de referencia. Incluyen la capa temporal base. Los niveles admiten respectivamente cero nodos difíciles, hasta un cuarto y todos. Los modos pares cotejan los árboles con una implementación escalar y miden las decisiones nativas sin aplicar los cambios. La comparación de rendimiento excluye las auditorías y exige la huella de margin7 para ellas.

### Auditoría

En SwiftShader con validación de sincronización se comprobaron dos órdenes de referencias, incluidos árboles parciales y datos adyacentes. Las pruebas de informes rechazaron 96 casos alterados del selector. En la sonda probe329-root6, la RTX 5070 Laptop coincidió con la implementación escalar en 121.380 árboles de 238 imágenes inter y mantuvo la salida de margin7 byte por byte. El lote máximo de GPU duró 19,64 ms.

La política amplia identificó 7.365 superbloques de 256×256 de las 11.955 búsquedas PD0 que quedaban en CPU. Estas búsquedas sumaron 26,332 s de trabajo acumulado entre hilos, sobre un total PD0 de 30,253 s. El tiempo transcurrido depende del solapamiento y del coste posterior de PD1. En la capa 0 hubo 1.200 propuestas que sumaron 5,875 s de trabajo de PD0. El tamaño de la partición propuesta coincidió con la elección nativa de SVT en 540.372 de 1.885.440 celdas muestreadas de 16×16 (28,66 %). Este último dato mide la aproximación a SVT, independiente de la concordancia entre GPU y el algoritmo escalar.

### Segunda escena 4K

loop329-scene240, una ronda de 240 fotogramas 3840×2160 HDR10, preset 5, CRF 132, LP 0 y API de fotogramas. Se incluyen el arranque y el vaciado. VMAF tras mapeo a SDR 1080p, PSNR en 4K.

| Ruta | Tiempo | Mejora frente a CPU | Tamaño | VMAF | PSNR |
| --- | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 153,466 s | — | 1.801.234 B | 96,534 | 53,638 dB |
| margin7 | 87,628 s | +75,13 % | 1.879.621 B | 95,556 | 52,866 dB |
| root1 | 85,352 s | +79,80 % | 1.908.120 B | 95,515 | 52,839 dB |
| root5 | 74,660 s | +105,55 % | 1.983.037 B | 95,513 | 52,816 dB |

root1 sustituyó 3.177 búsquedas adicionales, 414 de capa base. root5 sustituyó 7.365, incluidas las 1.200 de capa base. Las búsquedas PD0 restantes bajaron de 11.955 a 4.590 y su consumo acumulado de 29,842 a 3,899 segundos de trabajadores. El tiempo activo de selección de modos bajó de 51,735 a 39,428 s y su tiempo exclusivo en la capa base bajó de 8,166 a 5,241 s. La actividad media de GPU en el dispositivo fue 6,37 %, 7,43 % y 7,94 % para margin7, root1 y root5. Los picos de uso de memoria fueron 588, 586 y 586 MiB.

### Tamaño y calidad

Con root5 se superó el umbral de velocidad de la segunda escena. Es una sola medición. Se excedieron los límites de tamaño (+10,093 % frente al máximo de 5 %) y de pérdida de VMAF (1,0212 frente a menos de 1). Con root1 el aumento fue 5,934 % y la pérdida 1,0195. Ninguna opción se habilita de forma predeterminada.

| Capa | Cantidad de imágenes | Bytes margin7 | Bytes root5 | Diferencia |
| --- | ---: | ---: | ---: | ---: |
| 0, incluidas dos intra | 12 | 593.750 | 601.310 | +7.560 |
| 1 | 10 | 239.168 | 254.259 | +15.091 |
| 2 | 18 | 272.565 | 297.528 | +24.963 |
| 3 | 32 | 276.866 | 301.020 | +24.154 |
| 4 | 56 | 241.789 | 273.148 | +31.359 |
| 5 | 112 | 253.447 | 253.736 | +289 |

Con la misma suma de índices de cuantización por capa en los tres híbridos, las capas 1 a 4 concentran 95.567 de los 103.416 bytes adicionales sobre margin7. Los recuentos por capa excluyen el contenedor IVF. Faltaría recortar al menos 91.742 bytes del archivo root5 (4,63 %) y recuperar más de 0,0212 puntos de VMAF manteniendo un tiempo máximo de 76,733 s en condiciones equivalentes. La siguiente prueba debe distinguir las divisiones excesivas de las insuficientes comparando los tamaños elegidos por SVT y por la GPU, y ajustar las cuatro capas intermedias.

AVM decodificó correctamente los 240 fotogramas de cada una de las cuatro salidas. Se comprobaron sus huellas, 10 bits, CICP 9/16/9, rango limitado y MDCV esperado.

## 3.30 · Distribución de tamaños de PD0

La auditoría de las particiones propuestas toma la unidad superior izquierda de 4×4 de cada celda de 16×16, tal como hace el recuento de coincidencias. Agrupa los resultados por tamaño propuesto, evidencia de movimiento en los cuatro hijos de 8×8 y coste espacial del cuadrante. También cuenta las oportunidades de ampliar o reducir el tamaño que SVT dejó abiertas para PD1. Estas últimas pueden coincidir en la misma unidad. Solo se registran estos datos en modo auditoría.

El informe se obtiene con `./benchmarks/av2-root-sizes.ps1 -Profile ruta/diagnostic.json -Group layer`. Las otras agrupaciones son confidence, texture y all. Se cotejan celdas, hojas por tamaño y coincidencias exactas. Pasaron 11 pruebas con histogramas alterados. En probe330-root6 se verificaron 121.380 árboles de 238 imágenes inter en la RTX con capas Vulkan activadas. El resultado coincide por SHA-256 con margin7, sin discrepancias en los árboles. El lote máximo duró 20,66 ms.

| GPU | SVT <32 | SVT 32 | SVT 64 | SVT 128 | SVT 256 | Rectangulares | Ampliación | Reducción |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 32 | 12.457 | 98.308 | 321.600 | 156.176 | 47.184 | 209.603 | 106.828 | 113.007 |
| 64 | 1.188 | 13.460 | 434.512 | 390.128 | 115.248 | 75.656 | 9.324 | 10.069 |
| 128 | 0 | 0 | 336 | 7.552 | 1.920 | 112 | 0 | 0 |

Sobre 1.885.440 muestras, root5 proponía 32×32 el 44,83 % de las veces y SVT un 5,93 %. En cambio, SVT eligió cuadrados de 128 o 256 en el 38,09 % de las muestras frente a un 0,53 % de 128 en la GPU. De las propuestas de 32 con coste espacial bajo (código ≤8), SVT eligió 220.032 cuadrados de al menos 64 y solo 12.200 de 32. La siguiente prueba debe dar más peso a la homogeneidad espacial al agrupar.

## 3.31 · Agrupación según el error espacial y temporal

El shader usa el menor de dos costes por cuadrante de 32×32, el SAD de movimiento y la cota superior del intervalo que representa el coste espacial cuantizado. Los cuadrantes sin borde conservan la medida temporal. Un nodo de 64 se divide cuando dos o más cuadrantes tienen error alto o cuando uno tiene error alto y hay evidencia adicional de variación. Los nodos con error máximo y suma de errores suficientemente bajos pueden formar una región de 128, incluso con vectores distintos. El modo root7 es intermedio, root9 favorece más agrupaciones y root11 conserva más detalle. Los modos pares auditan. El espacio en memoria y los envíos son los de 3.29.

Pasaron las pruebas con SwiftShader y validación de sincronización para las cuatro políticas de árboles, las pruebas de perfiles con 192 casos alterados y la sonda física probe331-root8. En esta última, las 121.380 raíces coincidieron con el cálculo escalar. La salida mantuvo la huella de margin7 y el lote de GPU más largo duró 35,32 ms. Sobre las mismas 1.885.440 muestras de PD0, la coincidencia de tamaño pasó de 28,66 % en root6 a 42,15 % en root8. Los cuadrados de 32 pasaron de 44,83 % a 15,07 % y los de 128 de 0,53 % a 42,27 %.

### Segunda escena 4K

Una ronda de loop331-scene240 con 240 fotogramas 3840×2160 HDR10, preset 5, CRF 132, LP 0, API de fotogramas y tiempos de inicio y vaciado incluidos. VMAF tras mapeo de tonos a SDR 1080p y PSNR en 4K.

| Ruta | Tiempo | Mejora frente a CPU | Bytes | Exceso | VMAF | PSNR |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 156,396 s | — | 1.801.234 | — | 96,534 | 53,638 dB |
| root5 | 74,600 s | +109,65 % | 1.983.037 | 10,09 % | 95,513 | 52,816 dB |
| root7 | 76,775 s | +103,71 % | 1.984.795 | 10,19 % | 95,430 | 52,702 dB |
| root9 | 77,673 s | +101,35 % | 2.017.423 | 12,00 % | 95,410 | 52,633 dB |
| root11 | 73,132 s | +113,85 % | 1.977.946 | 9,81 % | 95,450 | 52,754 dB |

Los cuatro híbridos sustituyeron 28.560 de las 33.150 búsquedas iniciales. root11 redujo el coste acumulado en PD1 de 124,65 s a 118,38 s respecto de root5. Registró una media global de uso de GPU del 7,76 %, un pico del 45 %, 528 MiB de memoria máxima del dispositivo y 6.187 envíos. CPU y root5 reprodujeron las huellas de 3.29. La pérdida de VMAF de root11 fue 1,0845 puntos. Un aumento de la coincidencia con PD0 no garantizó una mejor compresión. Se conserva root5 como control rápido y margin7 como control de calidad.

AVM decodificó los 1.200 fotogramas de las cinco salidas sin errores. Se verificaron 10 bits, CICP 9/16/9, rango limitado y el MDCV esperado.

## 3.32 · Refinamiento selectivo en la segunda pasada

Se conserva el árbol inicial de root5. Dentro del mismo shader, una región de 64 que se divide en cuatro bloques de 32 puede activar dos decisiones de refinamiento. Se exige que al menos dos cuadrantes superen un error de 3.328, medido como el mínimo entre el SAD temporal y la estimación espacial. Si el error combinado alcanza 12.288, root13 permite ampliar la búsqueda un nivel. Si el máximo supera 4.608, root15 permite bajarla un nivel. root17 permite las dos opciones cuando se cumplen ambas condiciones. Las máscaras ocupan los bits 12 a 19 de la palabra de árbol original. Se valida que señalen hijos de 64 realmente divididos y que las direcciones coincidan con el modo solicitado.

Las pruebas de SwiftShader bajo validación de sincronización contrastaron las siete políticas de árboles con el cálculo escalar. Los ensayos de perfiles rechazaron 360 casos alterados. La sonda probe332-root18 comprobó 121.380 árboles completos o de borde de 238 imágenes inter en la RTX 5070 Laptop sin discrepancias. Mantuvo la huella de margin7. La duración máxima de un lote fue 38,27 ms. Las marcas habilitan alternativas de PD1 y el codificador conserva sus demás restricciones. Las cantidades no miden el número de ganadores modificados.

### Segunda escena 4K

Una ronda de loop332-scene240, 240 fotogramas 3840×2160 HDR10, preset 5, CRF 132, LP 0 y API de fotogramas. Tiempos con arranque y vaciado, VMAF en SDR 1080p tras mapeo tonal y PSNR en 4K.

| Ruta | Tiempo | Mejora frente a CPU | Bytes | Exceso | VMAF | PSNR |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 150,570 s | — | 1.801.234 | — | 96,534 | 53,638 dB |
| root5 | 74,594 s | +101,85 % | 1.983.037 | 10,09 % | 95,513 | 52,816 dB |
| root13 | 83,149 s | +81,08 % | 1.965.452 | 9,12 % | 95,531 | 52,817 dB |
| root15 | 83,295 s | +80,77 % | 1.954.608 | 8,51 % | 95,511 | 52,813 dB |
| root17 | 89,701 s | +67,86 % | 1.934.033 | 7,37 % | 95,491 | 52,816 dB |

Las cuatro variantes sustituyeron 28.560 de 33.150 búsquedas iniciales y usaron el árbol en 7.365 superbloques. De ellos, 1.200 corresponden a la capa temporal base. En root17 hubo 12.435 regiones con opción de ampliar y 11.246 con opción de subdividir. Ahorró 49.004 bytes frente a root5 a cambio de 15,11 s adicionales y una caída de 0,0224 puntos VMAF. El tiempo acumulado de los hilos en PD1 pasó de 126,65 s a 148,51 s. En los diez fotogramas de capa base, el tiempo de decisión de modo sin actividad simultánea de otras imágenes en las etapas registradas pasó de 5,20 a 13,06 s. Esa diferencia equivale al 52 % del aumento de duración total. Conviene que la GPU seleccione directamente el tamaño en las regiones de mayor confianza y limitar las comparaciones adicionales en la capa base.

Con root5 el uso global del dispositivo fue del 6,44 % en promedio, con un pico del 52 % y 528 MiB máximos observados. La marca de tiempo de las operaciones de GPU sumó 4,60 s en 6.092 envíos. La CPU sigue participando en las decisiones de modo y la codificación final. Se comprobó por SHA-256 que CPU y root5 reprodujeron, cada uno, sus respectivas salidas en 3.29, 3.31 y 3.32. El cociente entre tiempos acumulados fue 2,057× en esta escena. El exceso del 10,09 % y la pérdida de 1,0212 puntos dejan a root5 fuera del objetivo conjunto. Ninguna de estas variantes supera los tres umbrales a la vez.

AVM decodificó los 1.200 fotogramas de las cinco salidas sin errores. Se verificaron en cada una 10 bits, CICP 9/16/9, rango limitado y los metadatos de la pantalla de masterización HDR10.

## 3.33 · Particiones rectangulares decididas por Vulkan

Sobre los nodos de 64×64 que root5 partiría en cuatro, el shader considera dos rectángulos de 64×32 o dos de 32×64. Para cada pareja de cuadrantes calcula el exceso de SAD de usar la misma referencia frente a elegir dos referencias por separado. Le suma 384 por píxel de distancia Manhattan entre sus vectores enteros, hasta 4.096 de penalización. Cada pareja elige su propia referencia. Se suman los dos costes en cada orientación. Si la mejor opción tiene coste suficientemente bajo y ventaja suficiente sobre la otra, se propone esa orientación a PD1. Se conservan los cuadrados en empates. Se trata de una estimación a partir del preanálisis. SVT conserva sus restricciones de partición y las decisiones finales.

Se reutilizan las dos máscaras de 3.32 en modos independientes, sin aumentar el tamaño del mapa ni agregar envíos para calcular estas propuestas. Se rechazan máscaras simultáneas en un mismo nodo. Los umbrales de coste y diferencia son 512 y 256 en root19, 1.536 y 96 en root21, 3.072 y 0 en root23. Las variantes pares auditan. El informe distingue el número de hojas de cada forma y comprueba la suma de áreas. Los recuentos por orientación de SVT son subconjuntos del total de rectángulos.

### Corrección

SwiftShader pasó la comparación con el cálculo escalar y la validación de sincronización en los dos órdenes de referencias. Las pruebas de perfiles rechazaron 576 casos inválidos y 15 histogramas alterados. La auditoría probe333-root24 de la RTX 5070 Laptop comprobó 121.380 árboles de 238 imágenes inter sin diferencias, con un máximo de 33,12 ms por lote. La secuencia conservó la huella de margin7.

Sobre 1.885.440 celdas de 16×16, 544.144 propuestas coincidieron con la forma nativa. En las regiones donde Vulkan propuso 64×32, SVT eligió esa forma en 50.608 de 241.152 muestras. Para 32×64 coincidieron 4.720 de 213.872. En total SVT eligió 197.952 muestras de 64×32 y 19.832 de 32×64. Esa asimetría recomienda medir las dos orientaciones por separado en más contenido.

### Segunda escena 4K

loop333-scene240, una ronda por ruta, 240 imágenes HDR10 3840×2160, preset 5, CRF 132 y LP 0. API de fotogramas con arranque y vaciado incluidos, VMAF sobre SDR 1080p tras mapeo tonal y PSNR en 4K.

| Ruta | Tiempo | Mejora frente a CPU | Bytes | Exceso | VMAF | PSNR |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 155,837 s | — | 1.801.234 | — | 96,534 | 53,638 dB |
| root5 | 73,546 s | +111,89 % | 1.983.037 | 10,09 % | 95,513 | 52,816 dB |
| root19 | 75,286 s | +106,99 % | 1.986.398 | 10,28 % | 95,456 | 52,789 dB |
| root21 | 76,626 s | +103,37 % | 1.979.606 | 9,90 % | 95,408 | 52,735 dB |
| root23 | 72,086 s | +116,18 % | 1.971.289 | 9,44 % | 95,443 | 52,746 dB |

Las cuatro rutas híbridas sustituyeron 28.560 de 33.150 búsquedas iniciales. root23 propuso 30.144 hojas de 64×32 y 26.734 de 32×64. Frente a root5, el tiempo acumulado de PD1 entre hilos bajó de 123,07 a 119,37 s. Esta ejecución ahorró 1,46 s de reloj y 11.748 bytes, con una caída de 0,071 puntos VMAF. La GPU registró un 9,50 % de uso medio global, un pico del 42 % y 565 MiB de memoria máxima observada. Los 6.139 envíos sumaron 4,94 s de GPU.

root23 perdió 1,0918 puntos VMAF frente a CPU y excedió en 79.994 bytes el máximo admitido. Las capas intermedias 1 a 4 sumaron 168.848 bytes de exceso. En la última capa, 83 de las 112 imágenes perdieron al menos un punto. Queda pendiente recuperar calidad y tamaño antes de la prueba repetida en dos escenas.

AVM decodificó los 1.200 fotogramas de las cinco salidas sin errores. Las cinco conservaron los 10 bits, el rango limitado, CICP 9/16/9 y los metadatos MDCV esperados.

## 3.33.1 · Comparación de formas en dos escenas

El selector `-Rectangles` de `benchmarks/av2-root-sizes.ps1` limita el recuento a las celdas donde se sustituyeron cuatro cuadrados de 32×32. Calcula la diferencia de coincidencias respecto a mantener esos cuadrados o conservar un único bloque de 64×64. Solo acepta histogramas de auditoría con desglose de orientaciones. Se comprobaron agrupaciones por textura, formas opuestas y rechazo de perfiles sin desglose.

En probe333-action24 se verificaron otros 121.380 árboles de 238 imágenes inter. El lote más largo de la RTX duró 37,62 ms. La secuencia coincidió por SHA-256 con su control margin7. Las dos auditorías suman 242.760 árboles sin diferencias entre C++ y Vulkan.

| Muestra 4K | Propuesta | Celdas | Coincidencias con SVT | Si se mantiene 32×32 | Si se elige 64×64 |
| --- | --- | ---: | ---: | ---: | ---: |
| Acción | 64×32 | 52.976 | 17.872 | 15.248 | 10.080 |
| Acción | 32×64 | 61.200 | 448 | 20.640 | 15.232 |
| Segunda escena | 64×32 | 241.152 | 50.608 | 24.868 | 82.368 |
| Segunda escena | 32×64 | 213.872 | 4.720 | 26.688 | 84.240 |

Con las propuestas verticales se perdieron coincidencias frente a los cuadrados de 32 en todas las capas de ambas muestras. En la capa base, las horizontales también perdieron 1.836 coincidencias en acción y 608 en la segunda escena. En las capas 2 a 4 las horizontales ganaron en ambas. La siguiente comparación puede aislar el efecto de conservar solo horizontales fuera de la capa base. El recuento mide coincidencias con el análisis de SVT. El efecto en bitrate y calidad exige codificar.

## 3.34 · Orientación horizontal y protección de las referencias

A partir de los costes de root23, root25 usa 64×32 cuando ganan las parejas horizontales. Conserva los cuadrados de 32×32 si ganan las verticales o hay empate. root27 genera directamente el árbol de cuadrados de root5 en la capa base, sin evaluar las parejas en esa capa. root29 mantiene ambas reglas y reserva el análisis inicial nativo para los superbloques de capas 1 a 3 si más de una cuarta parte de sus nodos de 64×64 son difíciles. La GPU ya indica el número de esos nodos por cada árbol de 128×128 a partir del error temporal y espacial. Se reutiliza el mismo mapa y se comprueban las restricciones de orientación antes de aplicarlo en SVT.

Pasaron las pruebas de coherencia con SwiftShader, las capas de validación de sincronización, CTest de actividad y fase y los ensayos de perfiles, que rechazaron 730 casos alterados y 15 histogramas incorrectos. En la auditoría probe334-root30 sobre la RTX 5070 Laptop, los 121.380 árboles de las 238 imágenes inter coincidieron con el cálculo escalar. La salida coincidió por SHA-256 con margin7. El lote más largo duró 24,54 ms. De 7.365 superbloques de referencia, el criterio habría conservado el análisis nativo en 996. De ellos, 349 pertenecen a la capa 1, 366 a la 2 y 281 a la 3.

### Segunda escena 4K

loop334-scene240, una ronda de 240 fotogramas 3840×2160 HDR10 por variante, preset 5, CRF 132, LP 0 y API de fotogramas con arranque y vaciado incluidos. VMAF con mapeo tonal a SDR 1080p y PSNR en 4K.

| Ruta | Tiempo | Mejora frente a CPU | Bytes | Exceso | VMAF | PSNR |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 150,488 s | — | 1.801.234 | — | 96,534 | 53,638 dB |
| root5 | 78,427 s | +91,88 % | 1.983.037 | 10,09 % | 95,513 | 52,816 dB |
| root25 | 75,990 s | +98,04 % | 1.979.542 | 9,90 % | 95,497 | 52,778 dB |
| root27 | 73,331 s | +105,22 % | 1.977.614 | 9,79 % | 95,479 | 52,797 dB |
| root29 | 83,523 s | +80,18 % | 1.949.704 | 8,24 % | 95,518 | 52,818 dB |

root27 sustituyó 28.560 búsquedas de las 33.150 de PD0. Hubo 24.772 hojas horizontales y 161.788 hojas de 32×32 en los árboles de referencia. Registró 6,86 % de actividad global media en la RTX, un pico del 52 % y 528 MiB máximos. Las 6.136 entregas a la cola sumaron 4,54 s de GPU. El tamaño superó el límite del 5 % en 86.319 bytes y se perdieron 1,0557 puntos VMAF. En la capa 5, de 112 imágenes, la pérdida media fue de 1,26 puntos y 81 imágenes perdieron al menos uno.

root29 sustituyó 27.564 búsquedas. Respecto de root27, gastó 10,19 s más, con 27.910 bytes de ahorro y 0,039 puntos VMAF recuperados. Las búsquedas PD0 de CPU pasaron de 3,89 a 9,30 s acumulados entre hilos. El coste acumulado en PD1 subió de 124,51 a 130,52 s. El tamaño todavía supera el límite en 58.409 bytes y la pérdida media de VMAF fue de 1,0167 puntos. La revisión de superbloques completos con CPU no resolvió el problema.

El decodificador AVM confirmó 240 imágenes en cada una de las cinco salidas, sin errores. Se conservaron 10 bits, rango limitado, CICP 9/16/9 y el MDCV de HDR10 esperado.

### Repetibilidad del control rápido

Se verificaron las huellas de CPU y de root5 en loop329, loop331, loop332, loop333 y loop334 sobre scene240. Cada ruta produjo el mismo vídeo en las cinco mediciones. El tiempo acumulado fue de 766,757 s en CPU y 375,826 s en root5, una relación de 2,0402×. Entre rondas se observaron 2,056×, 2,096×, 2,019×, 2,119× y 1,919×. Esta comparación entre versiones de una misma muestra es exploratoria. Falta cumplir simultáneamente velocidad, tamaño y calidad en todas las repeticiones sobre las dos escenas.

La orientación aislada no explica la mayor parte del exceso. El siguiente experimento debería estimar cuánto aportan las referencias intermedias a la calidad de los fotogramas que dependen de ellas. En root27 las capas 1 a 4 sumaron 177.178 bytes adicionales frente a CPU, mientras la última capa perdió más calidad pese a emplear 23.426 bytes más.

## 3.35 · Presupuesto de bits en Vulkan según la estabilidad del movimiento

Se amplió la reducción de los votos de movimiento de 16×16 para contar regiones cuyos cuatro hijos de 8×8 se pueden predecir con poco error y apenas ganan al dividirse. El porcentaje de regiones inestables excluye los mosaicos de 64×64 incompletos. El cálculo conserva la escala previa de confianza. La GPU devuelve una palabra de 32 bits por imagen con ambos porcentajes y cuatro ajustes para las capas de referencia 1–2, 3 y 4 o superior, y las imágenes sin uso como referencia. No hay un envío adicional. La capa base queda sin ajuste. Las restricciones de CRF de una pasada, límites de índice y parámetros externos se mantienen.

La medida de actividad se limita a 7 y suma la mitad del porcentaje inestable redondeada hacia arriba y la parte entera del complemento de la confianza dividido entre 14. budget7 aumenta la cuantización de referencias según ese valor. budget9 aplica mayor reducción de bits en las capas intermedias. budget11 usa dos veces el nivel de confianza anterior en lugar de esa medida. budget8 es una auditoría que calcula ambos porcentajes y mantiene los ajustes de budget1. El banco de rendimiento excluye budget8.

El trazado de actividad registra el número de imagen, la capa temporal, el uso como referencia, la palabra devuelta, el margen hasta el índice máximo y el ajuste aplicado. Se cotejan esos registros con los fotogramas codificados. Para consultar las pérdidas por actividad, usar `benchmarks/av2-layer-loss.ps1 -Directory <directorio> -Mode <modo> -ByMotion`. El grupo −1 carece de estimación inter. La agrupación describe asociaciones y no mide la causalidad de una referencia individual.

### Comprobaciones

SwiftShader y la validación de sincronización comprobaron los cuatro modos en dos órdenes de referencias con 1.440 celdas por caso. Las pruebas de informe detectaron 72 alteraciones. En probe335-budget8 la RTX 5070 Laptop reprodujo por SHA-256 el vídeo de control margin7. Coincidieron los 238 presupuestos y los 121.380 árboles con el cálculo escalar. La máxima duración de un lote fue 23,33 ms. El modo de auditoría cambió 195 índices en 200 imágenes elegibles con un incremento acumulado de 811, igual que budget1.

### Segunda escena 4K

loop335-scene240, 240 imágenes 3840×2160 HDR10 por ruta, una ronda, preset 5, CRF 132, LP 0. Mismo árbol root27 en todos los híbridos. Incluye arranque y vaciado del codificador. Se mide VMAF sobre SDR 1080p tras mapeo tonal y PSNR sobre 4K. Los bytes corresponden al vídeo IVF.

| Ruta | Tiempo | Mejora frente a CPU | Bytes | Exceso | VMAF | Pérdida | PSNR |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 159,056 s | — | 1.801.234 | — | 96,534 | — | 53,638 dB |
| budget1 | 74,483 s | +113,55 % | 1.977.614 | 9,79 % | 95,479 | 1,056 | 52,797 dB |
| budget7 | 73,004 s | +117,87 % | 1.902.188 | 5,60 % | 95,345 | 1,189 | 52,644 dB |
| budget9 | 63,772 s | +149,42 % | 1.861.767 | 3,36 % | 95,220 | 1,315 | 52,544 dB |
| budget11 | 62,408 s | +154,87 % | 1.889.408 | 4,90 % | 95,248 | 1,287 | 52,602 dB |

budget11 se quedó 1.887 bytes por debajo del tope de tamaño. Para alcanzar el objetivo de calidad hay que recuperar más de 0,2869 puntos VMAF. La actividad global media de GPU fue 6,62 %, el pico del 57 % y la memoria máxima registrada de 732 MiB. Los 6.092 envíos sumaron 3,86 s de trabajo medido en GPU. El tiempo acumulado en PD1 bajó de 122,65 s entre trabajadores con budget1 a 97,68 s con budget11. Parte del ahorro procede del cambio de cuantización y de las decisiones posteriores de CPU. Una ronda no prueba repetibilidad.

AVM decodificó los 1.200 fotogramas de las cinco salidas sin errores. Las cinco conservaron los 10 bits, el rango limitado, CICP 9/16/9 y los metadatos MDCV de HDR10.

### Efecto por actividad

Los tres mapas nuevos coincidieron para los mismos 238 números de imagen. Se usaron las mismas agrupaciones en el control. Las cifras son pérdidas medias de VMAF por grupo. Se excluyen las dos imágenes intra.

| Actividad | Imágenes | budget1 | budget7 | budget9 | budget11 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 0 | 129 | 1,419 | 1,354 | 1,482 | 1,589 |
| 1 a 5 | 67 | 0,733 | 0,930 | 1,074 | 1,118 |
| 6 y 7 | 42 | 0,502 | 1,149 | 1,242 | 0,686 |

En el primer grupo, budget7 empleó 15.379 bytes adicionales frente al control y recuperó solo 0,065 puntos. En el último, ahorró 75.491 bytes a costa de 0,647 puntos. Conviene proteger las referencias con impacto en varias imágenes y medir el coste de mejorar sus predictores antes de aplicar más cuantización general. Ninguna variante de esta ronda supera los tres criterios.

## 3.36 · Referencias temporales elegidas en Vulkan

El shader de asignación de bits cuenta los bloques de 16×16 con confianza inter que prefieren cada referencia. Usa el SAD entero de las tablas residentes, con desempate por el primer índice. Devuelve siete contadores de 32 bits en el espacio reservado para el mosaico. Se excluye el uso simultáneo de ambos mapas. La reducción ocurre en el envío de búsqueda ya existente. Son votos de preanálisis, anteriores a la elección definitiva de predicción en SVT.

Después de la espera de análisis de movimiento que ya realiza TPL, SVT cruza esos votos con los números de imagen de las referencias. Para cada imagen de referencia del minigrupo actual suma la fracción del área de las imágenes siguientes que la eligió, redondeada por imagen a unidades de 1/256. Solo se leen predicciones de la ventana TPL disponible, sin consultar imágenes futuras aún pendientes. La demanda queda almacenada en el mapa de la propia imagen. El ajuste respeta los límites de cuantización, los modos de tasa y las restricciones de 3.35.

Los niveles de demanda comienzan al cubrir el equivalente a 0,5, 1,5 y 4 imágenes. budget13 descuenta dos unidades de índice de cuantización por nivel a partir de budget9. budget15 descuenta tres. Ambos reducen a la mitad la bonificación en la capa base. budget17 descuenta tres por nivel más una desde 0,25 imágenes, sin reducir la bonificación de la capa base. budget14 verifica los votos frente a C++ manteniendo las decisiones de budget1. El informe distingue el incremento inicial de la bonificación. La opción `-ByDemand` de `benchmarks/av2-layer-loss.ps1` agrupa por nivel y calcula el ajuste neto.

### Verificación

La prueba de Vulkan con SwiftShader comprobó ambos órdenes de referencias y los límites del mapa. Los ensayos rechazaron 200 presupuestos incoherentes. En probe336-budget14 de la RTX, los 1.666 contadores coincidieron con C++ en 238 imágenes inter, con 6.500.290 votos de bloques. Se comprobaron además 121.380 árboles y los 238 presupuestos. La secuencia de auditoría reprodujo por SHA-256 el control margin7. El lote de GPU más largo duró 20,31 ms. La imagen 32 alcanzó 1.346 unidades de demanda, equivalentes a 5,26 imágenes completas.

### Segunda escena 4K

loop336-scene240, una ronda por ruta, 240 imágenes HDR10 3840×2160, preset 5, CRF 132, LP 0 y API de fotogramas. Incluye arranque y vaciado. Todos los híbridos usaron root27. VMAF tras mapeo tonal a SDR 1080p y PSNR en 4K.

| Ruta | Tiempo | Mejora frente a CPU | Bytes | Exceso | VMAF | Pérdida | PSNR |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 163,817 s | — | 1.801.234 | — | 96,534 | — | 53,638 dB |
| budget9 | 74,781 s | +119,06 % | 1.861.767 | 3,36 % | 95,220 | 1,315 | 52,544 dB |
| budget13 | 76,781 s | +113,36 % | 1.989.590 | 10,46 % | 95,530 | 1,004 | 52,829 dB |
| budget15 | 77,813 s | +110,53 % | 2.057.834 | 14,25 % | 95,707 | 0,828 | 52,955 dB |
| budget17 | 78,414 s | +108,91 % | 2.155.531 | 19,67 % | 95,861 | 0,673 | 53,114 dB |

Las tres políticas coincidieron en la demanda de las 238 imágenes. budget15 recuperó 0,487 puntos frente a budget9 y gastó 196.067 bytes adicionales. De las 112 imágenes sin uso como referencia, la pérdida media bajó de 1,38 a 0,96 puntos sin alterar sus incrementos de cuantización. budget15 registró un uso global medio del dispositivo del 6,91 %, un pico del 40 % y 565 MiB máximos. El tiempo de GPU sumó 4,65 s en 6.275 envíos. AVM decodificó las 1.200 imágenes sin errores. Se conservaron los 10 bits, el rango limitado, CICP 9/16/9 y MDCV.

Al comparar budget15 con budget9, en las 129 imágenes de actividad mínima se recuperaron 0,531 puntos de VMAF por 26.010 bytes adicionales. Para las 29 de actividad máxima, la recuperación fue de 0,357 puntos por 114.434 bytes. Estas cifras incluyen los efectos de las referencias sobre otras imágenes. La prueba siguiente debe limitar el refuerzo según la actividad y la demanda conjuntamente. Ninguna política de esta ronda cumple los tres requisitos a la vez.

## 3.37 · Asignación por actividad y demanda temporal

En las imágenes de actividad de 0 a 2, budget19 protege las referencias como budget15. En el resto conserva los ajustes de budget9. El shader calcula los cuatro incrementos en el mismo envío y el host lee el de la capa 3 para distinguir los dos grupos. Se comprueba la equivalencia con el cálculo a partir de los porcentajes originales.

En el grupo de menor actividad, budget21 y budget23 refuerzan las referencias con demanda de al menos 64/256 de imagen en una y tres unidades adicionales respectivamente, antes de dividir la bonificación de la capa base. Para las imágenes de ese grupo sin uso como referencia, los incrementos quedan en uno y cero. En el grupo de mayor actividad se aumentan en dos unidades los incrementos de las capas 1 y 2 y de las imágenes sin reutilización, con tope de siete. Las demás capas superiores usan siete.

### Pruebas

La prueba con SwiftShader comparó el resultado del shader con C++ en ambos órdenes de referencias. El verificador de presupuestos rechazó 275 casos inválidos. En la RTX, probe337-budget14 comprobó la segunda escena, action240. Se reprodujo la huella de margin7 de loop323-action240. Coincidieron los 1.666 contadores de 238 imágenes inter con 7.334.693 votos de bloques. La auditoría comprobó además 121.380 árboles. El lote más largo duró 38,71 ms. La demanda máxima fue de 1.880/256 imágenes en la referencia 96. Esta es una prueba de corrección independiente de la comparación de velocidad.

### Rendimiento exploratorio

loop337-scene240, 240 imágenes 4K HDR10 de Shang-Chi, una ronda por ruta. CPU SIMD y rutas híbridas con preset 5, CRF 132, LP 0 y la API de fotogramas. Los tiempos de codificación incluyen inicio y vaciado. VMAF se calcula en SDR 1080p con mapeo tonal y PSNR en 4K. Las diferencias de VMAF se expresan como pérdida frente a CPU.

| Ruta | Segundos | Velocidad | Bytes | Exceso | VMAF | Pérdida | PSNR |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 161,274 | 1,000× | 1.801.234 | — | 96,534 | — | 53,638 dB |
| root27 budget9 | 74,548 | 2,163× | 1.861.767 | 3,36 % | 95,220 | 1,315 | 52,544 dB |
| root27 budget19 | 77,564 | 2,079× | 1.924.046 | 6,82 % | 95,371 | 1,163 | 52,649 dB |
| root27 budget21 | 82,196 | 1,962× | 1.907.333 | 5,89 % | 95,343 | 1,191 | 52,595 dB |
| root27 budget23 | 79,310 | 2,033× | 1.939.772 | 7,69 % | 95,462 | 1,073 | 52,670 dB |

Se verificaron las huellas SHA-256 antes de la decodificación. AVM decodificó las 1.200 imágenes sin errores y confirmó 10 bits, rango limitado, CICP 9/16/9 y los mismos datos MDCV en los cinco flujos.

Las tres variantes coincidieron en actividad y demanda para las 238 imágenes inter. budget23 recuperó 0,242 puntos frente a budget9 y añadió 78.005 bytes. Para cumplir el límite de 1.891.295 bytes tendría que ahorrar 48.477 bytes y recuperar más de 0,0726 puntos adicionales. Las 129 imágenes de actividad cero recuperaron en promedio 0,408 puntos a cambio de 60.067 bytes. Las 42 imágenes de actividad 6–7 perdieron otros 0,326 puntos a cambio de ahorrar 27.562 bytes. Los resultados incluyen propagación temporal.

budget23 registró un uso medio del dispositivo del 6,54 %, un pico del 47 % y 565 MiB de VRAM máxima registrada. El perfilador acumuló 5,19 s de trabajo Vulkan en 6.370 envíos. La etapa de decisión de modos estuvo activa 41,13 s, incluidos 15,16 s sin otras etapas medidas simultáneamente. Estas medidas pueden solaparse. La ejecución sigue siendo híbrida. La siguiente prueba debe reducir el coste de las predicciones y particiones que generan más residuo en referencias de movimiento complejo. Aumentar de nuevo su cuantización compromete demasiado la calidad.

Ninguna variante se aprueba para convertir la película. La prueba sostenida exige al menos dos rondas alternadas en dos escenas, identidad de los flujos en cada ruta y el cumplimiento simultáneo de velocidad mínima de 2×, tamaño máximo del 105 % y pérdida inferior a un punto de VMAF.

## 3.38 · Comparación de particiones por SATD en Vulkan

En las capas de referencia intermedias, el grupo de trabajo de 128 hilos evalúa un árbol de 128×128. Cada conjunto de 32 hilos estima el coste de un cuadrado de 64×64, dos filas de 64×32 y cuatro cuadrados de 32×32. Usa las imágenes originales de preanálisis de 8 bits y el vector entero de menor SAD para cada área. Para una fila ensaya los vectores de ambos hijos y conserva el menor coste total. La capa base mantiene la estrategia de root5. En la última capa ya se aplica el predictor de SVT modificado para imágenes desechables.

Se toman dos parches de 4×4 en cada celda de 16×16, en los desplazamientos (2,2) y (10,10). Se suma la magnitud de los coeficientes de Hadamard del residuo dividido por dos con redondeo hacia arriba. La penalización por subdivisión parte del coste del padre C. root31 usa 96 + ⌊C/32⌋, root33 usa 48 + ⌊C/64⌋ y root35 usa 24 + ⌊C/128⌋. Se carga una penalización a las dos filas y tres a los cuatro cuadrados. Las dos últimas variantes consideran también el error con vectores de 16×16 y siete penalizaciones como evidencia favorable a los cuadrados de 32×32. Los empates se resuelven a favor de la forma más grande. Se mantienen las máscaras de salida y el envío de búsqueda existente. Es una estimación previa a las decisiones RD de SVT.

### Corrección

El control en C++ recorre los bloques en orden espacial y usa una matriz explícita para cada transformada. SwiftShader y las capas de validación comprobaron 25 árboles en cada uno de los dos órdenes de referencia para los tres perfiles, incluidos los bordes y la integridad de las otras salidas. Las pruebas de perfiles rechazaron 886 entradas incorrectas. En la RTX, probe338-root36 comprobó los 121.380 árboles de 238 imágenes inter sin discrepancias y reprodujo por SHA-256 el control margin7. El lote más largo duró 19,57 ms. Hubo 475.524 coincidencias de forma con SVT sobre 1.885.440 celdas. La equivalencia entre implementaciones del estimador y la coincidencia con la búsqueda nativa son medidas diferentes.

### Una ronda sobre scene240

240 imágenes 4K HDR10, preset 5, CRF 132, LP 0 y API de fotogramas. Tiempos con inicio y vaciado incluidos. Todas las variantes híbridas usaron budget23 y coincidieron en demanda, actividad y ajustes para las 238 imágenes inter. VMAF en SDR 1080p tras mapeo de tonos, PSNR en 4K.

| Ruta | Segundos | Velocidad | Bytes | Exceso | VMAF | Pérdida | PSNR |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 168,039 | 1,000× | 1.801.234 | — | 96,534 | — | 53,638 dB |
| root27 | 80,196 | 2,095× | 1.939.772 | 7,69 % | 95,462 | 1,073 | 52,670 dB |
| root31 | 77,569 | 2,166× | 1.924.428 | 6,84 % | 95,344 | 1,190 | 52,573 dB |
| root33 | 75,178 | 2,235× | 1.931.234 | 7,22 % | 95,407 | 1,127 | 52,638 dB |
| root35 | 77,478 | 2,169× | 1.952.142 | 8,38 % | 95,442 | 1,093 | 52,673 dB |

El control de CPU y root27 reprodujeron las huellas de 3.37. AVM decodificó los cinco archivos, 1.200 imágenes en total sin errores y con 10 bits, rango limitado, CICP 9/16/9 y MDCV verificado. root33 redujo el número de hojas de 32×32 de 161.788 a 117.064. El tiempo acumulado entre hilos de PD1 bajó de 132,54 a 127,45 s. En la RTX el tiempo de búsqueda previa subió de 1,12 a 1,52 s. Se mantuvieron los 6.370 envíos totales. La actividad global media fue del 7,39 %, con un pico del 49 % y un máximo de 548 MiB. El tiempo total de GPU fue 5,34 s.

Las 129 imágenes de menor actividad de root33 acumularon 101.172 bytes más que CPU en el registro de tasa. Las 42 de actividad más alta ahorraron 50.470 bytes y perdieron 1,573 puntos de media. En root27, SVT con CPU mantuvo TIP en las 129 imágenes de actividad mínima y el híbrido en 17. Es una asociación que conviene medir al cambiar solo el criterio de interpolación temporal. Ninguna variante supera conjuntamente los umbrales de velocidad, tamaño y calidad.

## 3.39 · Reducción de la interpolación temporal en Vulkan

El nuevo shader av2_tip_pack.comp agrupa en una palabra los indicadores de cuatro bloques de 8×8. Cada grupo de 128 hilos combina hasta 512 bloques y devuelve ocho enteros con los costes, contadores y errores. La suma más grande de un grupo está acotada por 512 × 64 × 1.023. La CPU acumula los totales de los grupos con 64 bits y conserva la decisión de activar TIP en la imagen. Se usa una barrera de escritura a lectura dentro del mismo envío de Vulkan. El mapa y los resúmenes ocupan una zona separada de las puntuaciones, los momentos, el refinamiento de vectores y la salida TIP8.

La reducción está activa por defecto en las rutas compatibles con mapas de reconstrucción. Si falta espacio, se necesita la auditoría escalar original o se usan las decisiones espaciales intra, se conserva el recorrido anterior. VKCF_AV2_TIP_PACK=0 permite desactivarla. El modo 2 compara el mapa completo y los totales con C++ antes de publicar. El banco de rendimiento rechaza ese modo de diagnóstico y comprueba la cobertura declarada.

### Corrección

Pasaron los ensayos TIP con SwiftShader y validación de sincronización, incluidas las cuatro políticas activas de reconstrucción. Las pruebas rechazaron 28 perfiles alterados. En la RTX, probe339-tip auditó 200 imágenes con TIP, 25.920.000 bloques de 8×8, 6.480.000 palabras de mapa y 50.800 grupos. No hubo diferencias. El vídeo coincidió por SHA-256 con el control margin7. El lote de GPU más largo duró 30,86 ms.

### Medición de la reducción

En loop339-scene240 las dos salidas que conservaron tip3 reprodujeron las huellas, las sumas de coste y los recuentos de TIP de loop337-scene240. En 199 imágenes de 3840×2160 se pasó de recorrer 412.646.400 bytes de puntuaciones a consultar 27.407.872 bytes de mapas y sumas, un 93,36 % menos para este recorrido. Es el tamaño lógico de las lecturas de CPU. No incluye las copias de momentos, ni representa el tráfico PCIe medido o el ahorro de tiempo total. La función pasó de 3,635 a 3,286 s con budget23 y de 3,354 a 3,164 s con budget9, comparando ejecuciones distintas sin aislar la variación de frecuencia.

### Efecto de conservar más predicciones temporales

Una ronda por ruta de 240 imágenes 4K HDR10, preset 5, CRF 132, LP 0 y API de fotogramas. Se usó root27 en todas las rutas híbridas. Cada par de políticas TIP coincidió en demanda, actividad y ajustes de cuantización. El tiempo incluye arranque y vaciado. Se midió VMAF sobre SDR 1080p con mapeo tonal y PSNR en 4K.

| Ruta | Segundos | Velocidad | Bytes | Exceso | VMAF | Pérdida | PSNR |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 165,890 | 1,000× | 1.801.234 | — | 96,534 | — | 53,638 dB |
| tip3 budget23 | 79,882 | 2,077× | 1.939.772 | 7,69 % | 95,462 | 1,073 | 52,670 dB |
| tip1 budget23 | 80,173 | 2,069× | 1.931.872 | 7,25 % | 95,512 | 1,023 | 52,699 dB |
| tip3 budget9 | 77,902 | 2,129× | 1.861.767 | 3,36 % | 95,220 | 1,315 | 52,544 dB |
| tip1 budget9 | 86,043 | 1,928× | 1.851.189 | 2,77 % | 95,262 | 1,273 | 52,571 dB |

Se verificaron las huellas de los cinco archivos. AVM decodificó las 1.200 imágenes sin errores, con 10 bits, rango limitado, CICP 9/16/9 y MDCV coincidente.

Con budget23, tip1 conservó 122 de 199 oportunidades frente a 74 con tip3. Se recuperaron 0,050 puntos VMAF y se ahorraron 7.900 bytes por 0,291 s adicionales. En las 129 imágenes de menor actividad, el uso de TIP aumentó de 17 a 53, el exceso en el registro de tasa bajó de 98.698 a 90.097 bytes y la pérdida media pasó de 1,075 a 1,008. Con budget9, tip1 conservó 45 oportunidades adicionales y costó 8,142 s más. Son mediciones exploratorias. El dispositivo registró una media global del 6,24 %, un pico del 48 % y 548 MiB máximos en tip1 budget23. El tiempo de GPU de sus 6.368 envíos sumó 5,37 s.

La ruta tip1 budget23 requiere ahorrar al menos 40.577 bytes y recuperar más de 0,02294 puntos de VMAF en esta muestra. El siguiente experimento debe distinguir las referencias que sostienen secuencias estables de las que solo reciben votos aislados. Las 44 imágenes con actividad 1–2 acumularon 78.020 bytes adicionales para una pérdida media de 0,425. En las 42 imágenes de actividad 6–7 se ahorraron 39.267 bytes con pérdida de 1,513. La redistribución debe considerar esa diferencia y el coste de las referencias usadas por ambos grupos.

## 3.40 · Filtro temporal de 10 bits según el contraste local

El shader conserva la búsqueda a medio píxel de luma, el desplazamiento a cuarto de píxel de croma y el límite de cuatro referencias. A partir de la diferencia absoluta entre la predicción y el píxel central, el filtro reduce linealmente el peso hasta anularlo al alcanzar el umbral. El control usa 24 como umbral y 32 como escala de peso. El multiplicador se divide por 32 antes de combinar la predicción con el centro de peso 64. Se usa aritmética entera y una única división para el peso.

| Sufijo | Umbral | Escala |
| --- | ---: | ---: |
| Sin sufijo | 24 | 32 |
| tf1 | 14 | 16 |
| tf2 | 40 | 64 |
| tf3 | 40 − G | 64 − ⌊3G/2⌋ |

G es la suma de las diferencias absolutas izquierda–derecha y arriba–abajo del plano actual, limitada a 32. Los cuatro vecinos se sujetan a los bordes. La medida excluye el píxel central. Las tres variantes reutilizan los envíos y los planos ya residentes.

El banco admite los sufijos -tf1, -tf2 y -tf3 tras un selector de particiones activo de dual-flujo. Se verifica el perfil en los resultados y en la calibración de tasa. VKCF_AV2_TF_PROFILE se configura por sesión y se restaura después de cada trabajo. VKCF_AV2_TF_VERIFY=1 contrasta los resultados del shader con C++ antes de entregarlos a SVT. Ese cálculo adicional queda excluido de la medición de velocidad.

### Comprobaciones

SwiftShader y las capas de validación de sincronización comprobaron todas las muestras y todos los vectores de las imágenes sintéticas de 120×76, con una a cuatro referencias, con y sin croma, filas con relleno y teselas parciales. Los ensayos rechazaron 72 perfiles de medición inconsistentes. La sonda probe340-tf1 en la RTX 5070 Laptop verificó 10.288.782 muestras y vectores de 21 imágenes filtradas, incluyendo los bordes y una selección de teselas interiores. Hubo cero discrepancias y el SHA-256 del vídeo coincidió con el de la ejecución de velocidad. El lote de GPU más largo de la auditoría duró 19,61 ms.

### Resultados de una ronda en scene240

240 imágenes 4K HDR10. CPU SIMD y los perfiles híbridos usaron preset 5, CRF 132, LP 0 y API de fotogramas, con arranque y vaciado incluidos. Los híbridos usaron tip1, budget23 y root27. VMAF tras mapeo tonal a SDR 1080p y PSNR en 4K. Los controles reprodujeron por SHA-256 los archivos de 3.39.

| Ruta | Segundos | Velocidad | Bytes | Exceso | VMAF | Pérdida | PSNR |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 165,563 | 1,000× | 1.801.234 | — | 96,534 | — | 53,638 dB |
| Control híbrido | 80,875 | 2,047× | 1.931.872 | 7,25 % | 95,512 | 1,023 | 52,699 dB |
| tf1 | 79,916 | 2,072× | 1.936.419 | 7,51 % | 95,584 | 0,951 | 52,732 dB |
| tf2 | 81,780 | 2,024× | 1.947.545 | 8,12 % | 95,364 | 1,170 | 52,592 dB |
| tf3 | 73,555 | 2,251× | 1.944.386 | 7,95 % | 95,462 | 1,072 | 52,632 dB |

Después de verificar los hashes, AVM decodificó 1.200 imágenes sin errores y confirmó los 10 bits, el rango limitado, CICP 9/16/9 y los metadatos MDCV esperados en los cinco archivos.

En tf1 se recuperaron 0,072 puntos VMAF por 4.547 bytes adicionales respecto al control híbrido. Para las 129 imágenes de actividad cero, la pérdida media bajó de 1,008 a 0,922. El dispositivo registró una media global del 8,23 %, pico del 63 % y 870 MiB máximos. No se puede atribuir toda la ocupación al proceso. El tiempo de GPU sumó 4,83 s en 6.321 envíos. El filtro temporal consumió 265 ms de GPU. Al cambiar el filtrado también cambió la selección posterior de referencias. Hubo 65 en el control, 63 con tf1 y 67 con tf2 y tf3.

La velocidad y la calidad de tf1 superaron los umbrales exploratorios. Para que pase el tamaño hay que recortar 45.124 bytes sin perder otros 0,049 puntos VMAF. Las 44 imágenes con actividad 1–2 acumularon 77.525 bytes más que CPU con pérdida media de 0,359. Son el primer grupo en el que conviene reducir el refuerzo de calidad. El tiempo de tf3 se debe repetir antes de extraer conclusiones. En esta ronda se hizo un push de Git durante la ejecución y varió la carga global del dispositivo.

## 3.41 · Redistribución del presupuesto por actividad

Se mantienen los valores por defecto. Con tip1 y root27 se añaden tres modos de prueba derivados de budget23. El shader calcula la actividad con la confianza de predicción y la proporción de celdas inestables. El consumidor aplica los votos de reutilización acumulados para cada referencia.

- Actividad 0. En la capa temporal 3 se incrementa el índice de cuantización en 3 con budget25 y en 4 con budget27 y budget29. Se conserva el refuerzo de las referencias.
- Actividad 1–2. Para las imágenes sin uso posterior como referencia, el incremento es 2. El refuerzo de las referencias pasa a dos veces el rango de demanda con budget25 y una vez con budget27 y budget29. Se conserva la reducción a la mitad en la capa base.
- Actividad 3–7. Budget29 reduce en dos unidades el incremento para las imágenes sin uso posterior como referencia, con la intención de recuperar detalle en movimiento.

El perfil temporal tf4 usa umbral 10 y escala 8. Los verificadores de C++, las pruebas del shader y la revisión de resultados en PowerShell incluyen los nuevos modos. Se rechazaron 350 casos alterados de presupuesto y 96 de filtro.

### Diagnóstico en tiphd96

Una ronda de 96 imágenes HDR10 a 1920×1088 por perfil. Preset 5, CRF 132, LP 0 y API de fotogramas. Las velocidades incluyen arranque y vaciado. Esta prueba corta permite descartar perfiles y no acredita rendimiento sostenido en 4K.

| Ruta | Segundos | Velocidad | Bytes | Diferencia | VMAF | Pérdida |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU SIMD | 21,762 | 1,000× | 483.162 | — | 90,204 | — |
| budget23 tf1 | 12,264 | 1,775× | 484.936 | +0,37 % | 86,527 | 3,676 |
| budget25 tf1 | 11,860 | 1,835× | 476.996 | −1,28 % | 86,235 | 3,968 |
| budget27 tf1 | 12,226 | 1,780× | 474.140 | −1,87 % | 86,158 | 4,045 |
| budget29 tf1 | 10,734 | 2,027× | 478.602 | −0,94 % | 86,349 | 3,855 |
| budget29 tf4 | 11,644 | 1,869× | 479.868 | −0,68 % | 86,414 | 3,789 |

Con tf1, pasar de budget23 a budget27 ahorró 10.640 bytes en las 25 imágenes de actividad 1–2. En ese grupo la pérdida media aumentó de 2,503 a 3,469 puntos VMAF. Al pasar de budget27 a budget29 se recuperaron 0,326 puntos en las 31 imágenes de actividad 6–7 por 1.960 bytes. Ninguna variante alcanzó el objetivo de calidad en este fragmento.

AVM verificó las 576 imágenes con 10 bits, rango limitado, CICP 9/16/9 y MDCV conservado. La sonda independiente de budget29 tf4 en la RTX 5070 Laptop completó 1.510 envíos, con un máximo de 3,57 ms de GPU por lote. Las 95 comprobaciones del mapa de presupuesto y 2.322.000 comprobaciones del filtro temporal coincidieron con C++. El archivo de la sonda reprodujo el SHA-256 de la medición sin verificación en vivo, 4D07780108698D28382B5A7F7E7848DF6401C89E89AEF8016403722E4A1BE8B7.

El intento inicial de scene240 se detuvo antes de codificar. Después de 155 s había 7.221 MiB de RAM libre frente a los 9.300 MiB requeridos por el banco. Queda pendiente la validación 4K.
