# VulkanVVC Studio 8.0.0 · Ejecución cooperativa

En Studio, selecciona **Comparar continuo (16)** y un segmento. La primera pasada usa CPU SIMD y la segunda usa SIMD con Vulkan Compute. Las dos usan la misma configuración de VVenC y se compara el SHA-256 del flujo elemental. El modo de comparación necesita tiempo para ambas pasadas. Abre **Continuo800.html** para ver los gráficos y **Continuo800.csv** para consultar los contadores y hashes.

## Prueba sostenida

RTX 5070 Laptop, 8 hilos, preset faster, QP 30, un tramo de 60 segundos por película, un pase por motor, sin perfilado. Los tiempos de pared incluyen lectura, inicialización, codificación y escritura del vídeo elemental. Excluyen el multiplexado y la verificación final. Se midió primero SIMD. Temperatura, orden y carga de fondo pueden afectar el resultado.

| Escena | Fotogramas | SIMD | Continuo 16 | Diferencia de tiempo |
|---|---:|---:|---:|---:|
| Thunderbolts · 1920x1080 | 1439 | 38,67 s | 43,86 s | 13,42 % |
| Shang-Chi · 3840x2160 | 1439 | 235,27 s | 249,09 s | 5,87 % |

CPU SIMD completó las dos escenas antes. Para convertir películas completas sigue siendo la opción recomendada. La versión 8 sigue siendo experimental.

## Qué hace cada etapa

- **7.3 · DMVR.** Tras interpolar las dos referencias de una unidad, el hilo calcula los costes centrales del tramo final. Envía los subbloques elegibles antes de refinar el primer cuarto en SIMD. La cola combina paquetes que proceden de distintas CTU cuando coinciden. Mientras espera, el hilo puede procesar bordes de regiones independientes. La anticipación empieza con las referencias interpoladas disponibles. No se predicen vectores de unidades futuras que VVenC aún no ha elegido.
- **7.4 · TZ.** Cuando las condiciones de búsqueda permiten adelantar una cuadrícula, se envía durante el refinamiento previo. Se mantiene la pila del llamador y el hilo suspende temporalmente el consumo del resultado. Reclama por operación atómica una tarea de filtrado vertical u horizontal, comprueba las dependencias con VVenC y la ejecuta sin volver a entrar al codificador de bloques. Si se agota el trabajo disponible o el límite de ayuda, aún espera la señal. La auditoría desactiva la especulación TZ para comprobar la cuadrícula definitiva.
- **7.5 · Fotogramas.** Un trabajador distinto genera mapas de movimiento de bloques de 32 × 32 para el plano de luminancia completo, hasta cuatro referencias reconstruidas por envío. TZ verifica las sugerencias con el coste real antes de usarlas como límite. Las decisiones dependientes y los desempates se conservan en VVenC. El preanálisis es asíncrono y puede omitir imágenes si se llena la cola o faltan referencias. Los mapas no sustituyen todas las búsquedas finas.
- **7.6 · VRAM.** Una cola TZ comparte cuatro planos de referencia persistentes durante la pasada. Cada fila conserva el intervalo válido de píxeles. Las ventanas solapadas cargan sólo los extremos que faltan. Al cambiar de imagen, puntero o pasada se invalida el contenido. Las ventanas fuera del plano y las referencias aún en construcción usan el caché anterior con comparación de píxeles. El preanálisis conserva su propio conjunto de referencias.
- **8.0 · Integración.** La cuota 16 limita por imagen y por separado las cuadrículas TZ, los paquetes DMVR y las CTU SAO. Las llamadas restantes siguen por SIMD. El preanálisis no consume esta cuota. El valor 0 permite todos los trabajos elegibles, con los mismos filtros de tamaño y disponibilidad. El flujo usa cómputo Vulkan, sin NVENC.

## Trabajo medido en 60 segundos

| Escena | Envíos totales | Mapas de movimiento | TZ con espera / cuadrículas | DMVR listos / paquetes | Fases de filtrado ejecutadas durante la espera |
|---|---:|---:|---:|---:|---:|
| Thunderbolts | 44.667 | 3176 | 16.378 / 17.715 | 1766 / 21.936 | 204.441 |
| Shang-Chi | 50.337 | 3843 | 16.650 / 22.558 | 7731 / 21.936 | 170.097 |

Durante el minuto 4K, 3.264 envíos DMVR agruparon más de una región y 14.859 cuadrículas TZ usaron referencias residentes. De los 21.384 barridos adelantados, se utilizaron los 21.384. El siguiente experimento debe medir el coste de recorrer la cola de VVenC para encontrar tareas independientes y comparar el preanálisis encendido y apagado con la misma cuota. Así se podrá aislar el coste de cada cambio.

El total incluye envíos de preanálisis, TZ, DMVR y SAO. Los contadores de ayuda miden fases ejecutadas, sin garantizar que el cálculo GPU haya estado activo durante toda la fase. DMVR comprueba disponibilidad al tomar el bloqueo de consumo. La comprobación anterior de aparcamiento puede preceder a una finalización por pocos instantes. Los bytes evitados incluyen el caché previo de filas y el nuevo almacenamiento de intervalos. Se trata de estimaciones de copias de aplicación, no de medidas del bus PCIe.

## Comparación corta con 7.2

| Escena de 24 fotogramas | Lotes 7.2 sin cuota | Continuo 8 sin cuota | Continuo 8 con cuota 16 |
|---|---:|---:|---:|
| Thunderbolts | 4,01 s | 4,12 s | 1,65 s |
| Shang-Chi | 16,11 s | 18,69 s | 5,19 s |

Sin cuota, Continuo tardó más que Lotes en las dos escenas. En 4K se enviaron las mismas 171.494 cuadrículas TZ en ambas versiones. Las copias de entrada de TZ bajaron de 8,28 GB a 3,89 GB y el preanálisis añadió 0,63 GB. El ahorro de copias no bastó para compensar la latencia. Con cuota 16, el menor tiempo frente a 7.2 se explica principalmente por el reparto de trabajo hacia SIMD.

Los datos 7.2 proceden de la prueba local anterior. El corte de cada película empieza en el mismo instante y coincide el SHA-256. La cuota traslada más trabajo a SIMD y modifica la cobertura de GPU. La columna sin cuota ayuda a distinguir ese efecto de los cambios del planificador. Las pasadas de auditoría son independientes. Verifican todos los costes TZ enviados, los resultados DMVR y SAO y una muestra de los mapas de fotograma.

## Reproducir

Desde la carpeta de los ejecutables, con un nombre de salida nuevo para cada prueba.

```powershell
.\continuo.ps1 -Entrada .\pelicula.mkv -Salida .\banco.mkv -Inicio 1920 -Segundos 60 -Cuota 16 -Hilos 8
.\vulkanvvc.exe pelicula.mkv auditoria.mkv --modo comparar --continuo 16 --auditar-directo --inicio 1920 --segundos 1 --qp 30 --hilos 8 --sin-perfil
.\vulkanvvc.exe pelicula.mkv completo.mkv --modo vulkan --continuo 0 --inicio 1920 --segundos 1 --qp 30 --hilos 8 --sin-perfil
```

Para Thunderbolts se usó el segundo 1800 y para Shang-Chi el 1920. El JSON separa los contadores de las etapas en continuous, field, tz_gpu, filters y overlap. La igualdad de bytes se verificó en las muestras indicadas. No garantiza equivalencia para toda entrada, versión de controlador o configuración.
