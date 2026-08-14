---
created: 2026-07-01
last_updated: 2026-08-14 (sesión 100)
---

# plugin spectra v0 — State

## Goal

- Clon de QLab para OBS, open source
- Motor de cues genérico: audio, vídeo, imagen, control
- Extensible: posibilidad de añadirle plugins que hagan cosas extras
- Enfoque: **plugin nativo de OBS** (idea inicial), no HTMLs con obs-websocket

## Origin

- Proyecto anterior: `DOCS/CODING GIT/plugin OBS/` — Jamming Sessions + panel de audio sobre obs-websocket/BroadcastCustomEvent. Funciona, queda como referencia (no tocar)
- Decisión previa (plugin OBS, sesión 58): reescritura limpia copiando el diseño; jamming se dejó sin bugs
- Lecciones destiladas del proyecto anterior: `plugin OBS/docs/auditoria-jamming.md`
- Patrones validados (waveform, CEF, message bus): `plugin OBS/state.md` → Architecture

## System

- OBS Studio 32.1.1
- Windows 10 Pro

## Build

Compilación, tests, generación de shows, sondas CDP, plugin OBS e instalación:
**`docs/build-notes.md`**.

## TODO

### Abierto

- [ ] Diferidos del editor de audio, grupo C: **(4) thumbnails de vídeo** y **(6) precomputar peaks
  al importar**. Verificado en s100 que ninguno existe. Los otros cinco se cerraron entre s56 y s70
- [ ] **Colores en hex fijo fuera del sistema de variables** (visto en s81). **Auditado entero en
  s100**, que es lo que las cuentas parciales de s81 y s82 pedían: `styles.css` son 571 líneas,
  `:root` define **13 variables**, y fuera de `:root` quedan **80 apariciones de 36 colores
  distintos repartidas en 53 líneas**. No se miden contra `--panel`/`--row` ni siguen al tema.
  Cosmético mientras el tema sea único; bloquearía cualquier trabajo de tematización
- [ ] **El `Dropdown` no tiene búsqueda por escritura** (teclear "n" para saltar a la primera opción que
  empiece por n), única capacidad del `<select>` nativo que la migración de s81 no replica. Afecta sobre
  todo a las listas largas: cues (`cueOptions`) y objetos de OBS. Límite conocido y aceptado al migrar;
  retomar si estorba en uso real
- [ ] **Cuatro smokes en vivo pendientes, y todos piden el mismo montaje**: OBS relanzado con el dll
  desplegado y alguien delante mirando y escuchando. Por eso van en un bloque y no de uno en uno.
  **(a) Arreglos de avisos, s98**: una cue `obs` que apunta a una escena, un source, un filtro o un
  hotkey que ya no existe, y una `transition` con Studio Mode apagado — que salga el toast y la línea
  del Log con el nombre exacto, y que el mismo fallo desde un plugin (capacidad `obs`) salga **sin**
  marcar ninguna fila; la entrada OSC caída de verdad, ocupando el 9000 con otro programa antes de
  arrancar OBS, con el aviso en Settings → Control y el puerto; el Browse deshabilitado en el panel
  de LAN y vivo en el dock; y un rechazo real de un editor de Settings (el de la sonda es `fetch`
  saboteado, no el bridge).
  **(b) Arreglos de s96**: que **Copy copia de verdad** en el panel de LAN (el fallback de
  `execCommand`) y que dice que no cuando no puede; que la IP que Network enseña la primera es la de
  la LAN (`192.168.1.34`) y no la de Tailscale, mirando además la línea `spectra: panel on …` del log
  de OBS; que Open/Save/Save As salen deshabilitados en LAN y **siguen vivos en el dock**; el token
  caducado end-to-end (panel en otro dispositivo por navegador, reiniciar OBS, ver "This tab is from
  an earlier session" y que Reload revive la pestaña, que es donde entra el `no-store`); y un Action
  Button con media propio que sigue sonando tras guardar, mover la carpeta de la obra y abrir.
  **(c) `serial`, fase 5b, pendiente desde s89**: es la única cobertura prevista de
  `real_serial_port.cpp`, hoy **construido y sin ejecutar ni una vez** (~300 líneas de Win32:
  `CreateFile` overlapped, DCB, `COMMTIMEOUTS`, hilo lector, enumeración por registro + SetupAPI).
  Plan: **com0com** (par de puertos virtuales enlazados, el papel que hizo loopMIDI en s75) para datos
  reales en las dos direcciones, y el **COM3 real de la máquina** (`Intel(R) Active Management
  Technology - SOL (COM3)`, presente y OK) para `list` y para provocar `busy` al segundo `open`.
  Comprobar también el `timeout` de escritura con control de flujo, el cierre al desactivar el
  plugin, y el 403 de LAN (`serial` es solo-loopback por `bridge_routes.cpp:127`).
  **(d) Recorrido sensorial del tour de ejemplo, pendiente desde s95**: lo medible ya está
  automatizado y en verde (`tools/debug/walk_tour.py`, 6/6). Queda lo que exige ojos y oídos: los
  fades de la cue 2, el barrido de pan de la 3, la geometría deformada de la 4, y que los cuatro
  modos de grupo (6-9) se comporten distinto entre sí. **Si una cue no hace lo que promete su nombre,
  se arregla la cue y se regenera**: pasó en s95 con la 12. De las 26, hoy no se sabe si alguna miente
- [ ] **Batida por todos los comentarios del código** (petición s98, tras retirar el vocabulario
  inventado). Criterio, el mismo que se aplica a los `.md` del proyecto: cada comentario tiene que
  ser **cierto**, tener **origen** (algo medido, decidido o leído, no plausible), y **aportar** algo
  que el código no diga ya. Fuera: relleno, paráfrasis de la línea siguiente, y afirmaciones sobre
  quién usará esto o cómo. Alcance: `core/src`, `core/include`, `core/tests`, `host/src`,
  `host/include`, `host/data/ui`, `host/tests`, `tools/debug`, `examples/` — **sin `third_party/`**
  (`core/tests` faltaba en la lista original, y es donde vivía uno de los hallazgos de s99). No es un
  grep: el slop de este proyecto no deja huella léxica (lección de s97), hay que leer. Riesgo
  conocido: un comentario que explica *por qué* algo es contraintuitivo vale más que el código, y una
  batida con prisa los borra; ante la duda, se queda.
  **Volumen medido en s99** (aproximación de grep, no recuento de sitios): ~3.550 líneas de
  comentario en ~360 archivos — `core` 348/23, `host/src`+`host/include` 1.508/129, `host/data/ui`
  1.041/93, `host/tests` 393/60, `tools/debug` 219/52, `examples` 48/3.
  **`core` HECHO s99**: 23 archivos leídos, 10 cortes en 4 familias. **La calidad era alta y no hubo
  relleno que cortar**: lo que apareció fueron referencias que ya no resuelven.
  **De `host` solo se ha hecho el corte de la familia `spec 3b`/`3c` (14 sitios), NO la lectura
  archivo por archivo**: los 129 + 93 archivos siguen sin leer y ahí es donde estaría el slop real.
  Verificado de paso que en `host` las 17 referencias `spec 2026-MM-DD` **resuelven todas** (8 fechas
  distintas) y que "cart" está a cero en todo el árbol. Queda leer `host/src`, `host/include`,
  `host/data/ui`, `host/tests`, `tools/debug` y `examples`
- [ ] **`open_show` se queda colgado tras un modal de Qt** (s95, entrada corregida en s96).
  `begin_open_show` (`bridge_server.cpp:434`) abre un `QMessageBox` cuando hay un autosave más
  reciente y el comando no contesta hasta que alguien pulsa: **medido 36,9 s colgado, exactamente lo
  que el diálogo estuvo en pantalla, y `200 ok` al pulsar No**. El resto del bridge sigue atendiendo
  mientras tanto. Solo afecta a clientes de loopback que no son quien está delante (sondas, scripts,
  un segundo panel local): a un peer no-loopback el bridge le contesta 403 antes, así que no puede
  disparar el modal. **Decisión: no desactivar el autosave** (es lo que salva una función caída); si
  se retoma, que `open_show` conteste al momento que hay un autosave más reciente y que el panel
  pregunte y reemita con `from_autosave`. Mientras tanto las sondas apartan el `.autosave` antes de
  abrir. **Prioridad baja**: el Open desde la máquina que corre OBS ya bloquea igual con su
  `QFileDialog`, por diseño
- [ ] **Multi-edit por intersección en selecciones de tipos mixtos** (s95, petición del usuario). Hoy
  la decisión 7 del spec deja la sección de tipo **solo con tipos homogéneos**, y el host rechaza un
  `params_patch` sobre tipos heterogéneos. Pero audio y vídeo comparten `volume`, `rate`, `loop`,
  `sends` y `media_in_ms`, y "bajar el volumen a estas cinco cues" es operación normal.
  Propuesta: ofrecer la intersección por clave **y** por tipo de campo, y levantar el rechazo del host
  solo para claves presentes en el descriptor de todos los tipos seleccionados. Toca C++ y UI
- [ ] **Familia action/integration restante de QLab** (`investigacion-hallazgos-3.md` §E/F, solapa
  §7/Plan 4): Light/DMX, MIDI File, Timecode, Script, GoTo/Target/Wait/Memo. Paraguas, sin priorizar
- [ ] **Multi-surface — IDEA PARADA** (`investigacion-hallazgos-3.md` §D): mismo vídeo en N geometrías
  independientes. Viable pero rompe "1 cue = 1 geometría" y es de nicho. Retomar solo ante necesidad
  real (decisión s62). **Multi-device DESCARTADO** (OBS ya es la capa de salida)

### Cerrado

Plan de trabajo de la sesión 62, las 24 entradas terminadas y la lista de hitos:
`.archive/state-todo-closed-2026-08.md`. El detalle de cada una está en History.

### Regla de esta sección (sesión 100)

- Un TODO se cierra **saliendo** de aquí en la misma sesión, no marcándose `[x]`. Su detalle ya
  queda contado en History.
- Un TODO abierto es **1-3 líneas y un puntero** al spec, al plan o a la sesión que lo detalla.

## History

Sesiones 1-77 (2026-07-01 a 2026-07-31) archivadas en `.archive/state-history-2026-07.md`.
Sesiones 78-97 (2026-08-01 a 2026-08-13) archivadas en `.archive/state-history-2026-08.md`.

### 2026-08-14 — Sesión 100: `state.md` partido en tres y el TODO abierto revisado, de 1066 a 310 líneas

Petición del usuario: el archivo guardaba cosas importantes pero costaba leerlo y había que
mantenerlo cada dos sesiones.

- **El bulto no estaba en History, que es la parte sana.** Medido antes de tocar nada: TODO
  "Abierto" 360 líneas, History 407, Build 177, "Cerrado" 44. s97 declaró inalcanzable el objetivo
  de 300 archivando History; el objetivo era alcanzable, pero por otro sitio.
- **La sección "Abierto" era mayoritariamente trabajo cerrado**: de sus 37 entradas, **22 estaban
  marcadas `[x]`** y otras **dos seguían en `[ ]` con su propio texto declarando el trabajo
  completo** (sistema de plugins, fase 6 en s90; integraciones MIDI/OSC, punto 7 en s75). Esas 24
  ocupaban **248 de las 360 líneas**. Las 13 realmente abiertas eran 110, y quedan **12**: la
  entrada 13 era el mantenimiento de este archivo, que lo cierra esta sesión.
- **Y el detalle de esas 24 vivía por triplicado**: en la entrada del TODO, en History y en la lista
  "Cerrado".
- **`Build` no era estado sino receta permanente** (176 líneas: tests, shows de ejemplo, las 20
  trampas de sondas CDP, plugin e instalación), y se releía entera cada apertura. Va a
  `docs/build-notes.md`, que desde s99 está en el repo.
- Todo por **rangos de línea, sin reescribir una sola**, con la partición abortando si no
  reconstruía el original: dos comprobaciones en verde (la partición reconstruye `state.md` byte a
  byte; el reparto en items reconstruye la sección "Abierto"). Copia previa en `.backups/`.
- **Se archivó también la sesión 97**, una más de las cuatro que decía el plan: quedan vivas 98,
  99 y esta.
- **La regla que evita repetirlo** queda escrita en el propio TODO: un cierre saca la entrada de la
  sección, y una entrada abierta es titular y puntero.

Segunda pasada, a petición del usuario: revisar las 12 entradas que quedaban abiertas. Salieron 9,
en 84 líneas. Lo reescrito se archivó tal cual antes de sustituirlo, y ninguna de las 277 líneas con
contenido del archivo previo se ha perdido.

- **Cuatro de las doce eran el mismo trabajo**: los smokes de s96 y s98, el de `serial` (5b) y el
  recorrido sensorial del tour. Las cuatro piden el mismo montaje —OBS relanzado con el dll
  desplegado y alguien delante— así que van en una sola entrada con cuatro bloques, sin perder
  ninguna de sus comprobaciones.
- **"Colores en hex fijo" declaraba su propio inventario incompleto** desde s82 ("el recuento sigue
  sin ser definitivo... exige auditar `styles.css` entero"). Auditado: **571 líneas, 13 variables en
  `:root`, y 80 apariciones de 36 colores distintos en 53 líneas fuera de `:root`**. La cifra parcial
  que arrastraba —"al menos 15 reglas en 8 zonas"— se quedaba muy corta.
- **Dos entradas arrastraban material que es History**: `open_show` dedicaba más de la mitad de sus
  16 líneas a corregir dos versiones anteriores falsas de sí misma (ya contado en s96), y los
  "diferidos del editor de audio" listaban en tres de sus cuatro líneas lo ya resuelto entre s56 y
  s70.
- **Dos entradas se verificaron contra el código antes de darlas por abiertas**: no hay typeahead en
  `dropdown.js` ni en `dropdown_keys.mjs`, y `thumbnail` no aparece ni en el panel ni en `host/src`.

### 2026-08-14 — Sesión 99: los 13 "booth" retirados de la documentación

- **Ninguna sonda ni código vivo afirmaba esas cadenas**, comprobado antes de tocar nada: los únicos
  "booth" fuera de `documentation/` estaban en `.archive/deploy-backups/`, que son snapshots de lo
  desplegado y no se reescriben. El acoplamiento que s98 encontró (`smoke_plugins_phase3.py`
  afirmando el texto por `includes('booth')`) ya no existe aquí.
- **El manual no usa "loopback"**: sus dos páginas no emplean vocabulario de red en ninguna otra
  parte, así que allí la sustitución es "the machine running OBS" y no el término del código.
- **En `plugin-api.md:325` la sustitución absorbe un paréntesis**: decía "**booth-only** (loopback)",
  o sea que ya traía el término bueno al lado; queda "**loopback-only**".
- Sin código. Cinco archivos de documentación tracked.

### 2026-08-14 — Sesión 99 (cont. 2): `docs/` deja de estar ignorado y entra en el repo

Decisión del usuario: publicar el material de diseño y proceso por transparencia. La premisa de la
pregunta —"en los specs se nombran rutas de carpetas y por eso lo ignoramos"— **resultó falsa en los
dos sentidos**, y eso es lo que decidió el caso.

- **Las rutas eran un archivo de 118**: `2026-08-12-spectra-example-shows.md`, 6 líneas idénticas
  `cd "C:/Users/mykl/..."`, sustituidas por `cd "$(git rev-parse --show-toplevel)"`, que además deja
  el comando ejecutable en cualquier clon. Cero correos, cero secretos en todo `docs/`. Las IPs
  privadas que aparecen son datos de test inventados del plan de acceso de red
  (`make_lan_urls({"192.168.1.50", "10.0.0.9"})`), no la máquina.
- **El ignore no estaba protegiendo nada**: `docs/` estuvo tracked hasta `9610655` (2026-07-26,
  "keep docs/ out of the public repo") y **79 de los 118 archivos siguen en el histórico**. Quitarlos
  de verdad exigiría reescribir el histórico. El estado anterior era el peor de los dos mundos: sin
  privacidad real y sin el valor de publicarlos.
- **Comprobado además el histórico entero**: ninguna revisión de `docs/` tuvo nunca rutas personales
  ni correos (`git rev-list --all` + `git grep` por revisión).
- **El argumento a favor salió del trabajo del propio día**: las referencias de comentario que la
  batida **conservó** por resolver —`spec §1`…`§5`, `task 18`, las 25 con fecha— apuntan todas a
  `docs/`. Con la carpeta ignorada eran, para cualquiera que no fuese el autor, tan inútiles como las
  que se cortaron por rotas.
- Entran **118 archivos, 3,8 MB, todo markdown** (42 specs, 57 planes, 19 documentos de raíz).
  `poc/` sigue fuera (`.deps/` con los prebuilts de obs-deps y qt6) y `.archive/` también, por peso.
- **Límite declarado**: se verificó por patrones (correos, rutas, secretos, IPs), **no leyendo los
  118 archivos**. La ausencia de esos patrones no es certificado de que no haya nada más.
- Copia previa al cambio de rutas en `.backups/` (ignorado, no se publica).

### 2026-08-14 — Sesión 99 (cont.): batida de comentarios, bloque `core` (23 archivos, 10 cortes)

- **La calidad de los comentarios de `core` es alta y no hubo relleno que cortar.** Lo esperado era
  paráfrasis y slop; lo que apareció fueron **referencias que ya no resuelven**. Los comentarios que
  explican por qué (el ejemplo `[a,c,b,d,e]` del revert invertido, la razón de que `RemoveCueCommand`
  no tenga constructor por id, la capacidad `9 * 10^(w-1)` de los sufijos) se quedan enteros.
- **Verificar antes de cortar cambió el veredicto en la mitad de los casos.** `task 18` resuelve
  (`2026-07-04-spectra-core.md:5610`), `Task 4`/`Task 5` resuelven en el plan de timeline-seek, los
  `spec §1`…`§5` resuelven a `docs/diseno.md` —comprobado hasta el "property descriptor" de §2— y
  cinco de los seis `spec 2026-MM-DD` apuntan a specs que existen. Cortarlos por sospecha habría
  borrado información buena.
- **`spec 3b §A/§B` (4 sitios) y `spec 3c-3 §5` (3) no resuelven a nada**: no existe documento con
  esos nombres ni secciones `§A`/`§B`. Sus apariciones dentro de los planes son **el propio código
  citado en ellos**, no secciones. Se quita el localizador y se conserva el hecho.
- **`spec 2026-07-25` no existe**: el spec de esa fecha es volume-envelope y no menciona el preview
  transport. La fecha es la del commit que lo introdujo, `17d8540`. Es una fecha de trabajo
  disfrazada de referencia.
- **Un "cart" sobrevivió a la batida de s98** (`engine.h:25`, "the cart's mode"): §4 del diseño llama
  a eso **Action Buttons** y "cart" no aparece en ningún punto del documento. El segundo sitio era el
  nombre de un `TEST_CASE` (`test_transport.cpp:222`), o sea texto que sale por consola.
- **El alcance del TODO omitía `core/tests`**, y ahí estaba ese `TEST_CASE`. Corregido en el TODO.
- **Suite de core tras los cortes: 962 assertions en 259 test cases**, idéntica a la baseline.
- **La misma familia rota vivía en `host`: 14 sitios más** (`spec 3b §A/§B/§C/§D`, `spec 3c-3`,
  `spec 3c-3b`), repartidos entre 6 headers, `bridge_commands.cpp` y 4 archivos del panel. Cortados
  también. **Cero restos de `spec 3b`/`spec 3c` en todo el árbol.**
- **Lo que en `host` está sano, comprobado y no tocado**: las **17** referencias `spec 2026-MM-DD`
  resuelven **todas** a specs existentes (8 fechas distintas, verificadas contra
  `docs/superpowers/specs/`), y "cart" está a cero en el árbol entero tras el corte de `core`.
- **`obs_backend.h:133` conserva su "PoC-validated"**: eso sí tiene origen
  (`docs/poc-resultados.md`); lo que se fue es el localizador que lo acompañaba.
- **Suites tras los 14 cortes de `host`**: host **2507/518**, UI **295 en 36 archivos**, core
  **962/259**. Las tres idénticas a sus baselines.
- **Recompilado y desplegado el dll + los 3 archivos de panel tocados** (`inspector.js`,
  `timeline.js`, `timeline_geom.mjs`), para que el binario instalado no quede con fecha anterior al
  último cambio de C++ — la señal que se usa para detectar un dll obsoleto habría dado un falso
  positivo en el próximo smoke. **El cambio es solo de comentarios: el comportamiento no varía.**
  Verificado por sha256 (dll) y `diff` (UI) contra el fuente. Lo sustituido, en
  `.archive/deploy-backups/2026-08-14-comment-sweep/`.

### 2026-08-13 — Sesión 98: los cinco defectos de avisos arreglados, sonda 11/11 con 7 en negativo

Commits `cdb84b4` (panel), `7491aff` (obs), `f143f9a` (OSC), `2715b9e` (sonda), `3911303` (docs).

- **El hueco de fondo eran nueve puntos de fallo, no ocho** (`real_obs_backend.cpp`): al reescribirlos
  apareció uno que el inventario de s97 no contó, porque no llevaba `blog` — `trigger_transition`
  ignoraba una escena de preview inexistente y transicionaba igual. Sigue transicionando, y ahora lo
  dice.
- **El fallo ocurre en el hilo de UI de OBS, cuando la instancia de la cue ya no existe**, y está
  escrito así en `obs_cue.cpp` desde que se construyó. Por eso los seis setters que pueden fallar
  llevan ahora el `cue_id`, y el backend reporta por un reporter cableado en `plugin_main` **igual que
  `RealHttpSender`** (s75). La capacidad `obs` pasa cue id vacío: un plugin no es una cue y su fallo no
  puede marcar la fila de otro, que es lo que `report_error("")` ya significaba en `feedback.cpp`.
- **El texto de los mensajes vive en `obs_errors.h`, header-only**, para poder afirmarlo sin libobs.
  Las comillas del mensaje son deliberadas: una escena llamada `"Cam 2 "` no se distingue de `"Cam 2"`
  sin ellas, y ese espacio final es exactamente la errata que lleva ahí.
- **La entrada OSC caída no se podía notificar por evento**: pasa en el arranque, sin ningún panel
  conectado, y se queda caída toda la sesión. Se pregunta: ruta nueva `GET /api/host_status`,
  con token y **no** solo-loopback (un panel de LAN también necesita saberlo, y un número de puerto
  no es un secreto). El panel la pide en cada (re)conexión, no una vez al arrancar: una reconexión
  puede ser otro OBS.
- **Los `postCmd` mudos de los 6 editores eran 22, no 28**: el 28 de s97 era el grep en bruto, que
  contaba las 6 líneas de `import`. Vuelve a pasar lo mismo que ya está escrito en Patterns —
  contar sitios, no apariciones.
- **La regla de loopback tenía dos copias a punto de separarse.** El Browse se quedó fuera del arreglo
  de s96 precisamente porque `IS_LOCAL` estaba declarado suelto en `app.js`; ahora es `is_local.mjs`,
  con la regla del host anotada al lado.
- **Una comprobación de la sonda pasó midiendo una página vacía**: la sección de triggers del diálogo
  se llama **Control** (`settings_nav.mjs`, id `control`), y buscarla por "triggers" no selecciona
  nada — el `.tg-warning` ausente se leía como "no hay aviso, correcto". Lo destapó el caso contrario,
  no la revisión. Lleva guarda.
- **Y un `dev_server` mío, dejado corriendo de una comprobación a mano, ganó el puerto :8765 a los de
  la sonda**, que entonces avisó de un puerto OSC que nadie había ocupado. Es la carrera de puerto de
  s81 con otro disfraz: el proceso huérfano, no el encadenado.
- **La sonda arranca Chrome dos veces** (el estado del host se lee al conectar, así que la respuesta
  tiene que estar puesta antes de abrir la página): perfil propio, esperar a que el proceso muera de
  verdad y a que el puerto CDP quede libre. Sin eso, el segundo arranque sale como "no CDP port" y no
  tiene nada que ver con el producto.
- **Baselines**: host **2507 assertions en 518 test cases** (era 2460/515); UI **295 tests en 36
  archivos** (era 286/34); core **962/259** sin tocar.
- **Desplegado dll + UI**; lo sustituido en `.archive/deploy-backups/2026-08-13-notice-defects/`.
  **Smoke en vivo PENDIENTE** (ver TODO).
- **Vocabulario inventado retirado del código** (petición del usuario al cerrar): la decisión de s97
  sobre "cabina"/"operador" solo se había aplicado a `state.md`. Contados de la sustitución y no del
  grep: **70 sitios en 41 archivos** entre `host`, `core`, `tools/debug` y `examples`; queda **cero**
  ("operator" solo sobrevive como palabra clave de C++). El primer grep enseñaba ~45: las sondas
  aportaban más de lo que se veía en la primera pasada. Sustituido por lo que el código distingue: loopback, la máquina que corre
  OBS, el panel, lo que está en pantalla.
- **Uno de los 45 no era un comentario sino texto que ve quien usa el panel**: `plugins_local_only`
  decía "from the booth". Cambiarlo obligó a tocar `smoke_plugins_phase3.py:203`, que afirmaba el
  texto por `includes('booth')` — una cadena de UI afirmada en una sonda es un acoplamiento que no
  estaba anotado en ninguna parte.

