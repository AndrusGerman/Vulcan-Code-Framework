# SVT-AV2 · Windows x64

La compilación personalizada de FFmpeg contiene el codificador libsvtav2. El adaptador de archivos usa las bibliotecas compartidas de FFmpeg para decodificar y entrega vídeo planar a diez bits al proceso de SVT-AV2 por una tubería. No escribe archivos YUV temporales. Mueve el IVF al nombre de destino sólo si la entrada se procesó por completo, el proceso terminó correctamente y la cabecera es DKIF/AV02.

```powershell
./bin/vkcf.exe --codec av2 entrada.mkv prueba.ivf --inicio 0 --segundos 4 --preset 5 --crf 100 --lp 3
./bin/vkcf-ffmpeg.exe -i entrada.mkv -t 4 -c:v libsvtav2 -preset 5 -crf 100 -an otra.ivf
```

En el ZIP, omite bin/. La CLI de VKCF admite SDR de cadencia constante y dimensiones pares. El archivo IVF contiene únicamente vídeo. La ruta directa de FFmpeg admite los formatos presentes en su compilación limitada. Para películas AV1 utiliza la CLI de VKCF, que conserva el decodificador de la distribución completa.

- Elige un destino nuevo. El valor predeterminado de --segundos es 4. Con 0 se continúa hasta el final.
- El preset va de 0 a 5. La velocidad más alta de esta versión corresponde a 5. Los parámetros --crf y --qp admiten índices de 0 a 255. --lp selecciona el nivel de paralelismo de SVT entre 0 y 6.
- La API de archivo C acepta codec="av2", backend=VKCF_CPU y salida .ivf. Por compatibilidad con la ABI 1 admite QP de 0 a 63 y usa el mínimo entre threads y 6 como nivel de paralelismo. Para CRF utiliza la CLI.
- La codificación AV2 se ejecuta en CPU. La opción experimental --vk-direct sólo afecta la decodificación y preparación de la entrada. La aceleración de búsqueda de VVC no se aplica a SVT-AV2.
- El soporte de AV2 aparece en --codecs si se encuentra vkcf-ffmpeg.exe al lado de la DLL. Studio mantiene los perfiles VVC. La API de fotogramas de esta versión devuelve exclusivamente paquetes H.266.

El repositorio conserva las fuentes de [SVT-AV2](https://github.com/AOMediaCodec/SVT-AV2/tree/ccf93dd74c642744a0363e5f1758af1d5dc12099) y sus tres parches para FFmpeg n9.0, junto con LICENSE.md y PATENTS. Para validar la imagen decodificada utiliza avmdec. El número de paquetes IVF puede diferir del de fotogramas mostrados.
