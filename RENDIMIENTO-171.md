# VulkanVVC Studio 17.1.0-rc1

Balance conserva los ajustes y la calidad de 17.0 en las escenas probadas. Los cambios afectan a la planificación, la lectura de los mapas de Vulkan y el refinamiento del movimiento. Studio mantiene el modo de CPU como opción inicial. Elige Balance N2 para replicar la prueba de 1080p y N3 para la de 4K.

## Mediciones

En cada caso se usan los mismos fotogramas, decodificador libdav1d, ocho hilos, VVenC faster y QP 30. Se prueba Thunderbolts desde 1800 s y Shang-Chi desde 1920 s con una RTX 5070 Laptop. Los cortes cortos son de 20 y 10 segundos respectivamente. La referencia 17.0 corresponde a la etiqueta v17.0.0-rc1.

Los FPS sin inicio se calculan con los fotogramas totales divididos por la suma del tiempo de conversión menos la preparación inicial de cada pasada. Se mantienen la lectura, el vaciado del codificador y la escritura del flujo. La unión al contenedor final queda fuera de ambos cronómetros. En los cortes cortos se midieron dos pasadas por compilación. En los de un minuto se comparó una pasada nueva con las dos pasadas de un minuto guardadas en 17.0. Los modos comparados produjeron flujos VVC idénticos para cada corte. Los controles de 17.0 son anteriores a las mediciones de la candidata final y las diferencias pequeñas pueden reflejar variación del equipo.

| Escena | FPS 17.0 | FPS 17.1 | Cambio |
|---|---:|---:|---:|
| Thunderbolts · 1080p · 480 cuadros | 51,10 | 51,87 | +1,51 % |
| Thunderbolts · 1080p · 1439 cuadros | 50,97 | 51,53 | +1,09 % |
| Shang-Chi · 4K · 240 cuadros | 8,70 | 10,43 | +19,96 % |
| Shang-Chi · 4K · 1439 cuadros | 8,35 | 9,86 | +17,99 % |

Frente a los controles guardados de CPU regional con SIMD (CPUHDB y CPU4KB), el cambio sin inicio fue del +35,89 % en HD y del +55,25 % en 4K. Con el inicio incluido fue del +34,64 % y +54,96 %, respectivamente. Los controles de CPU usaron 37,92 y 6,35 FPS sin inicio. Esta comparación incluye los cambios de herramientas de Balance 17.

La coincidencia SHA-256 del flujo VVC con las pruebas de 17.0 permite conservar sus medidas de calidad para esas dos escenas. Frente a CPU, la pérdida fue de 0,618 puntos VMAF en HD y 0,821 en 4K, con un cambio de tamaño de −3,45 % y −1,24 %. No se recalculó VMAF ni se ensayó una película completa en esta iteración. La señal HDR se midió sin conversión de tono y la cifra de 4K es orientativa.

## Perfil interno

Una pasada adicional por versión en cada corte corto. El cronometraje por función introduce coste y no se mezcla con las pruebas de velocidad. La columna CTU mide las llamadas a xProcessCtuTask, incluidas las consultas de disponibilidad. Los tiempos de hilo pueden solaparse.

| Escena | Llamadas CTU | Tiempo CTU | Tiempo DMVR | Bytes de mapas leídos |
|---|---:|---:|---:|---:|
| Thunderbolts · 1080p | 101,48 → 25,11 M | -46,84 % | -5,74 % | -87,47 % |
| Shang-Chi · 4K | 97,86 → 18,23 M | -42,19 % | +0,54 % | -87,45 % |

El planificador conserva una cota de la prioridad más urgente tras recorrer la cola completa. El registro incluye tareas en ejecución y caduca al publicar nuevos trabajos. Los hilos pueden terminar el recorrido al encontrar una tarea válida de esa prioridad. También se recuerdan dependencias de CTU aún bloqueadas. Un cambio del vecino invalida la consulta. Las coincidencias entre claves solo causan verificaciones adicionales. Antes de dormir el hilo vuelve a comprobar la cola sin usar esas pistas.

El shader calcula SAD en filas pares mientras transforma el residuo para SATD. Combina las dos referencias y devuelve un vector y una clase en 16 bits. El ahorro del 87 % se refiere a los mapas leídos por la CPU. No incluye las subidas de planos ni el tráfico interno del shader.

En CPU se leen directamente las referencias de 10 bits con vectores enteros y paso compatible. Si todos los subbloques usan la misma predicción entera sin corrección óptica, ponderación ni recorte, SSE2 puede calcular el promedio final sin crear dos predicciones temporales. El resto sigue por los filtros habituales. El perfil de DMVR mostró una reducción en HD y un pequeño aumento en 4K. La mejora principal en 4K se observó al acortar los recorridos de la cola.

La auditoría de 96 fotogramas de HD contrastó 6.080 resultados de movimiento y verificó contra la ruta original 301.061.472 muestras de referencia y 96.903.680 promedios. Los controles se aplican con --auditar17. Se mantienen en CPU la toma de decisiones final de VVenC y la codificación de entropía.

## Repetir las pruebas

En PowerShell 7, descomprime cada compilación en una carpeta diferente. Usa una carpeta de salida nueva para cada prueba. Los dos ejecutables deben conservar sus DLL. Desde la carpeta de 17.1 se puede ejecutar lo siguiente.

```powershell
.\comparar171.ps1 -Anterior ..\v17\vulkanvvc.exe -Entrada escena.mkv -Directorio pruebaAB -Inicio 1920 -Segundos 10 -Nivel 3 -Rondas 2 -Perfilar
.\balance17.ps1 -Entrada escena.mkv -Directorio pruebaCPU -Inicio 1920 -Segundos 60 -Nivel 3 -Rondas 2 -Auditar
```

comparar171.ps1 alterna las versiones y detiene la prueba si difieren el SHA-256 del vídeo, el decodificador o el número de cuadros. Produce tiempos.csv y opcionalmente etapas.csv. balance17.ps1 compara con CPU regional, mide VMAF, PSNR y SSIM, y muestra por separado el cumplimiento de las metas con y sin arranque. Los informes JSON añaden steady_ms y steady_fps. Rendimiento171.csv recoge las mediciones principales. Las columnas de etapas solo son relevantes en filas con perfil activo.
