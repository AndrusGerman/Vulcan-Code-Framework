# VulkanVVC Studio 7.2.0 · Lotes CPU y Vulkan

En Studio elige **Comparar lotes** para probar una escena. Para convertir una película completa, CPU optimizada sigue siendo la opción más rápida de las medidas. El motor experimental usa shaders de cómputo Vulkan en la RTX 5070 Laptop. No usa NVENC.

## Mediciones locales

| Escena | CPU SIMD | Directo 7.1 | Lotes 7.2 | Envíos 7.1 → 7.2 | Aceleración frente a Directo |
|---|---:|---:|---:|---:|---:|
| Thunderbolts · 1080p · 30:00 | 1,486 s | 13,585 s | 4,015 s | 120.642 → 31.387 | 3,38× |
| Shang-Chi · 2160p · 32:00 | 5,070 s | 57,025 s | 16,111 s | 506.810 → 137.934 | 3,54× |

Cada fila mide una pasada de 24 fotogramas, QP 30, ocho hilos, sin perfilado ni auditoría. Se usa wall_ms de cada ruta, sin sumar la otra pasada de comparación. Directo procede de los informes locales previos sin límite. Cada escena dio el mismo SHA-256 del flujo VVC en SIMD, Directo, Lotes y Lotes auditado. Las dos auditorías de Lotes comprobaron 135.147.880 candidatos y valores en total. La muestra es corta y no demuestra rendimiento sostenido. Lotes cambia también el reparto de trabajo entre CPU y GPU, así que la aceleración incluye el efecto de reservar cálculos pequeños a SIMD.

## Cómo se ejecuta

- **TZ** divide cuadrículas de al menos 8 × 8 con 131.072 o más comparaciones estimadas de píxeles. El hilo calcula las primeras filas mientras Vulkan procesa las demás. Se conserva el orden de desempate. Las fases que dependen del ganador esperan su resultado.
- **DMVR** prepara el coste central y las ventanas de la parte final de unidades con 16 a 64 subbloques. Vulkan evalúa 25 posiciones y devuelve el ganador entero por subbloque elegible. La CPU resuelve el primer cuarto y consume el lote al llegar al primer resultado necesario.
- **SAO** conserva la reconstrucción previa al filtro y agrupa los componentes por CTU. Al entregar las estadísticas a Vulkan, la tarea cede el hilo al planificador. El hilo disponible puede trabajar en otra región. Al completarse el envío se despierta al planificador para decidir los parámetros con los resultados.
- Un trabajador agrupa paquetes del mismo tipo hasta 256 trabajos de filtro por envío. Los máximos observados fueron 74 y 84. TZ conserva sus propias colas.

## Qué queda por resolver

En 4K se reanudaron las 48.960 CTU SAO suspendidas. En DMVR, ninguno de los 78.770 paquetes estaba listo al primer consumo. El primer cuarto en CPU aporta poco trabajo para cubrir la latencia. El siguiente experimento debería adelantar ventanas de varias unidades antes de entrar en DMVR o permitir que el trabajador ejecute otra tarea segura al esperar. TZ todavía aporta 78.491 envíos de los 137.934. Los tiempos de espera por trabajador se solapan y no se suman al tiempo de pared.

## Repetir la prueba

Desde la carpeta del ejecutable, usa destinos nuevos en cada pasada.

```powershell
.\vulkanvvc.exe entrada.mkv prueba.mkv --modo comparar --lotes 0 --inicio 1920 --segundos 1 --qp 30 --hilos 8 --sin-perfil
.\vulkanvvc.exe entrada.mkv auditada.mkv --modo comparar --lotes 0 --auditar-directo --inicio 1920 --segundos 1 --qp 30 --hilos 8 --sin-perfil
```

Con --modo vulkan se ejecuta únicamente la ruta híbrida. El argumento 0 permite todos los trabajos elegibles. Un entero positivo limita los trabajos de cada tipo. El JSON de salida incluye overlap, tz_gpu y filters. Lotes720.csv resume las mediciones sin auditoría y añade en Checked el total de la pasada auditada de cada escena. hd corresponde a Thunderbolts y uhd a Shang-Chi.
