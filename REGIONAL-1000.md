# VulkanVVC Studio 10.0.0 · Predicción regional

En Studio selecciona **Comparar regional**, un segmento y un destino nuevo. La opción compara CPU SIMD con el motor regional de CPU y GPU. La RTX ejecuta shaders Vulkan Compute. VVenC codifica el flujo H.266 en CPU y conserva el orden de desempate.

Abre Regional1000.html para comparar motores y Regional1000.csv para consultar las medidas y hashes. Elige **CPU regional** o **Vulkan regional** para una conversión individual. El script regional.ps1 compara los tres motores. El modo CPU regional también está disponible con `--regional-cpu`.

## Un minuto por escena

| Escena | SIMD | CPU regional | Vulkan regional | V9 anterior | Vulkan regional frente a SIMD |
|---|---:|---:|---:|---:|---:|
| Thunderbolts | 38,694 s | 38,384 s | 40,980 s | 41,716 s | 5,91 % |
| Shang-Chi | 232,978 s | 230,043 s | 233,580 s | 238,192 s | 0,26 % |

**La prueba no demostró una ventaja reproducible de Vulkan sobre SIMD.** CPU regional fue la opción más rápida en las dos escenas. En 4K tardó un 1,26 % menos que SIMD y en 1080p, un 0,80 % menos.

La CPU regional utiliza el mismo recorrido de búsqueda y núcleo AVX2 que la ruta con Vulkan. Permite estimar cuánto aporta la predicción en GPU. La columna de la v9 corresponde a la medición anterior de Adaptativo con cuota inicial de ocho por etapa. El código de los dos motores cambia el reparto de trabajo, por lo que la comparación con v9 no aísla la contribución de un shader.

### Método

- RTX 5070 Laptop, ocho hilos, VVenC faster, QP 30, un segmento y sin perfilado de funciones internas. Thunderbolts empieza en el segundo 1800 y Shang-Chi en el 1920.
- Cada escena larga contiene 1.439 fotogramas. Se ejecutaron por orden SIMD, Vulkan regional y CPU regional. Los tiempos incluyen inicialización, entrada, codificación, escritura y cálculo del hash. El multiplexado y la verificación final se miden aparte. El arranque de Vulkan se puede solapar con la CPU, de modo que restarlo íntegramente sesgaría los tiempos.
- La igualdad se verificó mediante SHA-256 del flujo elemental VVC. Coinciden los tres motores y las mediciones previas de la v9 en estos dos minutos de vídeo. La prueba cubre estas entradas y opciones.
- Hay una sola pasada larga por motor y escena. El estado energético, la temperatura y los procesos de fondo pueden influir en las diferencias pequeñas.

### Control de orden en cuatro segundos

Se usaron 96 fotogramas por película. La primera ronda ejecutó SIMD y luego Vulkan. La segunda invirtió ese orden. El control CPU regional se ejecutó dos veces al final. Se muestran los tiempos individuales en segundos.

| Escena | Ronda | SIMD | CPU regional | Vulkan regional |
|---|---:|---:|---:|---:|
| Thunderbolts | 1 | 3,915 s | 3,798 s | 6,324 s |
| Thunderbolts | 2 | 3,909 s | 3,766 s | 3,768 s |
| Shang-Chi | 1 | 16,209 s | 15,721 s | 16,602 s |
| Shang-Chi | 2 | 16,202 s | 15,767 s | 15,775 s |

## Qué se ejecuta en cada etapa

- **9.1 · Anticipación.** El conversor selecciona pares consecutivos de planos de luminancia de entrada antes de entregarlos al codificador. Un trabajador mantiene una cola acotada y publica solamente mapas terminados. La búsqueda de cada CTU consulta los mapas disponibles. Si falta uno o se saturó la cola, continúa en SIMD. Se puede esperar al cierre para drenar trabajos y contabilizarlos.
- **9.2 · Lotes.** Cada grupo de 64 hilos hace el análisis jerárquico de una zona de 32×32 y refina sus cuatro regiones de 16×16. Evalúa 16 desplazamientos por región sobre una rejilla de 16 muestras. Una imagen 4K aporta 522.240 candidatos de refinamiento en un envío que también procesa la pirámide. Los bordes parciales se extienden por réplica.
- **9.3 · Planificación.** Se cronometran búsquedas emparejadas con y sin predicción en aproximadamente uno de cada 64 usos, alternando el orden. Tras reunir al menos ocho medidas nuevas, el planificador compara el ahorro estimado en los hilos con el coste de preparar y enviar lotes. Puede espaciar o acercar la siguiente pareja entre cuatro y 64 imágenes. El cálculo es una heurística. El tiempo agregado de los hilos no equivale a tiempo de pared. Las auditorías mantienen el intervalo en ocho.
- **9.4 · Búsqueda inter.** El shader produce un vector por región en la misma ejecución que el preanálisis. La CPU lo proyecta según la distancia temporal y calcula el coste de cuatro candidatos legales sobre la referencia reconstruida. Ese coste puede limitar la búsqueda exacta. Ningún candidato se acepta solo por el resultado aproximado del shader.
- **9.5 · Ejecución especulativa.** Se admiten predicciones de hasta once fotogramas de antigüedad y distancias de referencia de hasta ocho. La CPU recorre la cuadrícula en grupos de cuatro y descarta trabajo cuando el coste mínimo ya no puede mejorar el resultado. AVX2 revisa la suma parcial cada ocho filas muestreadas para ancho 32 y cada cuatro para anchos 64 y 128. La v10 deja DMVR y SAO en CPU en este modo. Las rutas previas siguen disponibles.
- **10.0 · Validación.** La auditoría comprueba las cuatro regiones hijas de cada grupo contra la CPU, una muestra de los mapas padre y las decisiones de búsqueda con y sin predicción. Las comprobaciones completas se hacen en muestras cortas separadas del banco de velocidad.

## Actividad del minuto

| Escena | Envíos v9 → v10 | Candidatos 16×16 | Usos de predicción | Límites mejorados | Inicio de GPU |
|---|---:|---:|---:|---:|---:|
| Thunderbolts | 3882 → 30 | 3.916.800 | 140.308 | 1906 | 3017,3 ms |
| Shang-Chi | 4136 → 30 | 15.667.200 | 1.067.298 | 11.257 | 3029,7 ms |

La inicialización de la GPU rondó los tres segundos en las dos pasadas largas. En 4K, la predicción permitió estrechar el límite en el 1,05 % de los usos. El planificador terminó separando los pares por 64 imágenes en ambas películas.

Un mapa se puede usar en varias búsquedas. Los candidatos indicados son aproximaciones evaluadas por la GPU. La reducción de envíos refleja también la decisión de mantener las operaciones pequeñas en CPU.

## Auditorías de 24 fotogramas

Thunderbolts verificó 24.480 regiones y comparó 44.982 búsquedas con y sin predicción. Shang-Chi verificó 97.920 regiones y comparó 161.589 búsquedas con y sin predicción. No hubo diferencias en los controles ni en los flujos VVC.

## Repetir en PowerShell

Usa carpetas y archivos de destino nuevos. El script rechaza salidas existentes.

```powershell
.\regional.ps1 -Entrada .\pelicula.mkv -Directorio .\minuto -Inicio 1920 -Segundos 60
.\regional.ps1 -Entrada .\pelicula.mkv -Directorio .\orden -Inicio 1920 -Segundos 4 -Rondas 2
.\vulkanvvc.exe pelicula.mkv auditada.mkv --modo comparar --regional --auditar-campo --inicio 1920 --segundos 1 --hilos 8 --qp 30 --sin-perfil
.\vulkanvvc.exe pelicula.mkv control.mkv --modo cpu --regional-cpu --inicio 1920 --segundos 4 --hilos 8 --qp 30 --sin-perfil
```

Para ejecutar solo la ruta híbrida, usa `--modo vulkan --regional`. Los campos regional, field y gpu del JSON contienen los contadores internos. La auditoría puede encarecer mucho una prueba.
