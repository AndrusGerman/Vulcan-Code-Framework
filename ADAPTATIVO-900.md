# VulkanVVC Studio 9.0.0 · Motor adaptativo

**Comparar adaptativo** en Studio procesa una escena con CPU SIMD y otra vez con SIMD y Vulkan Compute. Selecciona un segmento y un destino nuevo. Abre Adaptativo900.html para comparar tiempos y consultar los envíos de cada etapa. Adaptativo900.csv reúne las mediciones y los hashes. La versión sigue siendo experimental.

## Resultados sostenidos

RTX 5070 Laptop, VVC, preset faster, QP 30, 8 hilos. Cada escena dura un minuto y contiene 1.439 fotogramas. La prueba usa primero CPU y luego el motor híbrido con la misma configuración de VVenC. Cada tiempo incluye inicialización, lectura, codificación y escritura del vídeo elemental. Excluye el multiplexado final y la verificación.

| Escena | CPU SIMD | V8 anterior | V9 adaptativa | Diferencia v9 frente a SIMD |
|---|---:|---:|---:|---:|
| Thunderbolts | 38,761 s | 43,863 s | 41,716 s | 7,62 % |
| Shang-Chi | 236,111 s | 249,093 s | 238,192 s | 0,88 % |

**SIMD fue más rápido en las dos escenas.** Se recomienda CPU optimizada para películas completas. Los SHA-256 del flujo VVC coinciden en cada pareja y con las escenas equivalentes de v8. Una pasada por motor y escena permite detectar diferencias de tiempo en estas muestras. El orden, las temperaturas y las frecuencias pueden influir. La igualdad se comprobó para los tramos y ajustes medidos.

## Qué calcula la GPU

- **8.1 · Trabajo disponible.** Dos colas acotadas guardan identificadores de tareas de filtrado de bordes, separando las que ya cumplen dependencias de las que deben comprobarse después. Un hilo que espera un resultado reclama el puesto atómicamente y vuelve a comprobar fase, barreras y dependencias. Si otro hilo llegó antes, la entrada se descarta. Los demás hilos mantienen el planificador habitual.
- **8.2 · Medición aislada.** La opción `--etapas` admite una máscara con valores 1 para TZ, 2 para DMVR, 4 para SAO y 8 para el preanálisis. Suma los valores para combinarlos. Por defecto se ejecutan las cuatro etapas. El informe distingue tiempo de pared frente a tiempo de los shaders. La prueba aislada incluye el coste de inicializar cada ruta.
- **8.3 · Cuota por imagen.** Cada 16 muestras se revisa la latencia por separado. Por encima de 80 µs se reduce la cuota a la mitad redondeando hacia arriba. Por debajo de 20 µs aumenta en uno hasta el máximo configurado. El mínimo es uno. En TZ y DMVR se mide el tiempo hasta consumir la respuesta, incluido el trabajo cooperativo. SAO usa la duración del envío completo al ser asíncrono. Es una heurística de latencia, no una medición del beneficio neto.
- **8.4 · Referencias compartidas.** En la ruta de subgrupos, preanálisis y TZ usan el mismo dispositivo Vulkan y el shader TZ accede a un descriptor adicional. Se exige coincidencia de imagen, dirección, dimensiones y ventana, sin cargas pendientes. La referencia queda protegida hasta la señal de finalización. Si falla alguna condición se usan las ventanas residentes o la caché de filas. Los bytes de ventanas compartidas representan el área consultada y pueden incluir solapamientos.
- **8.5 · Cuadrículas completas.** Las cuadrículas rectangulares elegibles se evalúan completas en Vulkan, con varios trabajos por envío cuando coinciden. El orden de desempate se conserva. Las etapas dependientes de diamante, estrella, refinamiento subpíxel y decisión final siguen en la CPU.
- **9.0 · Integración.** La interfaz parte de una cuota de ocho por imagen para cada una de las tres operaciones internas. Con cuota positiva se intenta el preanálisis en imágenes inter con POC múltiplo de cuatro. En el valor 0 se permite toda llamada elegible y se intenta analizar cada imagen inter. La disponibilidad de referencias y de la cola puede limitar el trabajo. El motor usa shaders de cómputo, sin NVENC.

## Actividad en un minuto

| Escena | Envíos v8 → v9 | Referencia compartida / TZ | TZ con espera | DMVR listos / paquetes | Tareas de filtrado durante la espera |
|---|---:|---:|---:|---:|---:|
| Thunderbolts | 44.667 → 3882 | 372 / 1391 | 1391 | 0 / 1405 | 1799 |
| Shang-Chi | 50.337 → 4136 | 176 / 1454 | 1454 | 0 / 1405 | 1281 |

En ambas escenas, la cuota de TZ, DMVR y SAO bajó de ocho a una por imagen. El preanálisis hizo 360 envíos por escena. De las 1.454 cuadrículas TZ en 4K, 176 accedieron a referencias del preanálisis. La cola ayudó a ejecutar 1.281 tareas de filtrado, pero ninguna respuesta DMVR estuvo lista al llegar al punto de consumo y todas las cuadrículas TZ necesitaron esperar. La mejora frente a la versión anterior se obtuvo con menos envíos y más trabajo en SIMD. El ahorro de tiempo no demuestra que Vulkan supere por sí solo a la CPU.

Los envíos incluyen preanálisis, TZ, DMVR y SAO. La versión 8 se midió anteriormente con cuota fija de 16 y mayor frecuencia de preanálisis. La diferencia de velocidad también refleja el trabajo que vuelve a SIMD. Las tareas de filtrado se cuentan por fase ejecutada mientras se esperaba, sin garantizar una coincidencia temporal exacta con la ejecución de un shader.

## Etapas aisladas

Prueba de 96 fotogramas de Thunderbolts. Cada fila usa su propia referencia SIMD.

| Etapa Vulkan | SIMD | Híbrido | Envíos | Tiempo de shaders |
|---|---:|---:|---:|---:|
| TZ | 3,835 s | 3,882 s | 127 | 1,17 ms |
| DMVR | 3,865 s | 3,915 s | 119 | 0,24 ms |
| SAO | 3,873 s | 3,910 s | 126 | 0,24 ms |
| Preanálisis | 3,836 s | 3,982 s | 24 | 16,47 ms |
| Todas | 3,822 s | 3,969 s | 396 | 18,61 ms |

En esta muestra ninguna etapa aislada consiguió reducir el tiempo total. El tiempo de GPU excluye la preparación de datos en CPU, la espera de las colas y la lectura de resultados.

## Control sin cuota

| Escena corta de 24 fotogramas | V8 sin cuota | V9 sin cuota | V9 adaptativa |
|---|---:|---:|---:|
| Thunderbolts | 4,121 s | 3,840 s | 1,540 s |
| Shang-Chi | 18,691 s | 16,421 s | 5,153 s |

La prueba sin cuota mantiene los criterios de elegibilidad y cambia también el tamaño de la cuadrícula enviada. El control comprueba el efecto de ampliar la carga, sin aislar por sí solo cada optimización. Las pasadas de auditoría se miden aparte. Verificaron 148.898 candidatos, resultados y muestras de los mapas en total, sin diferencias.

## Repetir en PowerShell

Usa directorios o nombres de salida nuevos. El script rechaza un destino existente.

```powershell
.\adaptativo.ps1 -Entrada .\pelicula.mkv -Directorio .\minuto -Inicio 1920 -Segundos 60
.\adaptativo.ps1 -Entrada .\pelicula.mkv -Directorio .\etapas -Inicio 1800 -Segundos 4 -Etapas 1,2,4,8,15
.\vulkanvvc.exe pelicula.mkv prueba.mkv --modo comparar --adaptativo 8 --auditar-directo --inicio 1920 --segundos 1 --hilos 8 --qp 30 --sin-perfil
.\vulkanvvc.exe pelicula.mkv libre.mkv --modo comparar --adaptativo 0 --inicio 1920 --segundos 1 --hilos 8 --qp 30 --sin-perfil
```

Thunderbolts comienza en el segundo 1800 y Shang-Chi en el 1920. Para ejecutar sólo la ruta híbrida, usa `--modo vulkan`. Los contadores quedan en adaptive, continuous, gpu, field, tz_gpu, overlap y filters del JSON.
