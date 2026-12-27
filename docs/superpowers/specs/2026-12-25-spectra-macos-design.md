---
created: 2026-12-25
status: aprobado; pasos 1 a 4 hechos, el 5 con puertos virtuales. Del 6, hechos el instalador y el manual; faltan las capturas y README.md
---

# Spectra Cue en macOS — diseño

El mismo plugin, con las mismas funciones y el mismo formato de show. Un show hecho en Windows se abre en Mac y al revés.

## Punto de partida

Leído en el código el 2026-12-25. No se ha compilado nada en un Mac.

- `core/` y el panel (`host/data/ui`) no tienen código de Windows.
- En `host/`, tres archivos usan la API de Windows: el puerto serie (entero, incluida su cabecera), los procesos hijos y
  el socket UDP. Los dos últimos ya la tienen aislada con `#ifdef _WIN32`.
- `host/CMakeLists.txt` enlaza `setupapi` siempre y solo activa el MIDI de Windows.
- OBS 33.0.3 publica dos versiones de Mac, Apple e Intel, y pide macOS 13 (su `CMakePresets.json`).
- La plantilla oficial de plugins compila un binario universal (arm64 y x86_64) con Xcode 16 o posterior, en un paquete
  `.plugin` que se instala en `~/Library/Application Support/obs-studio/plugins`.

## Cambios

### Puerto serie
`RealSerialPort` conserva los hilos, la cola y los avisos, y usa un `SerialDevice` por sistema: `serial_device_win.cpp`
(lo que había) y `serial_device_posix.cpp` (`termios`, `poll` y una tubería para cancelar). Mantiene lo que ya se
garantiza: lectura y escritura en hilos distintos, escrituras en orden y con límite de tiempo, y los errores `busy`,
`not_found` y `denied`. La lista de puertos sale de IOKit (`serial_ports_mac.cpp`) y da los `/dev/cu.*`, que son también
las únicas rutas que se aceptan al abrir.
Un `path` guardado es de cada máquina (`COM3` o `/dev/cu.usbserial-…`), igual que hoy entre dos PC.

### MIDI
RtMidi con `__MACOSX_CORE__`, enlazando CoreMIDI, CoreAudio y CoreFoundation. Los nombres de puerto cambian respecto a
Windows, así que hay que repasar `midi_port_match` con nombres reales de CoreMIDI.

### Procesos hijos
En Windows, si OBS se cae, el sistema cierra los procesos que lanzó un plugin. macOS no lo hace. Un proceso vigilante
muy pequeño, uno por OBS, espera en un canal que se corta con OBS, y entonces cierra los que queden
(`child_guard_posix.cpp`; en Windows, `child_guard_win.cpp`). Sin él, un fallo de OBS
dejaría programas sueltos.

### Compilación
- `host/CMakeLists.txt`: `setupapi` solo en Windows; en Mac, paquete `.plugin` con `data/` en `Resources`.
- Binario universal, macOS 13 como mínimo, y las mismas versiones de dependencias que en Windows, en su paquete de macOS.
- FFmpeg y Qt se enlazan con los que trae OBS, sin copias dentro del plugin.

### Instalador
Un `.pkg` que instala para el usuario actual, sin contraseña de administrador, y copia los shows de ejemplo a
`~/Documents/Spectra/example-shows` sin pisar los que haya. Aparte, un zip para hacerlo a mano.

Sin firma de Apple, macOS bloquea la primera apertura y hay que permitirla en Ajustes, Privacidad y seguridad. La guía
lo explica con capturas. La firma necesita una cuenta de desarrollador de pago; el script la aplica si existe.

### Documentación
Instalación, actualización y desinstalación en Mac en el capítulo 2, sus problemas propios en el 12, y las secciones de
`README.md` y `BUILDING.md`. Capturas de la ventana de OBS y del instalador hechas en Mac; las del panel sirven igual.

## Orden

1. Separar el puerto serie, los procesos y CMake. Se comprueba en Windows: las suites siguen verdes.
2. Compilar en Mac y pasar allí las suites `core` y `host`.
3. Cargarlo en OBS: panel, atajos, apertura y cierre sin avisos, cambio de colección con un show abierto.
4. Audio, vídeo e imagen con los shows de ejemplo, incluidos el ajuste de esquinas y la monitorización.
5. MIDI, OSC, HTTP y serie con dispositivos reales o virtuales.
6. Instalador, documentación y capturas.

## Comprobado en Linux (2026-12-25)

En la VM `arr` (Ubuntu 24.04, g++ 13), porque comparte con macOS casi toda esa API:

- `tools/posix_check/run.sh` prueba el puerto serie sobre un terminal virtual y el cierre de los procesos hijos al matar
  al proceso que los lanzó. Encontró un fallo: con el dispositivo en pausa, la escritura no se rendía nunca. Corregido.
  En el Mac, es lo primero que hay que ejecutar: compila además la lista de puertos.
- Las suites `core` y `host` compilan y pasan fuera de Windows.
- Sin comprobar ahí: MIDI, IOKit, las velocidades no estándar, el paquete `.plugin` y todo lo que usa Qt u OBS.

## Riesgos

- **Ajuste de esquinas:** usa un shader propio, y en Mac OBS dibuja con otra tecnología gráfica.
- **Panel:** el navegador integrado de OBS se comporta distinto en Mac al arrancar y al cerrar.
- **Audio en tiempo real:** las pruebas de reloj y latencia solo se han hecho en Windows.
- **Permisos:** macOS puede pedir permiso para la red local (OSC y el panel desde otro equipo) y para carpetas del usuario.

## Qué hace falta

- Un Mac con macOS 13 o posterior, Xcode 16 o posterior, CMake y OBS 32.1.1 o posterior.
- Para probar Intel y Apple hacen falta los dos. Con uno solo, la otra mitad se publica como no probada.

## Decidido por el usuario (2026-12-25)

- Sin cuenta de desarrollador de Apple: no se firma, y la guía explica cómo permitirlo.
- Binario universal, así que da igual qué Mac se use para compilarlo.
