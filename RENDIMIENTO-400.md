# Studio 4.0.0 · CTU y búsqueda fraccionaria

## Resultado local

Ryzen 9 8940HX y RTX 5070 Laptop. Dos cortes de 48 fotogramas AV1 4K HDR10 de Shang-Chi. Se usaron NVDEC, 8 hilos, un límite de 4 imágenes concurrentes, VVenC faster a QP 30 y dos rondas con el orden invertido. Las medianas incluyen la entrada y el codificador, excluyen el multiplexado y la verificación. Las pruebas de velocidad no incluyen auditoría exhaustiva.

| Inicio | CPU SIMD | Híbrido CTU + MCTF | Tiempo adicional |
|---|---:|---:|---:|
| 32 min | 8,790 s | 8,962 s | 1,96 % |
| 60 min | 6,506 s | 6,568 s | 0,95 % |

Cada corte produjo el mismo flujo H.266 en las cuatro pasadas. Se planificaron 97.920 CTU en cada pasada híbrida y se observaron hasta cuatro imágenes activas. Las mediciones cortas y las variaciones de carga y temperatura no permiten predecir el tiempo de una película completa. CPU optimizada sigue siendo la opción inicial.

## Dónde interviene la GPU

- **3.1** Al empezar una CTU, el planificador limita las búsquedas que pueden acaparar las primeras regiones de cada imagen.
- **3.2** Cada solicitud TZ conserva sus referencias hasta consumir el resultado. La auditoría usa el intervalo para calcular el resultado independiente SIMD. Los refinamientos que necesitan el ganador todavía esperan.
- **3.3** El shader de movimiento fraccionario procesa los candidatos de luminancia de MCTF en paralelo, aplica dos filtros con redondeo y recorte a diez bits y calcula el error cuadrático. La CPU respeta el orden de desempate. La búsqueda fraccionaria general de VVenC continúa en CPU.
- **3.4** Las transformadas elegibles calculan también las magnitudes de precuantización en el mismo shader. VVenC puede reutilizar la decisión de si hace falta optimizar la cuantización. La optimización final de tasa y distorsión, cuantización dependiente y codificación entrópica siguen en CPU.
- **3.5** Se controla el límite de paralelismo nativo de VVenC. Los límites exploratorios de seis y ocho imágenes alcanzaron un pico de cinco en el primer corte y tardaron más que el límite de cuatro. Fueron pruebas de una ronda durante el desarrollo.
- **4.0** Se preparan las colas de filtros y TZ mientras se abre el vídeo. Se agrupan retículas de distinto tamaño y se ajusta por coste qué operaciones siguen en GPU. Ajuste RTX compara siete perfiles, incluido el híbrido nuevo.

## Comprobaciones

En la auditoría separada del minuto 60 se verificaron 231.868 candidatos TZ, 1.024 costes fraccionarios y 40.960 niveles de precuantización con cero diferencias. VVenC reutilizó 437 veces la decisión selectiva. Ese contador mide consultas y puede haber varias por bloque. Durante la prueba de velocidad hubo 32 y 34 consultas reutilizadas en las dos rondas del minuto 60. El minuto 32 omitió la precuantización sin uso.

Los sondeos de los bloques fraccionarios pequeños favorecieron a la CPU en ambos cortes. El tiempo de GPU medido desde el host incluye preparar datos, enviar, esperar y leer. El siguiente experimento útil sería conservar las ventanas de referencia en el dispositivo y agrupar varias retículas antes de medir de nuevo el coste completo.

## Reproducción desde PowerShell

Usa un destino nuevo por ejecución. Cambia 1920 por 3600 para el segundo corte.

```powershell
.\vulkanvvc.exe entrada.mkv resultado.mkv --inicio 1920 --segundos 2 --nvdec --qp 30 --sin-perfil --hilos 8 --flujo --tz-min 128 --tz-limite 0 --tz-imagen 32 --tz-jerarquia --modo comparar --subpel 128 --tr8 128 --tr16 128 --fusion --cuadros 4 --dinamico --repetir 2
.\vulkanvvc.exe entrada.mkv auditoria.mkv --inicio 3600 --segundos 2 --nvdec --qp 30 --sin-perfil --hilos 8 --flujo --tz-min 128 --tz-limite 0 --tz-imagen 32 --tz-jerarquia --modo comparar --subpel 128 --tr8 128 --tr16 128 --fusion --cuadros 4 --auditar-filtros --auditar-tz
```
