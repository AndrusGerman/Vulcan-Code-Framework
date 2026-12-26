# VulkanVVC Studio 13.0.0 · Caché multirreferencia

En Studio selecciona **Comparar multi auto** para comparar con CPU SIMD. **Multi auto** convierte con el motor nuevo. Los perfiles **Multi 4 · Ahorro**, **Multi 6 · Equilibrado** y **Multi 8 · Máximo** fijan el máximo de referencias que se conservan. CPU regional y los motores anteriores siguen disponibles.

## Presupuesto de memoria

La v12 reservaba un búfer de trabajo de 128 MiB para dos referencias, sus integrales y la imagen actual, más 8 MiB de lectura. La v13 dimensiona la reserva según la resolución redondeada en bloques de 128. Al crear el motor consulta VK_EXT_memory_budget. Si no está disponible estima el margen a partir de la mitad del montón local. Auto pide 8 plazas con al menos 2 GiB de margen, 6 con al menos 1 GiB y 4 por debajo. Baja de dos en dos para respetar el límite de un búfer y no gastar más de la mitad del margen. Si ni siquiera caben cuatro, informa un error. La capacidad se decide al crear el motor. La sustitución de referencias cambia en cada envío.

La caché contiene luminancia de 16 bits y una pirámide de sumas 2×2 de 32 bits por referencia, además del plano actual. Con ocho plazas se reservaron 57,0 MiB de trabajo en 1080p y 215,2 MiB en 4K. Hay otros 8 MiB de lectura que pueden estar en memoria del sistema. Vulkan confirmó almacenamiento local del búfer de trabajo. Estas cifras excluyen el controlador, la decodificación, las copias temporales en RAM y otras aplicaciones. El presupuesto local informado fue de unos 7.123 MiB. Ocupar toda la memoria no es el objetivo.

## Motor

- v12.1 registra la demanda por distancia temporal y ordena referencias reconstruidas únicas. Las posiciones recientes o muy solicitadas influyen en la elección.
- v12.2 procesa hasta cuatro referencias a la vez mediante la dimensión Z de Vulkan. El número de referencias simultáneas y el de referencias conservadas son independientes.
- v12.3 fija las entradas necesarias en cada envío, elige víctimas por antigüedad y frecuencia y registra recargas de referencias que ya habían salido de la caché.
- v12.4 genera mapas de 16×16, 32×32, 64×64, 32×16 y 16×32. Para otras dimensiones elige una forma próxima. Los bordes incompletos siguen en CPU.
- v12.5 busca primero en la pirámide con saltos de ocho píxeles y luego en el plano completo con pasos de dos y uno. La auditoría reproduce en CPU las tres etapas para una muestra de bloques de cada referencia. Comprueba además las búsquedas con predicción contra el resultado sin ella.
- v12.6 reutiliza SAD de filas pares solo con geometría, referencia, muestreo, posición legal y muestras de origen idénticas. Si esas condiciones no se cumplen, calcula una sonda SIMD de cuatro posiciones y conserva el resultado para el barrido. La ruta multi comprueba antes la salida anticipada AVX2.
- v13.0 integra los perfiles en Studio, CLI y el banco de pruebas. Un trabajador mantiene el dispositivo entre rondas del proceso. Al cambiar de pasada se vacían las referencias para evitar resultados obsoletos.

## Repetición

Desde la carpeta de Studio, usa directorios nuevos y rutas de vídeo propias.

```powershell
.\cache13.ps1 -Entrada .\clip4k.mkv -Directorio .\perfiles -Inicio 1920 -Segundos 2 -Auditar
.\cache13.ps1 -Entrada .\clip1080.mkv -Directorio .\serie -Inicio 1800 -Segundos 60 -SoloAuto -Rondas 2
```

El banco comprueba el SHA-256 del flujo VVC, alterna el orden en las rondas pares y exporta cache.csv. La CLI admite --multi o --verificar-multi junto con --cache-vram auto, 4, 6 u 8. Los JSON detallan memoria en bytes, tiempos en milisegundos, referencias expulsadas (evicted), recargas (reloads), aciertos (reused), costes GPU aplicados (matched) y sondas SIMD reutilizadas (saved). Las predicciones que llegan tarde se contabilizan en late. Las que no tienen referencia o bloque compatible se contabilizan en missing.

## Resultados de esta máquina

RTX 5070 Laptop, QP 30, ocho hilos. Tiempo de pared de la pasada sin empaquetado. La comparación sostenida usa 60 segundos de Thunderbolts desde el segundo 1800 en 1080p. Las dos rondas invierten el orden y cada motor se inició en un proceso independiente.

| Orden | CPU regional | Multi Auto |
| --- | ---: | ---: |
| CPU primero | 40,06 s | 41,21 s |
| GPU primero | 40,76 s | 41,91 s |
| Media | 40,41 s | 41,56 s |

En promedio, Multi Auto tardó un 2,86 % más en esta escena. Dos rondas de una película no demuestran una ventaja general. Las cuatro secuencias de 1.439 cuadros coincidieron bit a bit. En la primera ronda Multi atendió 403.566 consultas con predicción, 8.668 con SAD directo y reutilizó 391.764 sondas SIMD. Las 2.170 reutilizaciones sobre 3.102 referencias suponen un 70,0 % de aciertos. Hubo 213 recargas. Se enviaron 9,75 GB acumulados al búfer de entrada durante toda la pasada. Ese volumen de transferencia es diferente de la memoria reservada simultáneamente.

### Caché en 4K

Shang-Chi desde el segundo 1920, 48 cuadros por perfil. Se cuenta una recarga cuando una referencia que salió de la caché vuelve a cargarse. Las reutilizaciones evitan copiar y generar su pirámide otra vez.

| Perfil | Trabajo MiB | Reutilizaciones | Expulsiones | Recargas |
| --- | ---: | ---: | ---: | ---: |
| 4 | 119,5 | 96 | 36 | 16 |
| 6 | 167,3 | 101 | 28 | 10 |
| 8 | 215,2 | 106 | 21 | 5 |
| auto | 215,2 | 109 | 20 | 4 |

Auto eligió ocho plazas. En esta prueba se llenaron las ocho con 213,6 MiB de datos útiles incluyendo el original. En la v12 el búfer fijo era de 128 MiB. Las cifras no incluyen los 8 MiB de lectura. Los mapas de 16×16 y cuadrados grandes se consumieron en esta escena. No se registraron consultas rectangulares atendidas en la pasada Auto.

Los perfiles se evaluaron en momentos distintos y el tiempo varió incluso repitiendo una misma configuración. Una pasada inicial Auto terminó antes de producir informe, sin causa determinada. La repetición y tres rondas consecutivas posteriores terminaron con la misma secuencia VVC. El CSV incluye las ejecuciones completas. Evita elegir el perfil por una única medida de velocidad.

La auditoría separada de 24 cuadros 4K comprobó 35.400 búsquedas auxiliares y 168.542 predicciones del barrido regional sin discrepancias. Las auditorías incluyen trabajo redundante y se excluyen de la comparación de tiempos. La muestra 1080p de 96 cuadros usó 144.092 predicciones frente a unas 50.600 en la v12 anterior sobre la misma escena. La nueva cobertura no garantiza aceleración. La próxima prioridad es evitar cargas y mapas de referencias que apenas se consultan.
