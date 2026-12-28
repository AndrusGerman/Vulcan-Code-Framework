# SVT-AV2 · Windows x64

La rama experimental incorpora [los perfiles Vulkan y las mediciones de rendimiento](../../docs/av2-gpu.md) por línea de comandos. Para conservar la salida binaria de SVT con entradas de diez bits y preset 5, prueba `--modo auditar-gdf` y después `--modo gdf`.

La compilación personalizada de FFmpeg contiene el codificador libsvtav2. El adaptador de archivos usa las bibliotecas compartidas de FFmpeg para decodificar y entrega vídeo planar a diez bits al proceso de SVT-AV2 por una tubería. No escribe archivos YUV temporales. Mueve el IVF al nombre de destino sólo si la entrada se procesó por completo, el proceso terminó correctamente y la cabecera es DKIF/AV02.

```powershell
./bin/vkcf.exe --codec av2 entrada.mkv prueba.ivf --inicio 0 --segundos 4 --preset 5 --crf 100 --lp 3
./bin/vkcf-ffmpeg.exe -i entrada.mkv -t 4 -c:v libsvtav2 -preset 5 -crf 100 -an otra.ivf
```

En el ZIP, omite bin/. La CLI de VKCF admite SDR y PQ BT.2020 de rango limitado con cadencia constante y dimensiones pares. El archivo IVF contiene únicamente vídeo. Para PQ, la CLI escribe la descripción de color y transmite los metadatos estáticos de masterización y luz disponibles en la pista de entrada. La ruta directa de FFmpeg admite los formatos presentes en su compilación limitada. Para películas AV1 utiliza la CLI de VKCF, que conserva el decodificador de la distribución completa.

- Elige un destino nuevo. El valor predeterminado de --segundos es 4. Con 0 se continúa hasta el final.
- El preset va de 0 a 5. La velocidad más alta de esta versión corresponde a 5. Los parámetros --crf y --qp admiten índices de 0 a 255. --lp selecciona el nivel de paralelismo de SVT entre 0 y 6.
- La API de archivos acepta codec="av2", backend VKCF_CPU, VKCF_AV2_HME o VKCF_AV2_AUTO y salida .ivf. Admite QP de 0 a 255 para AV2 y usa el mínimo entre threads y 6 como nivel de paralelismo. Para CRF utiliza la CLI.
- En CPU usa SIMD. Con --modo vulkan delega las ventanas jerárquicas compatibles en Vulkan Compute. --modo auditar compara esos costes y vectores, conserva el resultado SIMD y rechaza la publicación del vídeo si detecta discrepancias. --modo auto calibra por tamaño. --perfil guarda un JSON junto al IVF. --vk-direct afecta a la preparación de entrada.
- El soporte de AV2 aparece en --codecs si se encuentra vkcf-ffmpeg.exe al lado de la DLL. Studio permite cambiar de códec. La API de fotogramas de esta versión devuelve exclusivamente paquetes H.266.

El repositorio conserva las fuentes de [SVT-AV2](https://github.com/AOMediaCodec/SVT-AV2/tree/ccf93dd74c642744a0363e5f1758af1d5dc12099) y sus tres parches para FFmpeg n9.0, junto con LICENSE.md y PATENTS. Para validar la imagen decodificada utiliza avmdec. El número de paquetes IVF puede diferir del de fotogramas mostrados.
