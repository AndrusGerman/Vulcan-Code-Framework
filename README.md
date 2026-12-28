<picture>
  <source media="(max-width: 760px)" srcset="./docs/media/hero-mobile.svg">
  <img src="./docs/media/hero.svg" width="100%" alt="VKCF · Vulcan Code Framework · Vídeo VVC/H.266 y AV2 con Vulkan Compute">
</picture>

<p align="center">
  <strong>2.0.0-preview</strong> &nbsp; · &nbsp; Windows x64 &nbsp; · &nbsp; C++ &nbsp; · &nbsp; API C / ABI 1
</p>

<p align="center">
  <a href="#primeros-pasos">Inicio</a> &nbsp; · &nbsp;
  <a href="#rendimiento-y-calidad">Rendimiento</a> &nbsp; · &nbsp;
  <a href="#desde-ffmpeg">FFmpeg</a> &nbsp; · &nbsp;
  <a href="#usar-la-biblioteca">API C</a> &nbsp; · &nbsp;
  <a href="#compilar-y-comprobar">Compilación</a> &nbsp; · &nbsp;
  <a href="./LICENSE">Licencia</a>
</p>

**Vulcan Code Framework** combina CPU SIMD y Vulkan Compute para codificar vídeo en **VVC/H.266** y **AV2**. Desde Studio puedes convertir un fragmento, comparar perfiles y comprobar qué cálculos hizo la GPU. Para automatizar el proceso, usa PowerShell, FFmpeg o la API C.

## Primeros pasos

**Desde el código fuente**, [compila el proyecto](#compilar-y-comprobar) y abre `Abrir Studio.cmd`. **Con el paquete portátil**, extrae el ZIP completo y abre `VKCF-Studio.exe`. Elige un archivo de entrada y un destino nuevo para cada prueba.

| Objetivo | Perfil en Studio | Salida |
| --- | --- | --- |
| Codificar H.266 con Vulkan | VVC → **RD 30 · Doble cola** | MKV |
| Dejar que AV2 elija entre CPU y GPU | SVT-AV2 → **Automática** | IVF sin audio |
| Verificar los resultados de la GPU | SVT-AV2 → **Auditar GPU y CPU** | IVF e informe de diferencias |

El perfil inicial de VVC usa la CPU. Para probar **RD30** con los parámetros del banco 4K, selecciona un segmento, ocho hilos, preset `faster` y QP 30.

## Rendimiento y calidad

<picture>
  <source media="(max-width: 760px)" srcset="./docs/media/chart-mobile.svg">
  <img src="./docs/media/chart.svg" width="100%" alt="Prueba VVC 4K de VKCF 1.1.0-rc1 sobre 1.439 fotogramas. CPU SIMD 6,00 fps y RD30 con Vulkan 12,03 fps.">
</picture>

En este fragmento 4K, **RD30 duplicó la velocidad** frente a CPU SIMD. La pista de vídeo ocupó un **3,17 % menos** y la puntuación VMAF bajó **0,687 puntos**.

| Perfil | Velocidad | VMAF 4K |
| --- | ---: | ---: |
| CPU SIMD | 6,00 fps | 92,724 |
| CPU + Vulkan RD30 | 12,03 fps | 92,037 |

La prueba usó una RTX 5070 Laptop, ocho hilos y dos pasadas de RD30. Los resultados corresponden a **VVC en la versión 1.1.0-rc1**. La vista previa 2.0 y AV2 requieren mediciones propias.

[Metodología y límites](docs/validacion-1.1.md) · [Datos originales en CSV](benchmarks/results/v1.1-4k.csv) · [Repetir la prueba](#repetir-el-banco-4k)

## Convertir desde la terminal

Ejecuta estos ejemplos desde la raíz del repositorio compilado. En el paquete portátil sustituye `./bin/` por `./`. Cambia los nombres de entrada por tus archivos y elige un destino distinto para cada prueba.

```powershell
./bin/vkcf.exe --version
./bin/vkcf.exe --codecs
```

### VVC con Vulkan

Procesa el primer minuto con el perfil del banco 4K.

```powershell
./bin/vkcf.exe --codec vvc entrada.mkv salida.mkv --modo vulkan --rd30 --flujo `
  --inicio 0 --segundos 60 --hilos 8 --qp 30 --preset faster --sin-perfil
```

Para comparar con CPU SIMD, cambia a `--modo cpu`, quita `--rd30` y conserva el mismo intervalo, preset, QP y número de hilos. Para procesar el vídeo hasta el final, usa `--segundos 0`. La CLI también acepta `h266` como alias de `vvc`.

### AV2 automático

Elige un vídeo SDR con frecuencia de fotogramas constante y dimensiones pares. La opción `--perfil` guarda las mediciones en JSON.

```powershell
./bin/vkcf.exe --codec av2 entrada-sdr.mkv salida.ivf --segundos 4 `
  --preset 5 --crf 100 --modo auto --perfil
```

### Desde FFmpeg

La compilación personalizada `vkcf-ffmpeg.exe` incluye `libvkcf_vvc` y `libsvtav2`. Este ejemplo genera un patrón de prueba de cuatro segundos sin necesitar un archivo de entrada.

```powershell
./bin/vkcf-ffmpeg.exe -hide_banner -encoders | Select-String 'vkcf|svtav2'
./bin/vkcf-ffmpeg.exe -f lavfi -i "testsrc2=size=528x304:rate=24:duration=4" `
  -c:v libvkcf_vvc -vkcf_gpu 1 -vkcf_qp 30 salida-ffmpeg.mkv
```

Mantén juntos los ejecutables y las DLL. La distribución compartida de `ffmpeg.exe` y `ffprobe.exe` se usa para leer formatos, medir calidad y comprobar las pistas. Consulta la [integración de FFmpeg](integrations/ffmpeg/README.md).

## Qué hace la GPU

- **VVC.** El perfil RD30, heredado de VulkanVVC, usa Vulkan para movimiento, reconstrucción y filtros compatibles. VVenC coordina las decisiones de codificación y ejecuta la codificación de entropía en la CPU. El rendimiento incluye las políticas de búsqueda y particionado del perfil.
- **AV2.** Vulkan evalúa candidatos en la búsqueda jerárquica de movimiento (HME) de SVT-AV2. El modo automático mide el coste por tamaño y puede quedarse en SIMD durante toda la sesión. En auditoría, VKCF compara el coste y el vector de ambos motores y conserva la decisión de CPU. Consulta los [límites de AV2](codecs/av2/README.md).
- **Entrada de vídeo.** En los formatos compatibles, `--vk-direct` importa imágenes de Vulkan Video y prepara los planos en GPU. Los codificadores todavía requieren planos accesibles desde la CPU.

<details>
<summary><strong>Cómo comprobar si Vulkan hizo el trabajo</strong></summary>

Para interpretar una ejecución de VVC, revisa en el JSON `backend`, `fallback25` y `runs[-1].rd28.errors`. En el control de CPU comprueba que `runs[-1].mode` sea `cpu`. En AV2, `gpu_consumed` cuenta las respuestas de GPU que sustituyeron búsquedas de CPU. En auditoría verifica que `audited` sea mayor que cero antes de interpretar `mismatches`. La [guía de la versión 2.0](docs/v2.md) explica los contadores y cómo repetir las pruebas.

</details>

## Usar la biblioteca

| Cabecera | Uso |
| --- | --- |
| `include/vkcf/vkcf.h` | Convertir archivos con `vkcf_encode_file`. Un trabajo síncrono por proceso. |
| `include/vkcf/frames.h` | Enviar fotogramas VVC desde varias sesiones simultáneas. |
| `include/vkcf/blocks.h` | Analizar bloques 8×8 por lotes. [Operaciones disponibles](docs/v2.md). |

Inicializa cada estructura con su tamaño y mantén las rutas UTF-8 válidas hasta que retorne la llamada. Si ya hay un trabajo de archivo activo, el siguiente recibe `VKCF_BUSY`. Mantén `vkcf.dll`, la CLI y las DLL de FFmpeg accesibles durante toda la sesión.

<details>
<summary><strong>Compilar el cliente de ejemplo con MSVC, CMake y Ninja</strong></summary>

Para compilar el ejemplo, abre PowerShell con el entorno de desarrollo MSVC x64 en la raíz del SDK.

```powershell
cmake -G Ninja -S examples/encode -B build/example "-DVKCF_DIR=$PWD/cmake" -DCMAKE_BUILD_TYPE=Release
cmake --build build/example
ctest --test-dir build/example --output-on-failure
$env:Path = "$PWD/bin;$PWD;" + $env:Path
./build/example/encode.exe entrada.mkv ejemplo.mkv
```

El ejemplo enlaza con `vkcf.lib` y convierte cuatro segundos.

</details>

## Compilar y comprobar

Necesitas Visual Studio 2022 con C++ x64, CMake 3.22 o posterior, Ninja, PowerShell 7, Vulkan SDK con `glslc` y un controlador Vulkan compatible. Para activar los marcadores NVTX, define `VVC_NVTX_INCLUDE` antes de compilar.

```powershell
git clone https://github.com/AndrusGerman/Vulcan-Code-Framework.git
Set-Location Vulcan-Code-Framework
pwsh -File restore.ps1
pwsh -File build.ps1
./bin/vkcf.exe --codecs
```

Ejecuta `restore.ps1` una sola vez por copia del proyecto. Descarga FFmpeg compartido y verifica su SHA-256. Para habilitar **AV2 y el FFmpeg personalizado**, completa el paso siguiente.

<details>
<summary><strong>Compilar FFmpeg con libvkcf_vvc y libsvtav2</strong></summary>

La compilación usa Git para Windows, GNU Make de MSYS2 y NASM 2.16.03. Si las herramientas están fuera de `PATH`, indica los directorios con `-MakeDir` y `-NasmDir`. El script requiere un directorio `build/companion` nuevo.

```powershell
pwsh -File build-ffmpeg.ps1
./bin/vkcf.exe --codecs
```

</details>

<details>
<summary><strong>Comprobar los códecs y validar Vulkan</strong></summary>

Usa directorios nuevos para cada prueba. La prueba multicódec requiere el FFmpeg personalizado y el diagnóstico de Vulkan usa las capas de validación del SDK.

```powershell
pwsh -File tests/multicodec.ps1 -Directorio build/formatos
pwsh -File tests/smoke.ps1 -Directorio build/prueba
pwsh -File tests/diagnostico30.ps1 -Directorio build/validacion
```

En el ZIP, los scripts de prueba están en la raíz.

</details>

### Repetir el banco 4K

El banco compara VKCF con CPU SIMD y el ejecutable original de VulkanVVC. Sustituye las rutas por las de tu equipo y usa la misma escena en todas las rondas.

```powershell
pwsh -File benchmarks/paridad.ps1 -Original "../VulkanVVC/bin/vulkanvvc.exe" `
  -Entrada entrada.mkv -Inicio 1920 -Segundos 60 -Rondas 2 -Directorio build/banco
```

El banco calcula fotogramas totales divididos por tiempo acumulado de codificación. El umbral predeterminado de la prueba es +98,70 % frente a CPU. `-Estricto -ExigirIdentidad` fija la prioridad de trabajos y verifica todas las pistas Vulkan. Puede cambiar el rendimiento. `-ProbarPool` añade la variante experimental de reinicio de grupos solo para UHD. `banco30.ps1 -Calidad` compara CPU, RD29 y RD30 con VMAF, PSNR y SSIM.

<details>
<summary><strong>Mapa del repositorio</strong></summary>

| Directorio | Responsabilidad |
| --- | --- |
| core | Registro, dispositivo Vulkan, planificación, diagnóstico y perfilador |
| compute y shaders | Movimiento, filtros, transformadas, reconstrucción y MCTF |
| codecs/vvc | Adaptador VVC, control de conversión, RD30 y parches a VVenC |
| codecs/av2 | Integración de SVT-AV2, búsqueda jerárquica y salida IVF |
| integrations/ffmpeg | Entrada, decodificación, formato de píxeles y multiplexado |
| apps | CLI e interfaz Win32 de Studio |
| include y examples | ABI C y cliente de ejemplo |
| tests y benchmarks | Caché, ABI, interoperabilidad, calidad, rendimiento y validación |
| third_party y cmake | Fuentes externas fijadas y preparación en build/generated |

El registro incluye VVC y AV2. La disponibilidad de AV2 depende de vkcf-ffmpeg.exe. Todavía hay estado global y componentes de cálculo ligados a VVenC. Esta entrega separa consumidores y motor manteniendo el camino de ejecución. Los documentos y bancos de `history` corresponden a versiones antiguas y conservan sus nombres y rutas originales. Para reconstruir aquellas versiones usa sus etiquetas Git en otra copia.

</details>

## Licencia y componentes de terceros

El código original de VKCF se ofrece bajo [BSD-3-Clause-Clear](LICENSE), salvo los archivos que indiquen otra licencia. Puedes usarlo, modificarlo y redistribuirlo, incluso en productos comerciales, si cumples las condiciones de conservación de avisos y de uso de nombres. La licencia de VKCF excluye expresamente la concesión de derechos de patente. [Ficha de SPDX](https://spdx.org/licenses/BSD-3-Clause-Clear.html)

<details>
<summary><strong>Licencias de VVenC, SVT-AV2, FFmpeg y distribución de binarios</strong></summary>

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

</details>
