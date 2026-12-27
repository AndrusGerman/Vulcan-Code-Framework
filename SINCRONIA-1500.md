# VulkanVVC Studio 15.0.0 · Sincronización y delegación

**Híbrido 15** está disponible en el selector de Studio. **Comparar híbrido 15** utiliza CPU SIMD como referencia. Para medir CPU regional se incluye sincronia15.ps1. El modo anterior sigue disponible como Autónomo.

## Cola de conversiones

La cola del ejecutable de consola mantiene abierto Vulkan durante varios trabajos. Las rutas relativas se interpretan desde la carpeta del JSON. En la lista siguiente cada trabajo genera su propio MKV y sus informes. Todos los destinos deben ser nuevos.

```json
[
  {"entrada":"pelicula.mkv","salida":"corte1.mkv","inicio":0,"segundos":4,"hilos":8,"qp":30},
  {"entrada":"pelicula.mkv","salida":"corte2.mkv","inicio":4,"segundos":4,"hilos":8,"qp":30}
]
```

Guarda la lista como trabajos.json junto al vídeo. Desde la carpeta de Studio ejecuta lo siguiente, ajustando las rutas.

```powershell
.\vulkanvvc.exe --cola15 .\trabajos.json
```

Añade el campo JSON "auditar" con valor true para verificar una muestra contra SIMD. En trabajos de consola individuales utiliza --modo vulkan --hibrido15 o --modo comparar --verificar-hibrido15. Para repetir las mediciones en un directorio nuevo.

```powershell
.\sincronia15.ps1 -Entrada .\pelicula.mkv -Directorio .\serie15 -Inicio 1800 -Segundos 60 -Hilos 8
.\sincronia15.ps1 -Entrada .\pelicula.mkv -Directorio .\auditoria15 -Segundos 2 -Hilos 8 -Auditar
```

El segundo comando añade una pasada de verificación. Una escena sin búsquedas TZ elegibles puede carecer de muestras para auditoría. La cola se detiene ante un error. El dispositivo se libera al cerrar el proceso. Las conversiones lanzadas individualmente desde Studio no comparten proceso.

## Cambios del motor

- **14.1**. Los mapas de movimiento y las búsquedas TZ utilizan un dispositivo Vulkan compartido con búferes, descriptores y comandos propios. Se conserva la identidad del dispositivo mientras se usan sus recursos. Las búsquedas TZ usan su caché de filas validada para mantener la independencia de la caché de mapas.
- **14.2**. El proceso de cola reutiliza el dispositivo y los pipelines entre conversiones compatibles. Un cambio de resolución que altere la reserva o de perfil puede exigir recrearlos. Se invalidan los mapas y las referencias de vídeo de cada trabajo.
- **14.3**. Cuando hay tres colas disponibles en una familia de cómputo, una realiza las transferencias del plano original compactado. Un semáforo binario entrega la dependencia al cálculo. Las referencias reconstruidas todavía se copian a memoria mapeada. Con menos colas se conserva la ruta de escritura directa. Tres colas Vulkan no garantizan tres motores físicos distintos.
- **14.4**. El planificador admite una solicitud por CTU para favorecer lotes independientes. El trabajador espera una notificación durante un máximo programado de 38 microsegundos antes de cerrar un lote solitario. El sistema operativo puede prolongar la espera.
- **14.5**. La continuación de la búsqueda se conserva en la pila del hilo. Mientras espera, el hilo puede ejecutar filtros de desbloqueo horizontales o verticales que no tengan dependencias pendientes. Si no hay trabajo compatible, espera una notificación. No se migra una CTU entre hilos y no se comparte el contexto CABAC de la tarea interrumpida.
- **14.6**. El selector mantiene medias móviles de latencia por cinco rangos de trabajo. Se mide una de cada 64 búsquedas CPU elegibles y el tiempo de consumo de las solicitudes GPU. Tras ocho observaciones GPU en un rango, se prefiere CPU si resulta más barata. Se permiten sondeos cada 32 imágenes. El tiempo GPU incluye espera, por lo que no equivale al tiempo del shader.
- **15.0**. Cada 16 mapas se compara el ahorro estimado mediante búsquedas emparejadas con el tiempo de preparación y lectura en el hilo de mapas. El intervalo varía entre una y ocho imágenes. Las imágenes sin mapa mantienen el barrido SIMD exacto. El modo de auditoría comprueba todas las predicciones consumidas y todos los candidatos TZ delegados. Los mapas auxiliares se validan por muestreo.

## Lectura de contadores

El JSON incluye sync15 para colas, copias, continuaciones, filtros y latencias. Los contadores de CPU seleccionada reflejan decisiones del selector previas al cupo por imagen. No todas representan un envío evitado. Los milisegundos bloqueados se suman entre hilos y no se restan del tiempo de pared. Las copias en cola independiente cuentan como envíos, además de los mapas, migraciones y lotes TZ. El banco comprueba que la suma cuadra y que el SHA-256 del flujo VVC coincide en cada comparación.

## Validación local

En la misma escena, CPU regional promedió 37,71 s y el híbrido 38,47 s. El híbrido tardó un 1,99 % más. CPU regional sigue siendo la opción más rápida en esta prueba.

Thunderbolts, 1080p, desde el minuto 30. Cuatro pasadas de 60 s de vídeo (1439 fotogramas), con 8 hilos y QP 30 en la RTX 5070 Laptop. Se midió el tiempo de pared de cada conversión en orden CPU, híbrido, híbrido y CPU. Los cuatro flujos VVC tienen el mismo SHA-256.

| Pasada | Tiempo | Mapas | Cuadrículas TZ en GPU | Lotes con varias CTU |
| --- | ---: | ---: | ---: | ---: |
| CPU regional A | 37,66 s | 0 | 0 | 0 |
| Híbrido A | 38,50 s | 207 | 44 | 8 |
| Híbrido B · reutilizado | 38,43 s | 215 | 40 | 11 |
| CPU regional B | 37,77 s | 0 | 0 | 0 |

El motor utilizó 3 colas Vulkan. La segunda conversión reutilizó el dispositivo y registró 0 ms de inicialización. Se calcularon 207 y 215 mapas de movimiento, frente a 1.418 en cada pasada preliminar sin regular la frecuencia. En total se reanudaron 84 de 84 búsquedas suspendidas. Solo se ejecutaron 5 tareas de filtrado durante esas esperas.

En las tres auditorías de 48 fotogramas, el flujo VVC coincidió con CPU SIMD. Se verificaron 315471 candidatos TZ. Estas muestras cortas prueban exactitud. La prueba sostenida cubre una escena en 1080p.
