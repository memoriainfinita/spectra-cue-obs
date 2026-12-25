# Spectra Cue OBS (spectra-cue-obs) — Notas de build

Movido desde `state.md` el 2026-08-14 (sesión 100), tal cual, por rangos de línea: eran 176 de sus
1066 líneas y no son estado del proyecto sino receta permanente. `state.md` apunta aquí.

## Build

CMake no está en el PATH de la sesión: anteponer `C:\Program Files\CMake\bin`.
El CWD de la shell puede variar entre llamadas: usar rutas absolutas o `-S`/`-B` explícitos.

### Todas las suites de la app en un comando

```
.\tools\run_tests.ps1            corre todo
.\tools\run_tests.ps1 -NoBuild   corre lo que ya este construido
```

Cinco suites en tres lenguajes: core, host, UI, el plugin de referencia y el banco de Python. Pone
las DLL de obs-deps en el PATH, configura `core/build` y `host/build` si faltan (con el prefijo, o
las piezas sobre FFmpeg quedan fuera sin avisar), filtra el build por `": error"` y no por la última
línea, y sigue con las demás cuando una falla. Sale distinto de cero si alguna se puso roja.
Verificado en s125 por los dos caminos: las cinco en verde, y una forzada a rojo reportando y
saliendo con 1.

`poc/tools/run_tests.ps1` es el del PoC y solo alcanza `poc/`.

### Fuera de Windows

`core` y `host` (las suites, no el plugin) compilan y pasan en Linux con los mismos comandos de CMake y sin FFmpeg.
`sh tools/posix_check/run.sh` prueba el puerto serie y el cierre de procesos de `serial_device_posix.cpp` y
`child_guard_posix.cpp` sobre un terminal virtual, sin OBS, Qt ni CMake. En un Mac es lo primero que hay que ejecutar.
Verificado el 2026-12-25 en la VM `arr` (Ubuntu 24.04, g++ 13).

### Tests (core y host, sin OBS ni Qt)

- Core: `cmake -S core -B core/build` + `cmake --build core/build --config Debug`.
  Ejecutar `core\build\Debug\spectra-core-tests.exe`.
- Host: `cmake -S host -B host/build` + `cmake --build host/build --config Debug`.
  Ejecutar `host\build\Debug\spectra-host-tests.exe`.
- **Host con decodificador (s119)**: desde C1, las piezas sobre FFmpeg viven en el target de tests
  detrás de `SPECTRA_HAVE_FFMPEG`. Sin obs-deps el target configura igual y esas piezas quedan
  fuera; para que entren, configurar con el prefijo (ruta absoluta, `<repo>` = raíz del proyecto):

  ```
  cmake -S host -B host/build -D "CMAKE_PREFIX_PATH=<repo>/poc/.deps/obs-deps-2026-07-15-x64"
  ```

  Verificado en s119: resuelve los cinco (`FFMPEG_INCLUDE_DIR`, `avformat`, `avcodec`, `avutil`,
  `swresample`) contra ese release, el mismo con el que se compila el plugin. Al cambiar de release
  valen las mismas `-U` que se listan abajo para el build del plugin.
- **Con FFmpeg enlazado, el exe de tests no arranca sin las DLL** (s119): sale con codigo 53 y sin
  imprimir nada, que no se distingue de un fallo del arnes. Anteponer el `bin` de los deps al PATH
  antes de ejecutarlo:

  ```
  $env:PATH = "<repo>\poc\.deps\obs-deps-2026-07-15-x64\bin;$env:PATH"
  ```
- UI (módulos puros, Node sin deps): `cd host/data/ui` + `node --test *.test.mjs`. Pasarle el
  directorio en vez del glob falla (verificado s77).
- Los recuentos no se apuntan aquí, que envejecen: los imprime `tools/run_tests.ps1`.
- **Plugin de referencia (s90)**: `cd examples/shot-log` + `node --test *.test.mjs`, **6 tests en 1
  archivo**. Suite propia, fuera de `host/data/ui`: `main.mjs` recibe `ctx` e importa por URL absoluta,
  así que la lógica testeable vive en un `.mjs` hermano sin imports.
- **`plugin_api.js` no se puede testear con `node --test`** (s88): importa `/vendor/preact.mjs` y
  compañía por URL absoluta, que Node resuelve fuera del repo, a la raíz del disco. Lo cubre la
  sonda CDP, no `node --test`.
- **Una coma dentro del nombre de un `TEST_CASE` parte el filtro de Catch2** (s86): la lee como
  separador y contesta "No test cases matched" por cada mitad, el mismo falso verde que los tags.
  Escaparla (`spectra-host-tests.exe "a\, b"`) o correr la suite entera y leer el recuento.
- La nota "los `TEST_CASE` del proyecto no llevan tags" es cierta en general pero **no universal**:
  `test_midi_parse.cpp` los lleva (`"[trigger][osc]"`, s86).

### Shows de ejemplo (`examples/shows/`)

Se **generan**, no se editan a mano (ver History s95). Tras tocar
`host/tools/make_example_shows.cpp`:

```
cmake --build host/build --config Debug --target spectra-make-example-shows
./host/build/Debug/spectra-make-example-shows.exe examples/shows
```

Se le pasa la **carpeta**, no un archivo, y conviene darla absoluta o desde la raíz del repo: con
una ruta relativa a otro cwd, los targets salen relativos a ese cwd y `relativize_media` no los
corrige, porque solo reescribe absolutas. Regenerar sin cambiar contenido da un archivo byte a
byte idéntico, así que `git diff --exit-code examples/shows` es la comprobación de que lo
commiteado sigue coincidiendo con el generador. Recorrido medible: `tools/debug/walk_tour.py`
(`walk_tour.py 01-recorrido.spectra` para el español). Los shows en español salen del mismo código con los nombres
traducidos (tabla `kSpanish`); un nombre sin traducción detiene el generador.

### Sondas CDP (UI offline contra dev_server)

Dos trampas del headless verificadas en sesión 28, aplicar en futuras sondas:
- El valor de `Runtime.evaluate` llega en `msg.result.result.value` (doble anidamiento);
  leerlo un nivel arriba devuelve siempre `null`. No `JSON.stringify` la promesa envolvente
  (serializa a `{}`/null); usar `awaitPromise:true` + `returnByValue:true`.
- Chrome headless solo entrega el `pointerup` del **primer** gesto por sesión de página;
  los siguientes quedan encolados (ni waits, ni buttons:0, ni flush-move lo arreglan).
  Navegar fresco (`Page.navigate`) antes de cada gesto de arrastre.
- Ventana baja recorta filas fuera del `.cuelist` (scroll propio); usar `--window-size 1400,1400`.
- **Un control dentro de un `<details>` plegado está en el DOM pero no es enfocable** (s81):
  `querySelector` lo encuentra, `focus()` no hace nada y `dispatchEvent` funciona igual, así que una
  sonda que solo dispare teclas pasa sin que nada haya estado enfocado nunca. Desplegar la sección y
  **afirmar `document.activeElement`** tras cada `focus()`. Afecta al inspector: Behavior arranca
  plegada (`layout.mjs:13`).
- **El fixture de `dev_server` no es lo que emite el bridge real** (s81): sus cues no traen
  `retrigger`, mientras `cue_to_json` (`show_io.cpp:308`) lo emite siempre. Una sonda que dependa de
  un campo ausente falla por el fixture, no por el producto. Comprobar el campo en el fixture antes de
  apoyar una aserción en él.
- **Un toast `info` se autolimpia a los 3 s** (`store.js:54`), así que afirmar su texto después de un
  paso lento (una recarga de página, un build) mide el reloj y no el producto (s84: el smoke falló ahí
  con el código correcto). Afirmar el toast solo justo después de la acción; para lo demás, buscar una
  señal duradera (un contador, un intervalo vivo).
- **Una sonda debe seguir informando cuando el producto no está** (s84): leer `window.__loQueSea` sin
  `|| 0` devuelve `None` y la comparación revienta con `TypeError`, de modo que la comprobación en
  negativo muere en vez de listar los FAIL. Toda lectura de `window` con valor por defecto.
- **`import('/app.js')` desde la sonda devuelve la instancia ya cargada**, no una copia: `index.html`
  lo carga con `type="module"` y el módulo queda cacheado. Sirve para accionar funciones exportadas
  del panel real cuando aún no hay UI que las llame (s84).
- **Una sonda que no arranca su `dev_server` reporta todo en falso, igual que una regresión** (s85):
  `probe_inspector_bottom.py` lo esperaba ya corriendo y no lo decía en ninguna parte, así que una
  ejecución normal daba `PASS: false` completo. Diagnostiqué "caduca" y **la comprobación contra el
  código anterior no probaba nada**, porque corrió sin servidor en los dos lados. Arreglado: arranca el
  suyo, como el resto. (Además sí estaba caduca: usaba la pestaña **Buses** del panel inferior, que se
  fue en s78; ahora usa una pestaña de plugin, que es igual de incondicional.)
- **Una sonda puede pasar midiendo el fixture y no el producto** (s86): la comprobación "el plugin
  tiene `ctx.capability`" leía `typeof window.__probeRun`, un global que define el propio fixture,
  así que pasaba también con el código viejo. Lo destapó la comprobación en negativo, no la
  revisión. Afirmar siempre estado que sólo el producto puede haber puesto.
- **Una espera fija mide el reloj cuando el otro lado es la red** (s86): QNAM tarda más de 2 s en
  rendirse contra un puerto cerrado, y el smoke daba FAIL con el código correcto. Sondear con tope.
- **`tools/debug/negcheck.py <sha> <sonda> [rutas]`** (s85) hace la comprobación en negativo y **se
  niega a empezar** si la ruta a retroceder tiene cambios sin commitear: el restaurar
  (`git checkout HEAD -- <ruta>`) los destruye, y pasó en s85 con un arreglo aún en el árbol. Usarlo en
  vez de encadenar los `git checkout` a mano.
- **Las evaluaciones CDP llevan `timeout: 8000` y el socket 30 s** (s85, `probe.py`): un bucle de
  repintado en la página no contesta nunca, y sin eso la sonda **se cuelga en vez de fallar**, se come
  la ejecución entera y no dice qué comprobación se rompió.
- **El puerto del `dev_server` es `:8765`; `:9333` es el puerto CDP** (s85). Confundirlos en una sonda
  nueva da un `ConnectionReset` que parece del producto.
- **`tr.cue` no vale como señal de arranque contra la instalación real** (s85): una obra vacía es un
  panel sano sin una sola fila, y la espera no termina nunca. Usar `.transport .go`.
- **Encadenar sondas en un solo comando provoca carrera de puerto** (s81): la siguiente arranca antes
  de que la anterior libere `:9333` / el `dev_server`, y falla con `URLError ... 10061` que no tiene
  nada que ver con el producto. Correrlas de una en una, o dejar margen entre ellas.
- **Afirmar "existe X" puede pasar por un defecto del navegador, no por el código** (s81): la sonda del
  anillo de foco comprobaba `outlineWidth != 0`, y Chrome pinta su propio `:focus-visible`
  (`1px rgb(16,16,16)`), así que pasaba con y sin la regla nueva. Afirmar el **valor exacto**
  (`2px rgb(122, 167, 255)`). Lo destapó la comprobación en negativo, no la revisión del código.
- **Un `<details>` cerrado no es `display:none` en Chrome actual** (s96): se implementa con
  `content-visibility`, así que sus filas **conservan caja de layout** y `offsetParent` sigue sin ser
  nulo — medido, y hacía que toda la lista se leyera como visible. Usar
  `checkVisibility({contentVisibilityAuto:true, visibilityProperty:true})`.
- **El portapapeles real no se puede afirmar en headless** (s96): la API asíncrona se rechaza sin
  permiso y `execCommand` tampoco copia, así que afirmar "pone Copied" mide el navegador. Afirmar el
  estado que pinta el panel, y para lo enfocable, `document.activeElement` (la lección de s81).
- **Para simular una pestaña con token caducado, plantar `SPECTRA_TOKEN` como no escribible** con
  `Page.addScriptToEvaluateOnNewDocument` (s96): el `<script>` de `index.html` corre después y una
  asignación normal lo pisaría; siendo no escribible, esa asignación es un no-op silencioso.
- **No correr las sondas mientras se compila** (s140): con la máquina cargada el panel no llega a
  pintarse a tiempo y cuatro dieron rojo; solas, en verde 3 de 3.
- **Pulsar y soltar en el mismo instante cambia el orden de los envíos** (s140): el arrastre del waveform
  manda un `select` al pulsar y la edición al soltar, y `/api/lastpost` puede quedarse con el `select`.
  Dejar un hueco antes del `pointerup`.
- **`SPECTRA_DEV_LOCALE=es-ES`** hace que `dev_server` sirva el panel como un OBS en español. Las sondas
  buscan controles por su texto en inglés, el valor por defecto.
- **`dev_server` acepta `SPECTRA_DEV_BIND`** (s96) para escuchar en otra dirección de 127/8 y poder
  medir la rama "no local" del panel (`IS_LOCAL` mira `location.hostname`) sin exponer el fixture a la
  red. Rechaza además un token presente y **distinto**; sin token sigue pasando, para no romper las
  sondas anteriores.
- **La comprobación en negativo también se puede engañar** (s81): `git stash` a secas guarda la sonda
  junto al arreglo, así que corre sin la comprobación nueva y pasa. Retroceder solo el código:
  `git checkout <sha> -- host/data/ui` si ya está commiteado, o `git stash push <ruta-del-arreglo>` si
  no lo está.

### Sondas CDP contra el CEF VIVO de OBS (para bugs que no reproducen offline)

Método del precedente (sesiones 16 y 32), la única vía para bugs específicos del CEF de OBS:
- Relanzar OBS con el flag: `obs64.exe --disable-updater --remote-debugging-port=9222` (CWD en
  `<obs>\bin\64bit`). El obs-browser expone DevTools en `:9222`.
- **En esta máquina `<obs>` es `C:\Program Files (x86)\Steam\steamapps\common\OBS Studio`**:
  está instalado por Steam, no en Program Files. Si se muda, sale de `InstallLocation` en la
  clave Uninstall del registro (s102).
- El websocket al target necesita `suppress_origin=True` (CEF 127 rechaza el handshake por Origin).
  Target por título "Spectra", url `http://127.0.0.1:<puerto-bridge>/`.
- `host/tools/dev_server.py` muta el snapshot y emite `show_edited` para `set_button`/`set_button_grid`
  (fusión del "faithful" de sesión 32, verificada en ejecución 13/13 en sesión 33; el faithful se borró).
  Para el resto de comandos sigue enlatado: un bug de refresco de otro comando exigirá extenderlo igual.
  El snapshot muta entre sondas: reiniciar el server entre pruebas.
- **Las sondas que buscan botones por su texto piden OBS en inglés** (s140): el panel sigue el idioma
  de OBS. En español, `smoke_dialog_answers.py` no encuentra «Save» y se queda esperando.
- Capturar excepciones a nivel protocolo (sobrevive recargas): `Runtime.exceptionThrown`. Ver
  `tools/debug/obs_listen.py`. El `window.__errs` in-page se pierde si la página recarga.
- Herramientas verificadas persistidas en `tools/debug/` (sesión 33): `obs_listen.py` (excepciones
  in-page), `obs_netlisten.py` (listener a nivel de protocolo: red + cuerpos de snapshot + SSE +
  navegaciones + crashes; sobrevive recargas — el que cerró el caso del select), `probe.py` (sonda
  offline del panel contra dev_server). Puerto del bridge real: efímero, se saca de la url del target
  CDP; token: `window.SPECTRA_TOKEN` (leerlo por `Runtime.evaluate`). NO reescribirlas de cero.
- OJO caché CEF: `http_response` no manda cabeceras de caché; recargar con `Page.reload{ignoreCache:true}`
  o el panel puede correr JS viejo pese a redesplegar.
- **El `id` de un `Modal` no llega al DOM** (s106): `modal.js` lo pasa a `refFor(id)`, para el foco, y
  no lo renderiza. Seleccionar por `#confirm` devuelve lista vacía, que una sonda lee como "no hay
  modal" — un falso negativo idéntico a un defecto. Usar `.modal .modal-buttons button`.
- **Un diálogo nativo de Windows no se conduce con pulsaciones** (s106): `SendKeys` va a la ventana en
  primer plano, y lanzar PowerShell para mandarlas abre una consola que roba ese primer plano, así que
  el texto se pierde. `WM_SETTEXT` al control `Edit` del diálogo (clase `#32770`) + `WM_COMMAND` con
  `IDOK` lo marshalla el gestor de ventanas entre procesos, no necesita foco y no puede escribir en la
  ventana equivocada. Implementado en `smoke_dialog_answers.py`.

### Plugin OBS (spectra-cue-obs.dll)

Reusa los deps ya descargados de la PoC en `poc/.deps/`: obs-studio 31.1.1 + obs-deps
**2026-07-15** y qt6 prebuilt 2025-07-11; configs de libobs/obs-frontend-api en
`poc/.deps/cmake`. Se compila contra 31.1.1 y carga en el OBS 32.2.1 de Steam (validado,
igual que la PoC).

**La versión de obs-deps no es libre: la elige el FFmpeg que traiga el OBS instalado.** Las
DLL de FFmpeg llevan el major en el nombre, así que un plugin compilado contra una y cargado
en otra falla con `LoadLibrary failed ... (126)` y OBS lo da por no cargado, sin más pista.
Pasó el 2026-08-16: Steam actualizó OBS de 32.1.1 a 32.2.1, que pasó de FFmpeg 7.1
(`avformat-61`, `avutil-59`, `swresample-5`) a FFmpeg 8 (`avformat-62`, `avutil-60`,
`swresample-6`), y tumbó los dos plugins a la vez. Para comprobar contra qué enlaza un dll ya
construido, sin herramientas: buscar `av*-NN.dll` en sus bytes.

Configurar (rutas absolutas; `<repo>` = raíz del proyecto):

```
cmake -S host -B host/build-plugin -G "Visual Studio 17 2022" -A "x64,version=10.0.22621" \
  -D BUILD_SPECTRA_PLUGIN=ON \
  -D "CMAKE_PREFIX_PATH=<repo>/poc/.deps/obs-deps-2026-07-15-x64;<repo>/poc/.deps/obs-deps-qt6-2025-07-11-x64;<repo>/poc/.deps"
```

Al cambiar de release de deps hay que invalidar las rutas cacheadas de FFmpeg, o CMake
reutiliza las viejas: `-U FFMPEG_INCLUDE_DIR -U AVFORMAT_LIBRARY -U AVCODEC_LIBRARY
-U AVUTIL_LIBRARY -U SWRESAMPLE_LIBRARY`.

Compilar: `cmake --build host/build-plugin --config RelWithDebInfo --target spectra-cue-obs`
Salida: `host/build-plugin/RelWithDebInfo/spectra-cue-obs.dll`

El target `spectra-cue-obs` está gated por `BUILD_SPECTRA_PLUGIN` (OFF por defecto), así el build
de tests no toca OBS/Qt. `plugin_main.cpp` incluye los headers de core/host ANTES que Qt: la
macro `emit` de Qt choca con el método privado `Engine::emit`.

### La derivación (`SPECTRA_DERIVE`)

Instrumentación permanente: es de donde la suite de audio lee lo que el producto entregó, antes del
mezclador y del dispositivo. No es un grifo temporal.

- Sin definir: no se abre ningún archivo y el camino de audio queda exactamente igual.
- Con un valor: **un archivo wav por bus**, nombrado por el **nombre de la fuente**
  (`Spectra Bus: Main`), no por el id del bus, más una etiqueta de cuatro hex al final
  (`base-Spectra Bus_ Main-0092.wav`). Lo escribe el sink, en el hilo del reloj.
- El archivo se abre con `"wb"` al **crear el bus** (`real_obs_backend.cpp:386`): recrear un bus
  trunca lo ya medido, así que los buses son de la sesión y no se destruyen entre escenarios.
- **La etiqueta es lo que separa dos buses cuyos nombres solo difieren en mayúsculas** (arreglado en
  s125). Antes `FX` y `fx` daban la misma ruta, los dos taps la abrían con `"wb"` y escribían cada
  uno en su offset; lo que quedaba no era de ninguno de los dos — en la undécima tanda (s123) un bus
  sin cues escribió silencio encima del que sonaba. La etiqueta es FNV-1a del nombre exacto, 16 bits
  bajos, y está escrita **dos veces**: `derivation_name_tag` (`derivation_tap.h`) y `_name_tag`
  (`derivation_slice.py`), cada una con sus literales fijados en sus tests para que separarse cueste
  un rojo. `run_suite.colliding_paths` se queda: ya no caza este caso, pero es lo que hay entre un
  archivo pisado y un criterio que se lo cree.

Lanzar OBS con la derivación puesta:

```
$env:SPECTRA_DERIVE = "$env:TEMP\derive-<etiqueta>"
```

La cadena de audio ya no se elige: **todas las cues de audio se reproducen con `AudioPlayback`**
sobre el decodificador propio, y las de vídeo entran por `on_member_audio` como miembros ajenos
empujados al reloj. El grifo `SPECTRA_C1` salió con el camino viejo.

### La suite de audio

```
python tools/audio_bench/run_suite.py
python tools/audio_bench/run_suite.py --only loop
python tools/audio_bench/run_suite.py --compare a.json b.json
```

Con OBS **cerrado** antes de empezar: el corredor se niega a arrancar si ya hay uno, y él mismo abre
y cierra los que necesita. Aborta si el dll desplegado es más viejo que el último `.cpp`/`.h`
tocado — medir un binario viejo es peor que no medir (s121).

Dos procesos por tanda: el escenario del búfer va en el suyo, porque el búfer global de OBS es
monótono y una sesión que ya reprodujo no puede hablar de él; los otros siete comparten uno.

- **Código de salida 0**: todo pasó.
- **1**: algún criterio falló.
- **2**: sin fallos, pero algo no se pudo medir. Un fallo manda sobre un no medido.

El show lo genera el banco al empezar cada tanda, en la carpeta de artefactos, y lo abren las dos
sesiones. No se commitea: sus `target` son rutas absolutas al material. Ahí vienen declarados los
tres buses y las 19 cues, así que ningún escenario crea ni edita nada.

Artefactos en `%TEMP%\audio-suite-<fecha>\`: `suite.spectra` —el show contra el que se midió—,
las derivaciones por bus, un recorte por escenario y `report.json`. En verde se borran los wav y se
dejan el informe y el show; **en rojo no se borra nada**, que es la única prueba de qué pasó.

**No matar OBS.** Un cierre en seco lo arranca en modo seguro, que deshabilita el plugin; el banco
nunca lo mata (`obs_session.close` es WM_CLOSE con esperas escaladas y devuelve si se fue). Si aun
así queda uno muerto a mano, el arranque siguiente ya no se atasca: `launch()` borra los centinelas
`run_*` huérfanos de `%APPDATA%\obs-studio\.sentinel\` antes de lanzar, que es lo que OBS lee como
cierre sucio (`CrashHandler.cpp:135-137, 203-224`). Verificado en s125 con un centinela plantado a
mano: se borra, OBS levanta bridge y panel, y sólo queda el de la sesión nueva.

Mientras corre, no compilar ni lanzar tests: contamina los criterios de plazo.

La toma suelta que la precedió, `take_loop_region.py`, salió del árbol en s123: sus dos modos —el
bucle simple y la mezcla de N cues— son escenarios de la suite, y la región de 35 s que solo ella
medía es el escenario `streaming`. Queda archivada en `.archive/take_loop_region-2026-08-21.py`.

### Instalación en OBS

`%ProgramData%\obs-studio\plugins\spectra-cue-obs\` con el dll **dos veces** y un `data\`
compartido (s139): `spectra-cue-obs.dll` en la raíz es el formato de OBS 33, y
`bin\64bit\spectra-cue-obs.dll` el único que lee OBS 32 (`frontend/widgets/OBSBasic.cpp:149-180`
en 32.2.2). OBS 33 salta el segundo si ya cargó el primero (`Skipping legacy plugin ... already
loaded from`, medido). Medido en s139: OBS 32.2.2 carga el de `bin\64bit` (ruta leída de los
módulos del proceso) y OBS 33.0.3 el de la raíz, sin marca Legacy en el Plugin Manager. La copia de
`bin\64bit` deja de servir en OBS 34, que no carga legacy; se retira cuando se deje OBS 32.
Cerrar OBS antes de recopiar (el dll queda bloqueado mientras OBS corre).

`data\manifest.json` (lo genera el script de paquete) es lo que muestra el Plugin Manager de OBS 33:
`display_name`, `id`, `version` (la de `host\CMakeLists.txt`) y `description`. Lo lee
`libobs/obs-module.c:101` en 33.0.3; no está documentado ni en `obs-plugintemplate`. Si el archivo
existe sin `display_name`, el nombre sale vacío (`obs-module.c:270`).

**Desde que se instala con el instalador, copiar a mano pide administrador** (s139): la carpeta la
crea el setup elevado y `Usuarios` solo puede leer los archivos que hay dentro, así que un
`Copy-Item` normal da `Access denied`, también fuera del sandbox. Para desplegar un build, o se
regenera el setup (`tools\package_plugin.ps1`) y se instala, o se copia desde una PowerShell de
administrador.

De `data\` el código busca exactamente tres cosas (verificado s135 leyendo las llamadas):
`ui\` (`bridge_server.cpp:366`), `shaders\corner_pin.effect` (`real_obs_backend.cpp:241`) y
`locale\en-US.ini` (`OBS_MODULE_USE_DEFAULT_LOCALE`, `plugin_main.cpp:70`). Lo demás que se ha
ido acumulando ahí —`audio\`, `image\`, `video\`, los `.spectra` sueltos— es material de
desarrollo que nada del árbol nombra. La línea anterior de esta nota decía `panel.html`, que
lleva sin existir desde que la UI se movió a `ui\`.

**OBS no identifica un plugin por el nombre de su carpeta**: recorre todas las subcarpetas de
`plugins\` y carga el dll que encuentre en cada una. Dejar la versión anterior
renombrada al lado (`spectra-obs.local-s133`) la carga como **segundo plugin**: dos hosts en el
proceso, `obs_register_source: Source 'spectra_bus' already exists`, el segundo bridge
desplazado a un puerto efímero porque 4470 ya está tomado, y `Dock id 'spectra_dock' already
used`. OBS se cuelga. Medido en s135. Al actualizar, la copia vieja sale **fuera** de
`plugins\`.

### Paquete para otras máquinas

`tools\package_plugin.ps1` deja cada build en su carpeta, `dist\<fecha>\` (`dist\` ignorado por
git), con tres cosas: `spectra-cue-obs-<fecha>\`, el mismo árbol comprimido al lado
(`spectra-cue-obs-<fecha>.zip`) y el instalador. Monta el árbol
mínimo —dll en la raíz y en `bin\64bit`, `data\ui` sin los `*.test.mjs`, `shaders\`, `locale\`,
`manifest.json`— más `example-shows\` (los dos
shows de `examples/shows` con su `media\`) y un `INSTALL.txt`. Aborta si el dll es más viejo que
el `.cpp`/`.h` más nuevo. Si ya existe la carpeta del día, **la renombra entera** a
`<fecha>-prev-<HHmmss>` en vez de pisarla. En `dist\` se queda solo el build vigente; los
anteriores están en `dist\archive\`. Hasta s139 las tres salidas iban sueltas en `dist\`, cada
una con su propio `-prev-<HHmmss>` y horas distintas, y no se veía qué iba con qué; los builds de
septiembre a noviembre se movieron a sus carpetas por fecha sin borrar nada (los de septiembre
conservan dentro el nombre `spectra-obs`, que es como se entregaron).

**Zip y carpeta, con una nota** (s135, corregida en s136): la primera versión sacaba solo un
`.zip` y al usuario le dio error al abrirlo, así que s135 pasó a carpeta suelta. El archivo nunca
estuvo roto —se listó y se extrajo desde Python y desde .NET, y de él salió el paquete que se
verificó contra OBS vivo—, y en s136 **el usuario lo identificó como cosa del Explorador de
Windows, no del archivo**. La hipótesis de s135 sobre el marcador de OneDrive queda descartada.
Desde s136 el script deja las dos salidas: el `.zip` es lo que viaja a otra máquina, la carpeta
se instala desde aquí sin descomprimir.

**Instalador** (s137): con Inno Setup 6 instalado (`winget install JRSoftware.InnoSetup`), el
script compila además `dist\<fecha>\spectra-cue-obs-setup-<fecha>.exe` con `tools\installer.iss`, desde la
misma carpeta que el zip; sin Inno Setup, solo zip. Pregunta en qué OBS instalar:
- **Instalado** (instalador o Steam): `C:\ProgramData\obs-studio\plugins\spectra-cue-obs` con
  el árbol del paquete tal cual (los dos dll + `data`), vaciando la carpeta antes, y con entrada en
  Aplicaciones. Avisa, sin
  bloquear, si no encuentra OBS en `HKLM\SOFTWARE\OBS Studio` o si su `obs64.exe` es anterior a
  32.1.1; avisa de una versión ya instalada, mostrada como `<versión de CMake> (<fecha>)`; y pide
  confirmación, con No por defecto, si otra carpeta de `plugins\` (en `bin\64bit` o en su raíz) o
  el `obs-plugins\64bit` de esa OBS tienen `spectra-cue-obs.dll`.
- **Portable**: los dos formatos, sea cual sea la versión de esa OBS, para que actualizarla de 32 a
  33 no rompa nada: `<OBS>\plugins\spectra-cue-obs\` con el dll y `data\` (OBS 33), y
  `<OBS>\obs-plugins\64bit\spectra-cue-obs.dll` + `<OBS>\data\obs-plugins\spectra-cue-obs\` (OBS 32,
  `libobs/obs-windows.c:37-39`). El zip de OBS 33 ya no trae `obs-plugins`: el setup la crea.
  **Sin registrar nada en Windows** (`Uninstallable=not IsPortable`, comprobado en s139): una
  portable se mueve o desaparece sin avisar y una entrada la sobreviviría. Se quita borrando esas
  tres rutas, y el instalador lo dice. Error si la carpeta no tiene `bin\64bit\obs64.exe`; aviso si
  falta el marcador `portable_mode*` (OBS también arranca portable con `--portable`) o si ya tiene
  el dll en cualquiera de los dos formatos.
Una OBS portable no lee `ProgramData` (`frontend/widgets/OBSBasic.cpp` de 32.1.1 a 32.2.2:
`AddExtraModulePaths` sale antes en modo portable; la KB de OBS 33 dice lo mismo), así que la copia instalada y las portables
conviven sin cargarse dos veces. En los dos modos, `example-shows` va a `Documentos\Spectra\` sin
pisar archivos existentes ni borrarlos al desinstalar. Sin firmar: SmartScreen avisa de editor
desconocido. Texto de la página previa: `tools\installer-info.txt` y
`tools\installer-info.es.txt`. Idioma: el de Windows, y si no es inglés ni español lo pregunta; `/LANG=en` o `/LANG=es` lo
fuerza. Los textos propios están en `[CustomMessages]`, cada uno en los dos idiomas. `installer.iss` y el texto español llevan
BOM: sin él, Inno lee los acentos como ANSI. El texto de la página final es `FinishedLabelNoIcons`, no `FinishedLabel`,
porque el setup no crea accesos directos.

Los shows viajan **al lado** de la carpeta del plugin, no dentro: se editan y se guardan, y un
show bajo `data\` se pierde en la siguiente actualización. Son portables porque sus `target` son
relativos y `show_io.cpp` los resuelve contra la carpeta del show (`resolve_media`, :517), con
`relink_missing_media` (:518) buscando por nombre si aun así falta algo. Verificado en s135
contra el OBS vivo: extraídos a una raíz ajena al repo, los 20 targets del tour resolvieron bajo
esa raíz y ninguno bajo el repo.

Requisito en la máquina destino: **OBS 32.1.1 o superior**. El dll enlaza FFmpeg 8
(`avformat-62`, `avcodec-62`, `avutil-60`, `swresample-6`), que OBS trae desde esa versión; por
debajo no carga y el único rastro es `LoadLibrary failed ... (126)` en el log de OBS.

### Dónde quedó la instalación anterior

En s135 la instalación local pasó a ser la del paquete. La de antes está entera, movida y no
borrada, en `C:\ProgramData\obs-studio\plugins-archive\spectra-obs.local-s133`: 277 MB con 31
`.bak` de dll históricos, 18 de UI, el `.pdb` y el material de desarrollo que el paquete no
lleva. Nada de lo que
hay ahí lo nombra el código ni las herramientas, y los cuatro mp3 (`guitar`, `piano`, `violin`,
`lullaby`) tienen su original con bytes idénticos en `OneDrive\Jamming Sound` y
`OneDrive\MUSIQUILLA`. Lo único irrecuperable de esa carpeta son los `.bak` de dll.

Los plugins de panel (JS) son otra cosa y viven en otro sitio: se escanean desde
`obs_module_config_path("plugins")` (`plugin_main.cpp:289`), que resuelve a
`%APPDATA%\obs-studio\plugin_config\spectra-cue-obs\plugins\<id>\` con `manifest.json` +
entrypoint. Los fixtures de las sondas están en `tools/debug/fixtures/` y en
`host/tools/fixtures/plugins/`, y se copian ahí para correrlas (s102). La carpeta se vuelve a
escanear en cada `GET /api/plugins`, así que se pueden cambiar sin reiniciar OBS (s139):
`smoke_plugins_phase3.py` exige que estén **exactamente** `probe-plugin` y `bad-view-plugin`;
`smoke_plugins_phase4.py` y `smoke_phase4_regressions.py` necesitan `smoke-plugin`. Apartar antes
la carpeta del usuario y guardar `settings.json`; phase4 cambia además la escena de programa y las
regresiones dejan en el show un destino HTTP «Regression check» (`remove_http_destination`).

**Esa carpeta sale del nombre del dll** (`obs_module_config_path`): al pasar de `spectra-obs` a
`spectra-cue-obs` (s138) los ajustes, los plugins de panel y los logs de la instalación anterior
quedan en `plugin_config\spectra-obs\` y el plugin nuevo arranca sin ellos. No hay migración en
el código: se copian a mano a `plugin_config\spectra-cue-obs\` la primera vez, y el instalador
no los toca.

Cada deploy deja un `.bak` del dll y de cada archivo UI tocado: se acumulan sin límite (en s77
eran 70 archivos / 132 MB con un `.pdb` obsoleto de 41 MB). Cuando estorben, **mover a
`.archive/deploy-backups/`, nunca borrar** (regla del proyecto: se archiva, no se elimina). Los
`.bak` de UI son redundantes con git; los dll históricos no (un build no es reproducible bit a
bit), así que son los que hay que conservar.

