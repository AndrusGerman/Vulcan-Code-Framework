# VulkanVVC Studio 30.0.0-rc1 · Windows x64

**RD 30 · Doble cola** es experimental y se usa con un solo segmento. El perfil conserva las protecciones UHD y la política de calidad de RD29. Añade una segunda cola para preanalizar fotogramas cuando hay memoria y trabajo pendiente, una caché de distorsión por CTU y selección rotativa de tareas listas. CPU sigue siendo la opción inicial de Studio. Para continuar con la versión anterior, seleccionar RD 29 · Compacto.

```powershell
./vulkanvvc.exe entrada.mkv salida.mkv --modo vulkan --rd30 --flujo --segundos 60 --preset faster --qp 30 --hilos 8 --sin-perfil
./vulkanvvc.exe entrada.mkv perfil.mkv --modo vulkan --rd30 --flujo --segundos 8 --medir30 --sin-perfil
./banco30.ps1 -Entrada entrada.mkv -Directorio resultados-nuevos -Segundos 60 -Calidad
./diagnostico30.ps1 -Directorio controles-nuevos
```

El banco compara CPU, RD29 y RD30. Si las pistas difieren, el banco muestra un aviso y requiere -Calidad para medirlas por separado. -ExigirIdentidad hace fallar la prueba ante cualquier diferencia, incluso si se midió la calidad. Para perfilar las dependencias usa -MedirCTU en una ejecución aparte. Para una prueba de auditoría corta añade -Auditar. El diagnóstico requiere la capa de validación de Khronos y PowerShell 7. Consulta RD-3000.md para conocer las mediciones y límites. Los ejecutables están en bin en el repositorio y en la raíz del ZIP.

## Perfil de v29

**RD 29 · Compacto** reutiliza la predicción de VVenC al reconstruir bloques sin residuo. El mapa trae costes e identificadores de modo y, en HD, las decisiones del árbol. Los originales y referencias de los mapas usan 10 bits empaquetados en anchos múltiplos de 48. En 4K el motor admite hasta cuatro bandas por espera si hay semáforos de línea temporal. Conserva un segmento, selecciona un destino nuevo y elige RD 29 en Studio. CPU sigue siendo la opción inicial. RD 27 mantiene su protección UHD.

```powershell
./vulkanvvc.exe entrada.mkv salida.mkv --modo vulkan --rd29 --flujo --segundos 60 --preset faster --qp 30 --hilos 8 --sin-perfil
./banco29.ps1 -Entrada entrada.mkv -Directorio resultados-nuevos -Segundos 60 -Calidad
./diagnostico29.ps1 -Directorio controles-nuevos
```

El banco de v29 compara CPU SIMD, RD28 y RD29 y exige la misma pista de vídeo entre los dos perfiles Vulkan. Los cambios de esta versión se describen en RD-2900.md. La auditoría opcional usa --auditar29. Se conserva --diagnostico28 core, sync, gpu o trace para los perfiles compartidos.

## Perfil anterior

**RD 28 · Compartido** es experimental. Usa un único dispositivo para el cálculo Vulkan del codificador. Las reconstrucciones UHD se ejecutan en la cola del preanálisis, exclusivamente después de un análisis de originales y mientras siga llegando vídeo. VVenC usa su implementación local cuando falta el resultado. El límite de cuatro tareas pendientes evita acumular referencias prestadas. La interfaz conserva CPU optimizada como opción inicial. En RD28 elige un único segmento. La decodificación por hardware es independiente del dispositivo de cálculo.

La ruta protegida de RD27 sigue disponible. Un prototipo de RD28 perdió el dispositivo al procesar el final del vídeo antes de introducir el límite anterior. Lee RD-2800.md para conocer las condiciones de la prueba y las limitaciones de estabilidad.

```powershell
./vulkanvvc.exe entrada.mkv prueba.mkv --modo vulkan --rd28 --flujo --segundos 60 --preset faster --qp 30 --hilos 8 --sin-perfil
./banco28.ps1 -Entrada entrada.mkv -Directorio banco-nuevo -Segundos 60 -Calidad
./diagnostico28.ps1 -Directorio validacion-nueva
```

El diagnóstico requiere PowerShell 7 y VK_LAYER_KHRONOS_validation del SDK Vulkan. Ejecuta por separado core, sync y gpu con un patrón FFV1 de 96 cuadros. Guarda registros y comprueba la identidad de las pistas. Para añadir la captura NVTX, pasa `-Nsight` con la ruta a nsys.exe. La capa de NVIDIA para trazar Vulkan no es necesaria en esta modalidad. Para compilar los marcadores opcionales define VVC_NVTX_INCLUDE con la carpeta que contiene nvtx3/nvToolsExt.h antes de configurar CMake. El paquete ya los incluye.

## Perfiles de v27

**RD 27 · Adaptativo** es experimental. Compara desplazamientos enteros, de medio píxel y de cuarto de píxel. Los bloques complejos conservan más ensayos de VVenC. Se prueban árboles de 32×32 hasta 8×8 sobre referencias reales. **RD 27 · Rápido 4K** cambia la partición mínima y el número de candidatos de fusión en UHD con el preset faster. A 1080p y con los valores predeterminados ambos perfiles aplican los mismos ajustes. **RD 27 · Auditoría** comprueba el cálculo en CPU y reduce mucho la velocidad.

Dos ensayos en 4K provocaron un reinicio del controlador NVIDIA al terminar. La edición distribuida desactiva los mapas auxiliares sobre referencias reconstruidas a partir de 6.000.000 píxeles en las rutas RD22 y posteriores. En UHD siguen activos el preanálisis Vulkan de posiciones enteras y fraccionarias, los costes aproximados y MCTF. La CPU conserva las decisiones que dependían de los mapas. Para trabajos largos sin exposición a este fallo de Vulkan elige CPU optimizada. Consulta RD-2700.md.

```powershell
./vulkanvvc.exe entrada.mkv prueba.mkv --modo vulkan --rd27 --flujo --inicio 0 --segundos 60 --preset faster --qp 30 --hilos 8 --sin-perfil
./banco27.ps1 -Entrada entrada.mkv -Directorio banco-nuevo -Inicio 0 -Segundos 60 -Calidad -Auditar
```

El banco requiere PowerShell 7. Compara CPU SIMD, RD26 y RD27 en el mismo fragmento. Con `-Nivel3` se añade el ensayo que desactiva DMVR en HD. Con `-Rapido` se añade la variante de UHD. `-Rondas 2` invierte el orden de la segunda pasada. El script recuperacion27.ps1 comprueba que el motor auxiliar esté desactivado en UHD y que dos conversiones limpias generen la misma pista.

## Perfiles de v26

**RD 26 · Equilibrado** evalúa movimiento entero y de medio píxel en Vulkan para decidir qué pruebas de VVenC puede ahorrar. **RD 26 · Entero (prueba)** permite omitir la búsqueda fraccionaria cuando se confirma el vector y cambia las particiones mínimas. **RD 26 · Rápido** tolera mayor pérdida de detalle. **RD 26 · Auditoría** comprueba el cálculo con una referencia escalar y puede ser mucho más lento.

La CPU sigue a cargo de la decisión final del codificador. El análisis se realiza por parejas de cuadros originales sobre la luma. Las opciones RD cambian la compresión. Si necesitas conservar la salida del control, elige CPU optimizada. Para comparar perfiles consulta RD-2600.md.

```powershell
./vulkanvvc.exe entrada.mkv muestra.mkv --modo vulkan --rd26 --flujo --segundos 60 --preset faster --hilos 8 --qp 30 --sin-perfil
./vulkanvvc.exe entrada.mkv entero.mkv --modo vulkan --rd26 --politica26 4 --flujo --segundos 60 --preset faster --hilos 8 --qp 30 --sin-perfil
./banco26.ps1 -Entrada entrada.mkv -Directorio prueba26 -Inicio 0 -Segundos 60 -Rondas 2 -Entero -Auditar -Calidad
```

El banco necesita PowerShell 7 y una carpeta nueva. Incluye CPU, RD25 y RD26 equilibrado. `-Conservador` usa el nivel 1 con fuerza 1. `-Entero` añade la política 4 y `-Rapido` añade la política 3. La política 1 deja activado el análisis nuevo sin los recortes adicionales. La auditoría del banco usa el primer segundo. Para un vídeo completo en Studio selecciona un segmento y duración completa.

## Versión 25

Para conservar la salida del codificador de referencia, selecciona **CPU optimizada** o prueba **MCTF 25 · Cola**. Este último mantiene hasta tres búsquedas pendientes en la GPU. **MCTF 25 · Auditoría** repite el cálculo en CPU para comprobar los vectores, las métricas y los píxeles. La auditoría añade trabajo.

**RD 25 · Experimental** combina el filtro con las decisiones rápidas de RD22 en nivel 2 y fuerza 2. Puede perder detalle. Conviene empezar por un tramo y revisar el resultado. En UHD, si se pierde el dispositivo de mapas RD y falla su recuperación, el conversor descarta el vídeo parcial y repite la conversión en CPU desde el principio. Comprueba el campo `fallback25` del JSON. Las auditorías y el banco rechazan esa sustitución. El filtro temporal y ciertos cálculos de coste usan Vulkan. VVenC sigue codificando en CPU. Para una conversión completa usa un segmento y selecciona la duración completa.

```powershell
./vulkanvvc.exe entrada.mkv prueba.mkv --modo comparar --mctf25 --flujo --segundos 60 --preset faster --hilos 8 --qp 30
./vulkanvvc.exe entrada.mkv rd.mkv --modo vulkan --rd25 --flujo --segundos 60 --preset faster --hilos 8 --qp 30
./banco25.ps1 -Entrada entrada.mkv -Directorio control25 -Inicio 0 -Segundos 60 -Rondas 2 -Control24 -RD25 -Auditar -Calidad
```

El banco necesita PowerShell 7 y una carpeta de destino nueva. Alterna el orden entre rondas, compara hashes por familia y mide VMAF, PSNR y SSIM con FFmpeg al solicitar `-Calidad`. La opción experimental `--compactar25` en la línea de comandos de RD25 empaqueta originales y referencias en anchos múltiplos de 48. Consulta COLA-2500.md para las medidas y límites de esta versión.

## Histórico de la versión 24

**MCTF 24 · Anticipado** calcula por adelantado movimiento y mezcla en la RTX. VVenC valida las referencias antes de reutilizar el resultado. Para verificar vectores, métricas y muestras selecciona **MCTF 24 · Auditoría**. En la parte inferior también encontrarás **RD22 N2 + 24 · 1080p**. Este perfil experimental cambia decisiones de compresión y puede perder calidad.

**En la versión 24 se recomendó MCTF 24 · Anticipado para 4K.** En la prueba de Shang-Chi se registró ErrorDeviceLost en la reconstrucción RD22 incluso al desactivar el filtro Vulkan. La versión 24 conserva los perfiles antiguos y omite el acceso combinado N3 en Studio. Consulta SINCRONIA-2400.md.

```powershell
./vulkanvvc.exe entrada.mkv salida.mkv --modo vulkan --mctf24 --flujo --segundos 0 --preset faster --hilos 8 --qp 30
./banco24.ps1 -Entrada entrada.mkv -Directorio control24 -Inicio 0 -Segundos 4 -Rondas 2 -Nivel 2 -RD22 -Auditar
```

El banco requiere PowerShell 7. Elige un directorio nuevo y un intervalo de vídeo disponible. En 4K omite -RD22 y -Nivel. Se recomienda usar los dos controles de esta compilación, que comparten la cola Vulkan con RD22. El parámetro opcional -Control23 permite pasar la ruta al ejecutable original de la v23, con sus DLL al lado. El perfil combinado de esa compilación anterior registró un fallo ErrorDeviceLost en 4K. El banco guarda cada pasada con su SHA-256 y separa los controles de calidad original y RD22.

**MCTF 23 · Vulkan** y **MCTF 23 · Auditoría** siguen disponibles. La opción predeterminada sigue siendo CPU. Para comparar, usa el mismo preset, QP, número de hilos y decodificador en ambas pasadas. El filtro temporal conserva la selección de fotogramas de VVenC. En algunas escenas el codificador puede omitirlo. La auditoría ejecuta las dos rutas y comprueba vectores, métricas y muestras, así que tarda más.

```powershell
./vulkanvvc.exe entrada.mkv salida.mkv --modo vulkan --mctf23 --preset faster --hilos 8 --qp 30
./banco23.ps1 -Entrada entrada.mkv -Directorio control23 -Inicio 0 -Segundos 6 -Rondas 2 -Auditar
```

El banco requiere PowerShell 7 y un directorio de salida nuevo. Para convertir una película completa añade `--segundos 0` al comando del conversor. Consulta MCTF-2300.md para los requisitos, los límites del perfil y los resultados medidos.

**RD 22** ofrece cuatro perfiles experimentales. Para reproducir las mediciones elige N2 intensivo en 1080p y N3 normal en 4K. En ambos casos usa decodificación CPU, ocho hilos, preset faster y QP 30. El perfil inicial de la aplicación sigue siendo CPU. Se mantienen los perfiles anteriores.

La opción --rd22 activa los mapas compactos en Vulkan Compute. --auditar22 comprueba ganadores y reconstrucciones con CPU. Los niveles de fuerza 2 y 3 limitan a tres los candidatos de fusión regular del preset faster sin GEO. Con --fuerza20 1 se conserva el límite del preset. --fijo20 amplía las pruebas a todas las imágenes elegibles y puede cambiar tanto el tiempo como el vídeo. En la cola se admite el motor rd22 y los mismos campos que rd21.

```powershell
./banco22.ps1 -Entrada clip.mkv -Directorio control22 -Nivel 3 -Fuerza 2 -Segundos 5 -Hilos 8 -Auditar -Calidad -FFmpegCPU
```

Usa PowerShell 7 y una carpeta nueva. El banco compara RD 18, RD 21 y RD 22. Incluye RD 19 con -Comparar19. El CSV distingue entre modos ganadores, coincidencias, píxeles reconstruidos y verificaciones. Consulta RD-2200.md para interpretar las mediciones y los límites de la ruta híbrida.

**RD 21** es experimental. Los cuatro perfiles al final de la lista activan los mapas completos y la reutilización de costes inter. Prueba N2 para 1080p y N3 para UHD. Intensivo usa fuerza 3 y puede sacrificar calidad. CPU sigue siendo la opción inicial. El motor usa Vulkan Compute, sin NVENC.

En modo consola se activa con --rd21 o --auditar21. Se conservan los controles --fuerza20 y --fijo20. La opción fija procesa todas las imágenes elegibles, aumenta el tráfico y puede cambiar el vídeo. En --cola15 usa el motor rd21 y los mismos campos que rd20. Los resultados se guardan en rd19, rd20 y rd21 dentro del JSON. Consulta RD-2100.md para las limitaciones y la comparación con FFmpeg.

```powershell
./banco21.ps1 -Entrada clip.mkv -Directorio prueba21 -Nivel 3 -Fuerza 2 -Segundos 10 -Auditar -Calidad -FFmpegCPU
```

Usa una carpeta nueva. El banco verifica la equivalencia del vídeo con y sin auditoría y mide las coincidencias en GPU por separado de las reutilizaciones del segundo pase. El banco no cambia la configuración de Windows ni del controlador gráfico.

**RD 20** añade al final de la lista los perfiles N2 para 1080p y N3 para 4K, cada uno con variante intensiva. Son experimentales y pueden cambiar el vídeo. El nivel normal usa fuerza 2 y el intensivo fuerza 3. La opción inicial sigue siendo CPU. Consulta RD-2000.md y RD20.html.

El banco compara RD 18 y RD 20. Con -Comparar19 incluye la ruta exacta anterior. Con -Auditar comprueba los costes contra C++ y el hash del vídeo frente al perfil normal de la misma fuerza. Requiere PowerShell 7 y una carpeta nueva.

```powershell
./banco20.ps1 -Entrada clip.mkv -Directorio resultados20 -Nivel 2 -Fuerza 2 -Segundos 10 -Auditar -Comparar19 -Calidad -FFmpegCPU
```

En --cola15 usa motor rd20 y los campos nivel, fuerza, fijo y auditar. Los valores de fuerza van de 1 a 3. El modo fijo procesa la franja en todas las imágenes elegibles y permite que las pruebas adicionales influyan en el vídeo. Con -FFmpegCPU y -Calidad, el banco calcula la ganancia de FPS, el cambio de tamaño y la pérdida VMAF frente al control directo de libvvenc.

**RD 19** incluye cuatro perfiles experimentales. RD 19 N2 (1080p) y N3 (4K) conservan las decisiones de RD 18 y aprovechan las referencias reconstruidas para calcular costes de bloques inter. Las variantes rápidas pueden omitir la prueba de residuo en bloques de bajo error y cambiar el vídeo. Consulta RD-1900.md y RD19.html para ver las medidas y los límites.

En PowerShell 7 el siguiente banco contrasta la salida de RD 19 con RD 18 mediante SHA-256 y verifica las distorsiones con CPU. Usa una carpeta nueva para cada prueba.

```powershell
./banco19.ps1 -Entrada clip.mkv -Directorio resultados19 -Nivel 2 -Segundos 5 -Auditar -Rapido -Calidad
```

**RD 18** ofrece dos perfiles experimentales. Usa N2 en 1080p o N3 en 4K para reproducir el banco. El preanálisis calcula en Vulkan la tasa estimada y el error reconstruido de cuatro opciones de luminancia. VVenC conserva la selección final y CABAC. El resultado puede cambiar respecto a Lotes. Consulta RD-1800.md y RD18.html. El script banco18.ps1 mide ambos perfiles y permite comprobar las puntuaciones con C++.

Para comparar con la CPU de FFmpeg usa PowerShell 7 y un directorio de resultados nuevo. El control directo usa libvvenc con el mismo número de fotogramas. Compara la columna fps_total, que incluye el arranque.

```powershell
./banco18.ps1 -Entrada clip.mkv -Directorio resultados -Nivel 2 -Segundos 60 -FFmpegCPU -Calidad
```

**Lotes 17.3** ofrece dos opciones. Prueba N2 en 1080p y N3 en 4K. El motor adelanta el refinamiento de una referencia MCTF, agrupa los bloques de DMVR y conserva las decisiones de los perfiles Balance. La auditoría de transformadas se ejecuta en segundo plano. Las transformadas de la conversión normal conservan las dependencias de VVenC. Consulta LOTES-173.md y Lotes173.html. El script banco173.ps1 permite medir con y sin agrupación.

**Rendimiento 17.2** añade refinamiento fraccionario DMVR, ventanas compartidas en MCTF y reutilización de matrices en Vulkan. Balance mantiene una cuota pequeña para estas operaciones y trabaja también en CPU. Consulta RENDIMIENTO-172.md y Rendimiento172.html. Usa validar172.ps1 para contrastar el flujo al aumentar la cuota de GPU.

**Rendimiento 17.1** separa el tiempo de arranque del rendimiento de la conversión, reduce los recorridos de la cola de CTU y compacta los mapas en Vulkan. Consulta RENDIMIENTO-171.md y Rendimiento171.html. Para comparar dos compilaciones con el mismo vídeo usa comparar171.ps1.

**Balance 17** ofrece los niveles experimentales N2 y N3 al final de la lista. Usa dos referencias temporales, SATD y una estimación del coste de codificar la luminancia en Vulkan. Cambia las decisiones de VVenC y puede alterar la calidad. Para comparar cada fotograma con CPU regional usa balance17.ps1 en PowerShell 7. Consulta BALANCE-1700.md para los resultados y las limitaciones.

**Pool 16 · Exacto** permite reanudar CTU entre hilos y reducir los candidatos TZ en Vulkan. **Auditar Pool 16** contrasta los costes con SIMD. **Rápido 16** y **Sprint 16** alteran la búsqueda y pueden aumentar el tamaño del vídeo o reducir su calidad. Consulta POOL-1600.md y pool16-banco.ps1 para reproducir las pruebas.

**Híbrido 15** activa la delegación por latencia. **Comparar híbrido 15** verifica el resultado contra SIMD. Para procesar una lista de conversiones sin cerrar el dispositivo entre trabajos utiliza --cola15. Consulta SINCRONIA-1500.md y sincronia15.ps1 para medir también CPU regional.

**Autónomo · Auto** revisa la VRAM durante la conversión y decide cuántas cuadrículas TZ completas enviar. **Autónomo · 16** y **Autónomo · 32** solicitan una reserva inicial mayor. **Comparar autónomo** contrasta el resultado con CPU SIMD. Consulta AUTONOMO-1400.md y autonomo.ps1 para contrastar también con CPU regional.

**Multi auto** selecciona la capacidad al crear el motor. Elige **Comparar multi auto** para contrastar con CPU SIMD o usa **Multi 4**, **Multi 6** y **Multi 8** para fijar un máximo. Consulta MULTI-1300.md y cache13.ps1 para medir el uso de memoria, la calidad y el tiempo de cada perfil.

**Comparar persistente** y **Vulkan persistente** activan el preanálisis asíncrono por imagen. Consulta PERSISTENTE-1200.md y usa persistente.ps1 para reproducir las comparaciones.

**Comparar cotas** y **Vulkan cotas** activan el descarte experimental por sumas de cuadrantes. Consulta COTAS-1100.md para repetir las pruebas con cotas.ps1. CPU regional sigue siendo la opción más rápida en las películas medidas.

**Investigación regional**. Usa investigar.ps1 para medir el arranque y comparar cinco estrategias de búsqueda. La opción --reusar-vk conserva el motor entre rondas regionales del mismo proceso. Consulta INVESTIGACION-101.md para interpretar las pruebas.

**Comparar regional** enfrenta CPU SIMD y predicción regional Vulkan con un segmento y QP fijo. Elige **CPU regional** para convertir con el nuevo buscador en CPU o **Vulkan regional** para sumar predicciones de la GPU. Usa regional.ps1 para medir los tres motores. Consulta REGIONAL-1000.md y Regional1000.html para ver las medidas y los límites del motor.

**Comparar adaptativo** mide CPU SIMD y Vulkan con límites ajustados por latencia. Usa un segmento. Consulta ADAPTATIVO-900.md y el informe interactivo Adaptativo900.html para ver mediciones, controles por etapa y límites de la prueba.

**Comparar continuo (16)** prueba la misma escena con CPU SIMD y el motor cooperativo. Usa un segmento y un destino nuevo. El archivo CONTINUO-800.md explica la cuota por fotograma, las medidas y los límites de esta versión. Abre Continuo800.html para comparar resultados.

**Comparar lotes** activa el reparto de TZ y DMVR entre CPU y GPU y la reanudación de SAO por CTU. Consulta LOTES-720.md para ver las mediciones y los comandos. CPU optimizada sigue siendo la opción recomendada para conversiones largas.

**Comparar directo (512)** compara CPU SIMD y Vulkan con un máximo de 512 trabajos de cada tipo en la conversión. El motor usa la GPU para calcular el ganador de cuadrículas TZ, el ganador entero de DMVR y las cinco estadísticas SAO por bloque y componente. Para las llamadas restantes usa SIMD. La comparación exige igualdad del flujo elemental VVC. Esta opción sirve para probar equivalencia y medir el coste de los envíos.

```powershell
.\vulkanvvc.exe .\entrada.mkv .\prueba.mkv --modo comparar --directo 512 --auditar-directo --inicio 120 --segundos 1 --qp 30 --hilos 8 --sin-perfil
.\vulkanvvc.exe .\entrada.mkv .\medida.mkv --modo comparar --directo 512 --inicio 120 --segundos 1 --qp 30 --hilos 8 --sin-perfil
.\directo.ps1 -Informes .\prueba.json,.\medida.json -Destino .\informe
```

Con --directo 0 se elimina el cupo para operaciones compatibles. Empieza con un corte breve porque la sincronización puede aumentar mucho el tiempo. --modo vulkan evita la pasada CPU de referencia. --auditar-directo recalcula los resultados en CPU para detectar discrepancias. El ZIP incluye Directo710.html y DIRECTO-710.md.

## Modos anteriores

**Plan7 (experimental)** genera recomendaciones por región con un shader Vulkan. Puede cambiar el vídeo entre ejecuciones. CPU optimizada sigue seleccionada inicialmente. El modo Escenas conserva la política previa. Plan7 usa QP fijo, procesamiento en flujo, hasta dos referencias y un segmento.

```powershell
.\vulkanvvc.exe .\entrada.mkv .\salida.mkv --modo vulkan --plan7 --qp 30 --hilos 8 --inicio 120 --segundos 60 --energia --sin-perfil
.\banco-sostenido.ps1 -Video .\entrada.mkv -Desde 120 -Destino .\comparacion -Plan7
```

La segunda orden ejecuta ambas rutas y comprueba calidad frente a la fuente. Para depurar el coste del desplazamiento usa --auditar-campo en una conversión breve con Plan7. La auditoría añade trabajo y conserva la semilla de la búsqueda original. Consulta RENDIMIENTO-700.md y Plan7.html en el paquete.

## Herramientas de la serie 5.29

**Banco de 60 segundos.** Desde PowerShell en la carpeta de Studio, usa un destino nuevo con las películas en el orden deseado.

```powershell
.\banco-sostenido.ps1 -Video .\primera.mkv,.\segunda.mkv -Desde 1920,1800 -Destino .\minutos
```

Abre minutos\sostenido.html. El banco codifica con SIMD y Escenas, alterna el orden por archivo y evalúa ambos vídeos. Guarda los dos y registra cuál pasa los límites. Por defecto acepta hasta 0,5 puntos VMAF de pérdida media y hasta 1,5 puntos en cada ventana de 24 imágenes. Ajusta -Limite y -LimiteVentana según la tolerancia deseada. Para repetir solo la medición, reutiliza exactamente las mismas fuentes, orden, inicios y destino con -SoloMedir. El control VMAF necesita la salida de referencia y solo se aplica en este banco. La interfaz gráfica usa protección por coste y textura, sin calcular VMAF en vivo.

Consulta RENDIMIENTO-529.md para los resultados y Sostenido529.html para los gráficos del ZIP. Los informes 517 y 523 corresponden a versiones anteriores.

Abre **VulkanVVC-Studio.exe** junto a vulkanvvc.exe y sus DLL. En la carpeta del proyecto puedes usar **Abrir Studio.cmd**. La interfaz y el motor están escritos en C++17.

**Escenas (con pérdida)** activa --escenas --energia. Puede acelerar VVenC omitiendo pruebas y cambiar el resultado entre ejecuciones. Para reproducir el flujo SIMD usa CPU optimizada. El modo Comparar campo exacto permite auditar las referencias sin aplicar los recortes de Escenas.

Para comparar varios cortes abre PowerShell en la carpeta de Studio. Usa un destino nuevo y los mismos archivos en el mismo orden al medir la calidad.

```powershell
$videos = @('.\primera.mkv','.\segunda.mkv')
.\banco-escenas.ps1 -Video $videos -Inicio 120,360 -Destino .\serie -Segundos 15
.\calidad-escenas.ps1 -Video $videos -Destino .\serie
```

Abre serie\escenas523.html. El ZIP incluye un ejemplo de cuatro cortes y perfil523.json para el visor de vectores. Consulta RENDIMIENTO-523.md para conocer los límites de la medición.

**Banco automático de calidad.** Abre PowerShell en la carpeta de Studio y ejecuta el comando siguiente. El destino debe ser una carpeta nueva. Los resultados incluyen los vídeos, JSON, CSV y un informe HTML interactivo. Se usa el modelo VMAF 4K sobre valores de señal. En HDR hay que interpretar la puntuación con cautela.

```powershell
.\banco-calidad.ps1 -Video .\entrada.mkv -Destino .\prueba517 -Inicio 1920 -Segundos 15 -Hilos 8 -QP 30 -Rondas 2
```

**Comparar campo exacto** contrasta CPU SIMD con el motor de movimiento por fotograma. Hace dos rondas en orden inverso y verifica la igualdad del vídeo. **Campo Turbo (con pérdida)** usa los mapas para limitar búsquedas y descartar algunas particiones. Es experimental y el resultado puede variar entre pasadas. Empieza por una muestra.

Para inspeccionar los vectores, abre Campo517.html del ZIP o campo.html del repositorio. Selecciona un informe JSON creado con --auditar-campo. El ZIP incluye un ejemplo 4K. Consulta RENDIMIENTO-517.md para repetir las pruebas.

**Comparar inter denso** mide el planificador 5.9.2 frente a CPU SIMD. Usa los mismos ajustes de muestra que el comparador inter. Las pasadas alternan CPU, híbrido, híbrido y CPU. Los informes JSON registran los barridos anticipados, candidatos y lotes. El modo denso usa 20 barridos por imagen, un mínimo de 1.024 posiciones e intenta ejecutar siete octavos de las filas en GPU.

**Comparar inter SIMD / GPU** ejecuta CPU, híbrido, híbrido y CPU. Para repetir la medición elige decodificación CPU, 15 segundos, inicio 1920, preset faster, QP 30 y ocho hilos. La duración indicada corresponde a cada pasada. El modo **Original / SIMD / GPU** conserva el comparador anterior de MCTF.

**Inter VRAM experimental** almacena hasta cuatro planos completos de luminancia por cola y crea un segundo nivel de resolución en GPU. Puede aumentar mucho las transferencias cuando las referencias cambian a menudo. Usa el modo CPU optimizada para conversiones habituales.

1. Arrastra un vídeo a la ventana o pulsa **Elegir vídeo**. Studio propone un MKV nuevo en la misma carpeta.
2. Prueba primero **Muestra de 4 s**. Para saltar al minuto 32 escribe 1920 como inicio. No se modifica el archivo de entrada.
3. Para el equipo probado, empieza por **CPU optimizada**, **NVIDIA NVDEC**, 8 hilos y QP 30. Si el decodificador no admite el archivo, cambia la decodificación a CPU.
4. Pulsa **Convertir**. Al terminar puedes abrir la carpeta o el informe HTML. También se escriben JSON y CSV. Usa otro destino para cada prueba.
5. Para convertir todo el archivo selecciona **Hasta el final** con inicio 0. **Cancelar** solicita el cierre seguro. El cierre puede demorarse mientras termina el trabajo en curso.

## Comparar tres rutas en Studio 5.0

En **Codificación**, elige **Original / SIMD / GPU** y selecciona el decodificador. Para reproducir las pruebas del informe usa **CPU** en Decodificación, ocho hilos, QP 30 y faster. El programa ejecuta nueve pasadas sobre la misma muestra de cuatro segundos. Rota el orden para que cada ruta aparezca una vez en cada posición. Al terminar muestra las medianas en el informe HTML y publica un único MKV si los vídeos coinciden byte por byte.

- **CPU original** usa la lectura secuencial y el barrido de búsqueda original del motor actual. Conserva las instrucciones SIMD nativas de VVenC.
- **CPU SIMD** añade nuestra preparación paralela de imágenes y el barrido SIMD optimizado.
- **Vulkan 5.0** usa esa base CPU, delega en Vulkan la búsqueda gruesa del filtro temporal y prueba franjas de hasta 32 bloques para las tres etapas de búsqueda fraccionaria. El planificador espacia los sondeos si suben las esperas o la CPU es más rápida.

Para convertir directamente con el motor nuevo elige **Vulkan 5.0**. El ajuste RTX sigue comparando los siete perfiles anteriores. La nueva comparación de tres rutas se ejecuta por separado. En consola usa `--modo trio` o bien `--modo vulkan --flujo --raster-simd --franjas 32 --dinamico`. El modo de 16 bits se selecciona con `--i16` junto a `--franjas N` y requiere shaderInt16. La acumulación de errores mantiene 32 bits.

## Modos de la versión 4.0

- **Comparar CTU + MCTF** procesa la misma muestra con CPU SIMD y con el planificador híbrido. Publica el MKV si coinciden los flujos H.266. Abre el informe HTML para consultar los tiempos, las CTU seleccionadas y el pico de imágenes activas.
- **Vulkan CTU + MCTF** ejecuta directamente la ruta híbrida. El planificador reserva trabajo al comenzar cada unidad de árbol de codificación (CTU). La búsqueda de movimiento fraccionario con Vulkan se aplica a la luminancia del filtro temporal MCTF. El programa puede mantener la operación en CPU si el sondeo indica que resulta más rápida.
- La transformada y la precuantización comparten shader para bloques compatibles. El motor reutiliza la decisión de cuantización selectiva cuando coinciden parámetros y coeficientes. VVenC resuelve las decisiones finales de tasa y distorsión en CPU.
- Los dos modos usan un máximo de cuatro imágenes en paralelo, con un segmento. En consola, `--cuadros N` permite solicitar entre una y ocho imágenes a QP fijo sin superar los hilos seleccionados. El número efectivo depende de las referencias y de la disponibilidad de regiones.

## Planificador

- **Ajuste RTX** mide siete configuraciones en una muestra de hasta cuatro segundos. Se hacen dos rondas en orden inverso. El ajuste compara CPU, CPU SIMD, GPU híbrida, CPU con menos hilos, dos perfiles de búsqueda TZ y CTU + MCTF. Elige por tiempo de conversión entre los que coinciden con el vídeo de referencia. Puede seleccionar CPU. Se guarda la decisión para reutilizarla con la misma entrada, equipo y opciones. Los perfiles de menos hilos se validan en la muestra. La coincidencia no se garantiza para el resto de una película.
- **Perfil CPU y TZ** compara con la misma decodificación y activa la instrumentación detallada. En el informe HTML abre las pasadas para ver el tiempo acumulado por fase. Este modo sirve para diagnosticar. Para medir velocidad usa la consola con `--sin-perfil`.
- **Vulkan TZ continuo** reparte la búsqueda entera entre CPU SIMD y Vulkan. Intenta hasta 32 barridos de 128 candidatos o más por imagen. El resto se evalúa en CPU. Si no hay barridos elegibles, el informe indica que se usó CPU. Cada cola tiene un trabajador que reúne durante un máximo previsto de 52 µs las regiones listas, incluso de distintas imágenes. En imágenes densas la CPU inicia el barrido mientras se abren más regiones independientes. El motor prioriza barridos grandes al asignar la GPU. El refinamiento depende de ganadores anteriores y sigue en CPU.
- El informe de **Vulkan TZ continuo** muestra las regiones agrupadas, los bytes de referencia reutilizados y las hipótesis especulativas. En equipos compatibles la cola usa un semáforo de línea temporal. Para diagnosticar la alternativa con fences se puede definir VV_TZ_FENCE=1 en el entorno del proceso.
- La codificación sigue a cargo de VVenC. NVDEC decodifica la entrada cuando se selecciona. Vulkan ejecuta shaders de cómputo. El motor no emplea NVENC para codificar H.266.

## Modos

- **Automática** compara dos veces CPU, CPU con SIMD y la ruta híbrida en hasta cuatro segundos. Guarda el perfil en bin/profiles junto al motor, si se puede escribir. En el paquete portátil es la subcarpeta profiles. La segunda ejecución compatible omite la calibración. La clave depende del archivo, fecha, inicio, ajustes, equipo y ejecutable. En consola usa --recalibrar para actualizar el perfil o --sin-cache para ignorarlo.
- **Vulkan híbrido** utiliza shaders de cómputo y el selector por coste. El motor puede reservar operaciones para CPU. **Comparar** exige que los flujos de vídeo coincidan.
- **Vulkan + pirámide** deriva niveles a 1/2, 1/4 y, cuando VVenC lo necesita, 1/8 de resolución en un envío por imagen. Admite planos internos con ambas dimensiones múltiplo de 16 y hasta 12 millones de píxeles. La interfaz fija un límite de 32 imágenes. **Vulkan + VRAM** usa referencias completas de luminancia y agrupa filas del mismo fotograma. Ambos son experimentales y dependen de que el tramo active el filtro temporal.
- **Vulkan Video** decodifica en la GPU NVIDIA y descarga a RAM para VVenC. La conexión directa CUDA–Vulkan no funcionó en este controlador. No se usa NVENC para H.266.
- **Segmentos** admite entre 1 y 4 procesos con QP fijo y modos CPU o Vulkan. Reparte los hilos, reinicia la predicción en cada corte y reúne las pistas originales una sola vez. Puede aumentar el tamaño o cambiar la calidad frente a una pasada continua. Para comparar o calibrar se utiliza un segmento. Deja espacio temporal para las partes y el archivo combinado.

## Alcance y validación

Probado en este equipo con vídeo sintético y cortes de Shang-Chi 4K HDR, sin conversión de la película completa. Requiere Windows x64, controlador Vulkan, bibliotecas de ejecución de Visual C++ y las DLL incluidas. El paquete es local, sin firma ni instalación global. Trabaja con frecuencia constante, vídeo SDR o HDR10 compatible, y pistas compatibles con MKV. No conserva todas las características de autoría como menús, capítulos o Dolby Vision.

En 96 fotogramas 4K la pirámide pasó 43.545.600 comprobaciones y la interpolación otras 15.728.640 sin diferencias. La agrupación por imagen redujo de 128 a 80 los envíos de filas en una ejecución. El número varía con la concurrencia. La prueba de dos segmentos produjo un MKV de 24 pistas con 96 fotogramas VVC Main 10 y audio E-AC-3. No se garantiza una aceleración para otros vídeos.

El código fuente se conserva en el repositorio Git local y en el archivo bundle. Las bibliotecas de FFmpeg son compartidas y se pueden sustituir por compilaciones compatibles. Consulta LICENSE-FFmpeg.txt y LICENSE-VVenC.txt.

## Banco CPU y GPU

Elige **Banco CPU y GPU** en Codificación y pulsa **Convertir**. Reserva tiempo para ocho pasadas de cuatro segundos de vídeo. El banco fija la duración, los dos decodificadores y un solo segmento. Hace falta una fuente compatible con NVDEC y Vulkan disponible. Si falla la decodificación por hardware, usa **Comparar CPU y GPU** y elige CPU en Decodificación.

Abre el informe HTML y compara las medianas. La primera fila es la referencia. Las dos filas híbridas usan el mismo motor con diferentes frecuencias de sondeo. El informe también indica si los flujos H.266 fueron idénticos. Consulta RENDIMIENTO-500.md para reproducir las mediciones de dos segundos.
