# VulkanVVC Studio 14.0.0 · Motor autónomo

El modo autónomo combina preanálisis multirreferencia y evaluación completa de algunas búsquedas rectangulares de VVenC. La CPU conserva el control de particiones, predicción, refinamiento, decisiones de coste y escritura del flujo. No se delegan todas las búsquedas inter.

## Uso

En Studio, **Comparar autónomo** compara con SIMD. Para convertir, elige **Autónomo · Auto**, **Autónomo · 16** o **Autónomo · 32**. Los motores anteriores siguen disponibles. Desde la carpeta del programa puedes comparar con CPU regional y verificar SHA-256 del vídeo VVC.

```powershell
.\autonomo.ps1 -Entrada .\clip4k.mkv -Directorio .\perfiles -Inicio 1920 -Segundos 2 -Perfiles -Auditar
.\autonomo.ps1 -Entrada .\clip1080.mkv -Directorio .\serie -Inicio 1800 -Segundos 60 -Rondas 2
```

Usa directorios nuevos. En la CLI están disponibles --autonomo y --verificar-autonomo con --modo vulkan o comparar, y --cache-vram auto, 4, 6, 8, 16 o 32. El banco conserva las mediciones JSON y los registros por ronda. La auditoría incluye trabajo adicional y no se usa para comparar velocidad.

## Funcionamiento

- v13.1 conserva hasta 32 referencias reconstruidas de luminancia en VRAM. Hasta cuatro se buscan a la vez. La caché temporal de copias en CPU sigue limitada a ocho entradas, aparte del trabajo en curso.
- v13.2 Auto comienza normalmente con ocho y consulta el presupuesto cada 16 envíos de mapas. Crece si se llenó la caché y hubo al menos dos recargas en la ventana. Por debajo de 512 MiB de margen reduce la capacidad hasta un mínimo de cuatro. Los perfiles manuales solicitan el tamaño inicial e imponen un techo. Cada cambio usa una copia entre búferes Vulkan antes de retirar el antiguo. La reserva temporal necesita memoria para ambos. La presión de memoria puede impedir la ampliación.
- v13.3 se calculan primero los SAD de bloques de 16×16. Los bloques mayores suman los hijos con la misma referencia, desplazamiento y muestreo, y calculan únicamente las partes que faltan.
- v13.4 la pirámide guarda la suma de cada región 2×2 y su coeficiente Haar de detalle horizontal. Estos coeficientes se usan en la búsqueda gruesa y se conservan junto a la referencia. Las transformadas de codificación de residuos siguen en VVenC.
- v13.5 se envían tres muestras de luminancia de 10 bits por palabra de 32 bits. Si una muestra excede ese rango se envía el plano original de 16 bits. Las referencias reconstruidas mantienen sus 16 bits.
- v13.6 la GPU evalúa todos los candidatos de las cuadrículas TZ seleccionadas, con distorsión y precio del vector. Se conserva el orden de desempate. En auditoría se comparan todos sus costes y ganadores contra la CPU.
- v14.0 el planificador comienza con dos búsquedas completas por fotograma para cuadrículas de al menos 1.024 candidatos. Cada 16 esperas medidas reduce el cupo si la media supera 250 µs o lo aumenta por debajo de 90 µs. El rango es de una a ocho por fotograma elegible. VVenC espera el resultado de cada búsqueda exacta seleccionada. Los mapas anticipados siguen siendo asíncronos.

El CSV informa del máximo del búfer de mapas por separado. El evaluador TZ utiliza otro búfer de 128 MiB, más los búferes de lectura, los dispositivos, la decodificación y las copias temporales. El total de envíos suma mapas, migraciones y lotes TZ. Las cifras de tráfico del original corresponden al preanálisis y no incluyen los planos reconstruidos ni los lotes TZ.

## Mediciones en la RTX 5070 Laptop

Un minuto de Thunderbolts en 1080p desde el segundo 1800, QP 30 y ocho hilos. Una pasada por motor con 1.439 fotogramas, incluyendo arranque y cierre de colas. CPU regional tardó 39,13 s y Autónomo Auto 46,30 s. El motor híbrido tardó un 18,34 % más. La comparación incluye un solo segmento y no demuestra una ventaja sostenida.

La inicialización de Vulkan registró 3,14 s. Se detectaron 7 recargas frente a las 213 de la primera prueba de la v13 en esa escena. El perfil creció de 8 a 32 plazas. Consultó el presupuesto 88 veces, reutilizó 28299220 costes de bloques pequeños y delegó 229 búsquedas rectangulares completas con 323921 candidatos. El último cupo fue de 1 por imagen. El contador de esperas sumó 445,47 ms de hilos de CPU, que pueden coincidir entre sí. Los originales de preanálisis ocuparon 3,92 GB de transferencia frente a 5,88 GB sin empaquetar.

### Perfiles en Shang-Chi 4K

48 fotogramas desde el segundo 1920. La memoria es la reserva máxima del búfer de mapas en MiB y el uso es el máximo de referencias simultáneamente almacenadas.

| Perfil | Inicio → máximo | Uso | MiB | Expulsiones | Recargas | Tiempo |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| auto | 8 → 16 | 16 | 406,4 | 12 | 4 | 9,33 s |
| 16 | 16 → 16 | 16 | 406,4 | 8 | 0 | 9,38 s |
| 32 | 32 → 32 | 24 | 788,9 | 0 | 0 | 9,36 s |

Las tres secuencias y la referencia SIMD de auditoría tienen el mismo SHA-256. La diferencia de tiempos es demasiado pequeña para elegir un ganador con una pasada. Recomendamos Auto para experimentar y CPU regional para priorizar velocidad. No se observó presión suficiente para verificar una reducción de capacidad en vivo.

### Verificación

Se auditaron 48 cuadros por clip con una fuente sintética, Thunderbolts y Shang-Chi. Se comprobaron 200694 candidatos TZ completos sin diferencias. En el clip 4K también se verificaron 80830 bloques del mapa y 346210 consultas con predicción. La auditoría de mapas usa una muestra y las búsquedas TZ delegadas se verifican íntegramente. Los flujos VVC coincidieron dentro de cada prueba. Los tiempos de auditoría no se usan para clasificar la velocidad.
