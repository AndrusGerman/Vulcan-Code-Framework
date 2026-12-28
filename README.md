# Vulcan Code Framework (VKCF)

**Windows x64 · 2.0.0-preview · VVC/H.266 y AV2 · API C con ABI 1**

VKCF convierte vídeo desde Studio, PowerShell, FFmpeg o una aplicación propia. Combina la CPU y Vulkan Compute para acelerar partes de la codificación. Puedes elegir el perfil de ejecución y comprobar en el informe qué trabajo asumió la GPU.

[Primeros pasos](#primeros-pasos) · [Rendimiento](#rendimiento-y-calidad) · [API C](#usar-la-biblioteca) · [Compilación](#compilar-y-comprobar) · [Licencia](#licencia-y-componentes-de-terceros)

| Quiero… | Perfil en Studio | Resultado |
| --- | --- | --- |
| Convertir a H.266 con VVenC y Vulkan | VVC → RD 30 · Doble cola | Archivo MKV |
| Probar AV2 y dejar que el motor elija entre CPU y GPU | SVT-AV2 → Automática | Vídeo IVF sin audio |
| Comparar las búsquedas de movimiento de AV2 | SVT-AV2 → Auditar GPU y CPU | Vídeo IVF con decisiones SIMD e informe de diferencias |

## Primeros pasos

Con el paquete portátil, extrae el ZIP completo y abre **VKCF-Studio.exe**. Si has compilado el repositorio, abre **Abrir Studio.cmd**. El perfil inicial de VVC usa la CPU. Para probar la GPU, elige **RD 30 · Doble cola**, selecciona un vídeo y usa un nombre de salida nuevo.

### Desde PowerShell

Ejecuta estos ejemplos desde la raíz del repositorio compilado. En el paquete portátil sustituye `./bin/` por `./`. Cambia los nombres de entrada por tus archivos y elige un destino distinto para cada prueba.

```powershell
./bin/vkcf.exe --version
./bin/vkcf.exe --codecs
```

**VVC con Vulkan.** Este ejemplo procesa el primer minuto con los parámetros del banco RD30.

```powershell
./bin/vkcf.exe --codec vvc entrada.mkv salida.mkv --modo vulkan --rd30 --flujo --inicio 0 --segundos 60 --hilos 8 --qp 30 --preset faster --sin-perfil
```

Para comparar con CPU SIMD, cambia a `--modo cpu`, quita `--rd30` y conserva el mismo intervalo, preset, QP y número de hilos. Para procesar el vídeo hasta el final, usa `--segundos 0`. La CLI también acepta `h266` como alias de `vvc`.

**AV2 automático.** Elige un vídeo SDR con frecuencia de fotogramas constante y dimensiones pares. La opción `--perfil` guarda las mediciones en JSON.

```powershell
./bin/vkcf.exe --codec av2 entrada-sdr.mkv salida.ivf --segundos 4 --preset 5 --crf 100 --modo auto --perfil
```

### Desde FFmpeg

La compilación personalizada `vkcf-ffmpeg.exe` incluye `libvkcf_vvc` y `libsvtav2`. Este ejemplo genera un patrón de prueba de cuatro segundos sin necesitar un archivo de entrada.

```powershell
./bin/vkcf-ffmpeg.exe -hide_banner -encoders | Select-String 'vkcf|svtav2'
./bin/vkcf-ffmpeg.exe -f lavfi -i "testsrc2=size=528x304:rate=24:duration=4" -c:v libvkcf_vvc -vkcf_gpu 1 -vkcf_qp 30 salida-ffmpeg.mkv
```

Mantén juntos los ejecutables y las DLL. La distribución compartida de `ffmpeg.exe` y `ffprobe.exe` se usa para leer formatos, medir calidad y comprobar las pistas. Consulta la [integración de FFmpeg](integrations/ffmpeg/README.md).

## Qué hace la GPU

- **VVC.** El perfil RD30, heredado de VulkanVVC, usa Vulkan para movimiento, reconstrucción y filtros compatibles. VVenC coordina las decisiones de codificación y ejecuta la codificación de entropía en la CPU. El rendimiento incluye las políticas de búsqueda y particionado del perfil.
- **AV2.** Vulkan evalúa candidatos en la búsqueda jerárquica de movimiento (HME) de SVT-AV2. El modo automático mide el coste por tamaño y puede quedarse en SIMD durante toda la sesión. En auditoría, VKCF compara el coste y el vector de ambos motores y conserva la decisión de CPU. Consulta los [límites de AV2](codecs/av2/README.md).
- **Entrada de vídeo.** En los formatos compatibles, `--vk-direct` importa imágenes de Vulkan Video y prepara los planos en GPU. Los codificadores todavía requieren planos accesibles desde la CPU.

## Rendimiento y calidad

En la [prueba histórica de VKCF 1.1.0-rc1](docs/validacion-1.1.md), el perfil VVC RD30 procesó un fragmento 4K de 1.439 fotogramas a **12,03 fps** de media ponderada. Frente a CPU SIMD, la velocidad aumentó un **100,50 %**, el VMAF bajó **0,687 puntos** y la pista ocupó un **3,17 % menos**. El resultado corresponde a ese fragmento y a esa versión. La vista previa 2.0 y AV2 requieren mediciones propias.

Para interpretar una ejecución de VVC, revisa en el JSON `backend`, `fallback25` y `runs[-1].rd28.errors`. En el control de CPU comprueba que `runs[-1].mode` sea `cpu`. En AV2, `gpu_consumed` cuenta las respuestas de GPU que sustituyeron búsquedas de CPU. En auditoría verifica que `audited` sea mayor que cero antes de interpretar `mismatches`. La [guía de la versión 2.0](docs/v2.md) explica los contadores y cómo repetir las pruebas.

## Usar la biblioteca

La aplicación incluye `vkcf.dll`, `vkcf.lib` y `include/vkcf/vkcf.h`. La API de archivos recibe rutas UTF-8, requiere mantener las cadenas válidas hasta que la función retorne y devuelve un código de estado. Las estructuras se inicializan con su tamaño. En la API de archivos se admite un trabajo síncrono por proceso. Los trabajos concurrentes reciben `VKCF_BUSY`. El host debe conservar la DLL y las dependencias de FFmpeg en la ruta de carga durante la sesión. Distribuye el directorio completo para conservar la CLI que sirve a Studio y a los segmentos.

Para compilar el ejemplo, abre PowerShell con el entorno de desarrollo MSVC x64 en la raíz del SDK.

```powershell
cmake -G Ninja -S examples/encode -B build/example "-DVKCF_DIR=$PWD/cmake" -DCMAKE_BUILD_TYPE=Release
cmake --build build/example
ctest --test-dir build/example --output-on-failure
$env:Path = "$PWD/bin;$PWD;" + $env:Path
./build/example/encode.exe entrada.mkv ejemplo.mkv
```

El ejemplo procesa cuatro segundos. La API por fotogramas de VVC se expone en `include/vkcf/frames.h` y permite múltiples sesiones a la vez. Para analizar lotes de bloques 8×8, usa `include/vkcf/blocks.h`. La [guía de análisis](docs/v2.md) detalla las operaciones disponibles.

## Compilar y comprobar

Se requieren Visual Studio 2022 con C++ x64, CMake 3.22 o posterior, Ninja, PowerShell 7, Vulkan SDK con glslc y un controlador Vulkan compatible. El repositorio incluye el archivo fuente de VVenC. Al restaurar verifica el SHA-256 de FFmpeg. La carpeta instalada ya contiene esa dependencia. Para marcadores NVTX opcionales define VVC_NVTX_INCLUDE antes de compilar.

```powershell
if (!(Test-Path ffmpeg)) { pwsh -File restore.ps1 }
pwsh -File build.ps1
# Para reconstruir también el complemento multicódec con las herramientas en PATH
pwsh -File build-ffmpeg.ps1
pwsh -File tests/multicodec.ps1 -Directorio build/formatos
pwsh -File tests/smoke.ps1 -Directorio build/prueba
pwsh -File tests/diagnostico30.ps1 -Directorio build/validacion
```

La compilación de FFmpeg utiliza Git para Windows, GNU Make de MSYS2 y NASM 2.16.03. Si no están en PATH, indica los directorios con `-MakeDir` y `-NasmDir`. El script requiere un subdirectorio build/companion nuevo. No hace falta compilar para utilizar los binarios instalados.

Usa directorios nuevos por prueba. El diagnóstico adicional requiere las capas de validación del SDK. El siguiente banco compara un minuto de vídeo con el ejecutable original de VulkanVVC.

```powershell
pwsh -File benchmarks/paridad.ps1 -Original "../VulkanVVC/bin/vulkanvvc.exe" -Entrada entrada.mkv -Inicio 1920 -Segundos 60 -Rondas 2 -Directorio build/banco
```

El banco calcula fotogramas totales divididos por tiempo acumulado de codificación. Exige al menos +98,70 % frente a CPU para esta prueba 4K. `-Estricto -ExigirIdentidad` fija la prioridad de trabajos y verifica todas las pistas Vulkan. Puede cambiar el rendimiento. `-ProbarPool` añade la variante experimental de reinicio de grupos solo para UHD. En el ZIP los scripts están en la raíz. `banco30.ps1 -Calidad` compara CPU, RD29 y RD30 con VMAF, PSNR y SSIM.

## Estructura

| Directorio | Responsabilidad |
| --- | --- |
| core | Registro, dispositivo Vulkan, planificación, diagnóstico y perfilador |
| compute y shaders | Movimiento, filtros, transformadas, reconstrucción y MCTF |
| codecs/vvc | Adaptador VVC, control de conversión, RD30 y parches a VVenC |
| codecs/av2 | Integración de SVT-AV2, búsqueda jerárquica y salida IVF |
| integrations/ffmpeg | Entrada, decodificación, formato de píxeles y multiplexado |
| apps | CLI pequeña y la interfaz Win32 de Studio |
| include y examples | ABI C y cliente de ejemplo |
| tests y benchmarks | Caché, ABI, interoperabilidad, calidad, rendimiento y validación |
| third_party y cmake | Fuentes externas fijadas y preparación en build/generated |

El registro incluye VVC y AV2. La disponibilidad de AV2 depende de vkcf-ffmpeg.exe. Todavía hay estado global y componentes de cálculo ligados a VVenC. Esta entrega separa consumidores y motor manteniendo el camino de ejecución. Los documentos y bancos de `history` corresponden a versiones antiguas y conservan sus nombres y rutas originales. Para reconstruir aquellas versiones usa sus etiquetas Git en otra copia.

## Licencia y componentes de terceros

El código original de VKCF se ofrece bajo [BSD-3-Clause-Clear](LICENSE), salvo los archivos que indiquen otra licencia. Puedes usarlo, modificarlo y redistribuirlo, incluso en productos comerciales, si cumples las condiciones de conservación de avisos y de uso de nombres. La licencia de VKCF excluye expresamente la concesión de derechos de patente. [Ficha de SPDX](https://spdx.org/licenses/BSD-3-Clause-Clear.html)

Las dependencias y el código derivado de ellas conservan sus condiciones. Esta tabla identifica los textos principales de la distribución actual.

| Componente | Licencia o condiciones | En el repositorio | En el ZIP |
| --- | --- | --- | --- |
| VKCF, código propio | BSD-3-Clause-Clear | `LICENSE` | `LICENSE` |
| VVenC | BSD-3-Clause-Clear | `third_party/vvenc/LICENSE-VVenC.txt` | `LICENSE-VVenC.txt` |
| SVT-AV2 | BSD-3-Clause-Clear y términos de patentes de AOMedia | `third_party/av2/LICENSE.md` y `third_party/av2/PATENTS` | `LICENSE-SVT-AV2.md` y `PATENTS-SVT-AV2.txt` |
| FFmpeg 9.0 personalizado y adaptador `integrations/ffmpeg/libvkcf_vvc.c` | LGPL-2.1-or-later | `third_party/ffmpeg/COPYING.LGPLv2.1` | `LICENSE-FFmpeg-9.txt` |
| FFmpeg compartido restaurado por `restore.ps1` | LGPL-3.0-or-later | `ffmpeg/LICENSE.txt` tras restaurar | `LICENSE-FFmpeg.txt` y texto de GPLv3 en `licenses/ffmpeg-9.0/` |

El paquete también incluye avisos de componentes internos de VVenC y SVT-AV2 en `licenses/`. Revisa los encabezados de cada archivo y los [términos de patentes de AOMedia](https://aomedia.org/license/patent-license/) para el uso previsto.

Antes de redistribuir binarios, identifica las compilaciones que incluyes y prepara el código fuente correspondiente, los cambios y los materiales necesarios para volver a enlazar los componentes cuando proceda. La compilación personalizada enlaza bibliotecas de FFmpeg de forma estática. Consulta la [guía de distribución de FFmpeg](https://ffmpeg.org/legal.html).
