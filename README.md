# Vulcan Code Framework · VKCF

**0.2.0-rc1 · Windows x64 · VVC/H.266 · ABI C 1**

VKCF conserva el backend híbrido de VulkanVVC 30.0.0-rc1. Studio mantiene sus controles y perfiles. El procesamiento de movimiento, reconstrucción y filtros usa Vulkan Compute en las rutas compatibles. VVenC sigue coordinando las decisiones de codificación y la salida de entropía en la CPU. El rendimiento de RD30 incluye sus políticas de búsqueda y particionado.

## Convertir

En el repositorio abre **Abrir Studio.cmd**. En el ZIP extraído abre **VKCF-Studio.exe**. Como en v30, el perfil inicial es CPU. Para reproducir el banco selecciona **RD 30 · Doble cola**, un segmento, ocho hilos, preset faster y QP 30. Elige un nombre nuevo para el MKV y sus informes JSON, CSV y HTML. Evita comparar resultados de perfiles o fragmentos diferentes.

Desde la raíz del proyecto en PowerShell, con los binarios en `bin` (en el ZIP omite `bin/`):

```powershell
./bin/vkcf.exe --codecs
./bin/vkcf.exe --codec vvc entrada.mkv salida.mkv --modo vulkan --rd30 --flujo --inicio 0 --segundos 60 --hilos 8 --qp 30 --preset faster --sin-perfil
```

`--segundos 0` procesa hasta el final. `--codec` acepta vvc o h266. Omitirlo conserva la sintaxis de VulkanVVC. AV2 está reservado y devuelve el código 4. Para comparar en CPU utiliza `--modo cpu` y retira `--rd30`. En el JSON comprueba `backend`, `fallback25` y `runs[-1].rd28.errors` antes de atribuir una medición a Vulkan. En CPU revisa `runs[-1].mode`, que debe ser `cpu`. El campo histórico `version` identifica al backend y `framework` identifica la distribución.

## Usar la biblioteca

La aplicación incluye `vkcf.dll`, `vkcf.lib` y `include/vkcf/vkcf.h`. El contrato público recibe rutas UTF-8, copia las opciones al entrar y devuelve un código de estado. Las estructuras se inicializan con su tamaño. Se admite un trabajo síncrono por proceso. Los trabajos concurrentes reciben VKCF_BUSY. El host debe conservar la DLL y las dependencias de FFmpeg en la ruta de carga durante la sesión. Distribuye el directorio completo para conservar la CLI que sirve a Studio y a los segmentos.

Desde una consola de desarrollo MSVC x64 en la raíz del SDK:

```powershell
cmake -G Ninja -S examples/encode -B build/example "-DVKCF_DIR=$PWD/cmake" -DCMAKE_BUILD_TYPE=Release
cmake --build build/example
ctest --test-dir build/example --output-on-failure
$env:Path = "$PWD/bin;$PWD;" + $env:Path
./build/example/encode.exe entrada.mkv ejemplo.mkv
```

El ejemplo procesa cuatro segundos. [FFmpeg](integrations/ffmpeg/README.md) describe el flujo y sus límites. [AV2](codecs/av2/README.md) documenta el contrato pendiente.

## Compilar y comprobar

Se requieren Visual Studio 2022 con C++ x64, CMake 3.22 o posterior, Ninja, PowerShell 7, Vulkan SDK con glslc y un controlador Vulkan compatible. El repositorio incluye el archivo fuente de VVenC. Al restaurar verifica el SHA-256 de FFmpeg. La carpeta instalada ya contiene esa dependencia. Para marcadores NVTX opcionales define VVC_NVTX_INCLUDE antes de compilar.

```powershell
if (!(Test-Path ffmpeg)) { pwsh -File restore.ps1 }
pwsh -File build.ps1
pwsh -File tests/smoke.ps1 -Directorio build/prueba
pwsh -File tests/diagnostico30.ps1 -Directorio build/validacion
```

Usa directorios nuevos por prueba. El diagnóstico adicional requiere las capas de validación del SDK. Para comparar sobre un minuto con el ejecutable original:

```powershell
pwsh -File benchmarks/paridad.ps1 -Original "../VulkanVVC/bin/vulkanvvc.exe" -Entrada entrada.mkv -Inicio 1920 -Segundos 60 -Rondas 2 -Directorio build/banco
```

El banco calcula fotogramas totales divididos por tiempo acumulado de codificación. Exige al menos +92,56 % frente a CPU para esta prueba 4K. `-Estricto -ExigirIdentidad` fija la prioridad de trabajos y verifica todas las pistas Vulkan. Puede cambiar el rendimiento. `-ProbarPool` añade la variante experimental de reinicio de grupos solo para UHD. En el ZIP los scripts están en la raíz. `banco30.ps1 -Calidad` compara CPU, RD29 y RD30 con VMAF, PSNR y SSIM.

## Estructura

| Directorio | Responsabilidad |
| --- | --- |
| core | Registro, dispositivo Vulkan, planificación, diagnóstico y perfilador |
| compute y shaders | Movimiento, filtros, transformadas, reconstrucción y MCTF |
| codecs/vvc | Adaptador VVC, control de conversión, RD30 y parches a VVenC |
| integrations/ffmpeg | Entrada, decodificación, formato de píxeles y multiplexado |
| apps | CLI pequeña y la interfaz Win32 de Studio |
| include y examples | ABI C y cliente de ejemplo |
| tests y benchmarks | Caché, ABI, interoperabilidad, calidad, rendimiento y validación |
| third_party y cmake | Fuentes externas fijadas y preparación en build/generated |

Los complementos de códec se registran al compilar. Todavía hay estado global y componentes de cálculo ligados a VVenC. Esta entrega separa consumidores y motor manteniendo el camino de ejecución. Los documentos y bancos de `history` corresponden a versiones antiguas y conservan sus nombres y rutas originales. Para reconstruir aquellas versiones usa sus etiquetas Git en otra copia.

La licencia de VVenC se incluye en third_party/vvenc. En el paquete portátil se adjuntan las licencias de VVenC y FFmpeg. El origen y el hash del paquete compartido de FFmpeg constan en restore.ps1.
