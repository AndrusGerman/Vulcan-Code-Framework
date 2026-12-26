# VulkanVVC Studio 7.0.0

## Resultado de las conversiones

Pruebas de un minuto en el Ryzen 9 8940HX y la RTX 5070 Laptop. Cada vídeo contiene 1.439 imágenes. Se usaron las mismas fuentes AV1, libdav1d, ocho hilos, QP 30, VVenC faster, flujo en paralelo y telemetría. El cronómetro interno mide conversión, excluye multiplexación y validación posterior. Los resultados dependen de carga y temperatura.

| Fuente | SIMD 5.29 | Escenas 5.29 original | Escenas repetida | RC1 | Plan7 | Ahorro frente a SIMD |
|---|---:|---:|---:|---:|---:|---:|
| Shang-Chi 4K · 32:00 | 234,98 s | 225,03 s | 225,64 s | 235,34 s | 225,31 s | 4,11 % |
| Thunderbolts 1080p · 30:00 | 40,88 s | 36,41 s | 35,72 s | 37,55 s | 36,08 s | 11,73 % |

En ambos cortes Plan7 quedó dentro del intervalo entre las dos mediciones de Escenas. No hay evidencia de una ventaja adicional de velocidad sobre la 5.29. El tiempo combinado de los dos cortes fue de 261,40 s con Plan7 y 275,86 s con CPU SIMD, una reducción del 5,24 %. Para obtener el mismo flujo de vídeo de referencia debe usarse CPU optimizada.

Se reutilizaron los vídeos y tiempos SIMD de la 5.29. Para esta serie se repitió Escenas con el ejecutable anterior antes de compilar y se realizó una pasada de la candidata RC1 y otra de Plan7 selectivo por corte. Se pueden reproducir los cortes con los comandos de INICIO.md usando -Desde 1920,1800. La versión anterior produjo tiempos parecidos entre repeticiones, con diferencias de bytes entre salidas. El momento en que llega cada mapa puede modificar las decisiones.

| Fuente | VMAF SIMD | VMAF Escenas original | VMAF Plan7 | Peor pérdida en 24 imágenes | Δ bytes de vídeo frente a SIMD |
|---|---:|---:|---:|---:|---:|
| Shang-Chi 4K · 32:00 | 92,724 | 92,725 | 92,714 | 0,250 | -0,20 % |
| Thunderbolts 1080p · 30:00 | 94,361 | 94,346 | 94,313 | 0,326 | -0,21 % |

Se midió cada salida frente a su fuente a 10 bits por índice de fotograma. Las puntuaciones de Escenas son del ensayo original. Para Plan7 se volvieron a medir los vídeos SIMD. Los límites del banco son 0,5 puntos de pérdida VMAF media y 1,5 en la peor ventana móvil de 24 fotogramas. El banco recomienda una salida y guarda ambas. Los modelos 4K y 1080p son distintos. La evaluación HDR sobre valores de señal es orientativa. El control perceptual se ejecuta después de codificar y requiere dos salidas. Plan7 en la interfaz normal usa indicadores aproximados.

## Alcance de las versiones

Los hitos 6.x registran desarrollo incremental del código. El shader se integra, compila y valida en 7.0.0. El plan se construye con muestras de luminancia de 8 × 8 en cada región de 32 × 32 del mapa primario. Se procesan imágenes inter con referencias reconstruidas. Hay hasta dos referencias y un despacho de movimiento por imagen admitida. La CPU continúa si el plan aún no llegó.

| Hito | Qué se ejecuta | Límite |
|---|---|---|
| 6.0 | Repetición de Escenas y validación de configuración y tiempos | No garantiza salidas idénticas |
| 6.1 | Cuadrícula local de 7 × 7, espaciado de tres píxeles | Aproxima una parte de TZ, no cubre su ventana completa |
| 6.2 | Cuatro puntos axiales y dos estrellas de ocho puntos | Radios especulativos, VVenC conserva su búsqueda dependiente |
| 6.3 | Nueve posiciones a medio píxel y nueve a cuarto | Interpolación bilineal para estimar coste |
| 6.4 | 25 candidatos bilaterales en pares equidistantes | Mide coherencia, no reemplaza DMVR normativo |
| 6.5 | Ocho predictores espaciales sobre originales | Sirven para proteger regiones favorables a intra |
| 6.6 | Hoja, QT y divisiones binarias y ternarias por eje | Predicción local, no resolución recursiva de todos los árboles |
| 6.7 | Clasificación de cuatro familias por SAD y precio aproximado dependiente de QP | El coste RD exacto y CABAC siguen en VVenC |
| 6.8 | Hadamard 4 × 4 y cuantización en memoria compartida | Estimación de actividad residual, sin reemplazar DCT, DST ni RDOQ |
| 6.9 | Estadísticas de borde, correlación con luma y croma | Indicadores de riesgo, SAO, ALF y CC-ALF finales siguen en CPU |
| 7.0 RC1 | El shader propone proteger, aceptar una hoja, priorizar un eje o usar la política local | El codificador controla validez, coste final y bitstream |

## Uso real de las decisiones

| Fuente | Regiones con plan | Ruta rápida | Imágenes bilaterales | Consultas de estructura | Pruebas de división omitidas por hoja | Por eje | Tiempo de shader |
|---|---:|---:|---:|---:|---:|---:|---:|
| Shang-Chi 4K · 32:00 | 11587200 | 6560115 | 179 | 4639221 | 960972 | 0 | 8,31 s |
| Thunderbolts 1080p · 30:00 | 2913120 | 2384594 | 179 | 1959190 | 455795 | 0 | 0,61 s |

En RC1 la GPU intentaba usar dos referencias por imagen. La versión selectiva intenta una segunda cada ocho imágenes y termina antes en regiones de baja textura con diferencias pequeñas. En estas regiones el plan propone una hoja con desplazamiento cero, sin ejecutar las etapas posteriores. En ambos cortes hubo propuestas de ejes pero el contador de pruebas de división descartadas por eje quedó en cero. La ruta rápida se ejecutó en 6.560.115 regiones en 4K y 2.384.594 en 1080p. Una consulta no implica un descarte. Los recortes por hoja también incluyen la política local heredada de Escenas. Los tiempos de shader se solapan con CPU. La telemetría no permite atribuir el ahorro exclusivamente al shader ni inferir la energía total del equipo.

## Verificación

En Thunderbolts, segundo 1800, durante ocho segundos se contrastó con CPU el SAD muestreado de cada posición entera elegida en el plan primario. La ruta RTX comprobó 387.600 regiones y la portátil 371.280 sin discrepancias. VVenC consultó las decisiones de estructura 237.900 veces en la primera ruta y 223.480 en la segunda. En la primera ejecución en frío, la inicialización de Vulkan duró 3,43 s y no hubo consultas en un corte de dos segundos. Las series largas se ejecutaron tras esta inicialización. La auditoría también compara el mapa original de movimiento. La auditoría evita sustituir la semilla para poder verificar el campo previo. Estas pruebas no verifican la optimalidad de las decisiones ni la equivalencia de los píxeles de salida con SIMD.

PerfilPlan7.csv contiene la comparación de las etapas instrumentadas en dos segundos de Shang-Chi 4K. Los porcentajes se normalizan por el tiempo acumulado de los hilos de cada ruta. No equivalen a la duración de la conversión de un minuto.
