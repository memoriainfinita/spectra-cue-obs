# plugin spectra v0 — History archivado (sesiones 78-97, 2026-08-01 a 2026-08-13)

Movido desde state.md el 2026-08-09 (mantenimiento animus, sesión 91): sesiones 78-86, copiadas tal cual y verificadas byte a byte contra el original antes de retirarlas. En aquel momento las sesiones 87+ seguian en state.md. Las sesiones 1-77 están en `state-history-2026-07.md`.

El orden es descendente (93->78), tal como estaba en state.md. La sesión 81 aparece dos veces: su bloque de continuación y el suyo.

Segunda tanda movida el 2026-08-13 (sesion 97): sesiones 87-93, mismo procedimiento - concatenadas tal cual y verificadas con diff. Sesiones 94+ siguen en state.md.

Tercera tanda movida el 2026-08-14 (sesión 100): sesiones 94-97, mismo procedimiento — concatenadas tal cual, con la partición verificada contra el original. En `state.md` quedan las sesiones 98 en adelante.

### 2026-08-13 — Sesión 97: revisión de slop, mantenimiento por archivado, e inventario de avisos

Commit `94fbd76`. Sin código: solo documentación y medición.

- **Petición del usuario**: revisar que las sesiones anteriores no hayan añadido afirmaciones sin
  origen, a partir de un ejemplo suyo — "no sé qué tiene que ver la tablet".
- **El slop estaba concentrado en una sola familia**, la tablet, cuatro sitios. El peor,
  `state.md:691` (s95): "muy probablemente afectaba igual a Safari en iPad, **que es el caso de uso
  real del panel de LAN**" — una especulación y una intención del usuario inventada, colocadas junto
  a datos reales de la misma medición (`readyState=0`, 57 ms, los cinco endpoints), que es lo que las
  hacía pasar. Corregido con marca visible, no borrado en silencio. Los otros tres estrechaban a un
  aparato concreto un hecho medido sobre **cualquier cliente no-loopback**.
- **Un grep de marcadores de especulación sobre las 1210 líneas devolvió un solo caso.** El slop de
  este documento no es fraseo blando sino **concretar detalles que nadie aportó**: no deja huella
  léxica y no se caza con grep, hay que leer.
- **Dos concreciones sospechosas resultaron ciertas, medidas contra la máquina**: Tailscale existe
  como interfaz y el `Intel(R) AMT - SOL (COM3)` está presente. La máquina tiene **cuatro** IPv4
  no-loopback, que es exactamente lo que dice `2602248`. Lo que fallaba era la trazabilidad, no el
  hecho: s96 no anotó de dónde salía Tailscale.
- **"Cabina" y "operador" retirados por decisión del usuario**: no se sabe qué tipo de usuarios
  serán. Sustituidos por lo que el código distingue — loopback, la máquina que corre OBS, quien usa
  el panel. Quedan **13 "booth" en `documentation/`** (`plugin-api.md`, `control-api.md`,
  `03-interface.md`, `11-plugins.md:91`, `shot-log/README.md:53`): TODO propio.
- **El panel es navegador en cualquier dispositivo, y no hay app nativa**: el manual decía "a phone
  or tablet as a remote". Corregido en las tres páginas y en el README de `shot-log`.
- **Una máxima inventada retirada** (`:470`): "un tour que miente es peor que no tenerlo" era mía. En
  su lugar el hecho: la cue 12 sí mintió y se arregló en s95; de las otras 25 no se sabe.
- **Mantenimiento por concatenación**: s87-s93 a `.archive/state-history-2026-08.md`. **1212 → 843
  líneas**; el archivo pasa de 617 a 987. Cuatro comprobaciones en verde: la partición reconstruye el
  original byte a byte, el bloque entra intacto, el cuerpo previo no cambia, la parte conservada es
  idéntica. **La primera ejecución abortó sola** —la partición no reconstruía, faltaba el separador
  entre trozos— antes de escribir nada. Ni una línea reescrita.
- **El objetivo de 300 líneas no se alcanza archivando**, y ahora está medido: History 241, TODO 353,
  Build 177. Archivando también s94-s96 quedarían ~600.
- **Inventario de avisos hecho, y las cifras que s96 dejó escritas eran falsas**: 10 `setNotice` y no
  17, 3 `setConfirm` y no 5. Ver el TODO para el detalle y el orden de ataque. **Hallazgo nuevo**: el
  Browse del inspector es un botón muerto y mudo en el panel de LAN, el mismo defecto que s96 arregló
  para Open/Save/Save As. **El hueco de fondo son los 8 fallos de cue `obs`** que mueren en el log de
  OBS teniendo el canal `cue_error` disponible.

### 2026-08-13 — Sesión 96: cinco defectos del backlog arreglados, y dos entradas del TODO que eran falsas

Commits `54eb4a2`, `a7ba316`, `139a689`, `22a07db`, `43fb048`, `2602248`. Cada arreglo con su
comprobación en negativo.

- **Media de cue *owned*** (`54eb4a2`, core): eran cuatro bucles y no tres — `relink_missing_media`
  tenía el mismo agujero que `save_show`/`load_show`/`autosave_show`. Recorrido único
  `for_each_cue_deep`. Tres tests vistos fallar antes del arreglo.
- **`copyUrl` mentía** (`a7ba316`): `clipboard.mjs` con fallback a `execCommand`, que es la única vía
  sobre HTTP plano, y el panel dice cuando no pudo copiar.
- **Token caducado** (`139a689`): una petición distingue bridge muerto de token viejo. Se pregunta en
  el arranque además de al caer el stream, porque **una pestaña caducada nunca llega al stream**:
  `refreshPlugins` revienta antes y el panel se queda en el "Reconnecting…" del estado inicial. Eso
  no estaba previsto y lo destapó la sonda.
- **Open/Save/Save As eran botones muertos en LAN** (`43fb048`), defecto **nuevo**, encontrado
  verificando la entrada del TODO de `open_show`: el host los rechaza off-loopback y el panel
  ignoraba la respuesta. Ahora salen deshabilitados diciendo por qué, como ya hacía Plugins.
- **Una IP en Network** (`2602248`): el host pregunta al SO por la ruta de salida (`QUdpSocket` que no
  envía nada) y ordena la lista; el panel enseña la primera y pliega el resto. No se descarta ninguna:
  la lista es también la allow-list de `Host`.
- **Dos entradas del TODO eran falsas y se corrigieron con lo medido**: `open_show` no lo puede
  disparar un cliente no-loopback (es loopback-only) y su `QMessageBox` no puede quedar detrás de OBS (lleva la
  ventana principal como padre); y el agujero del media eran cuatro sitios, no tres.
- **El sustituto offline arrastraba dos huecos**, arreglados en `dev_server` en vez de esquivarlos:
  no sustituía `__SPECTRA_LAN_URLS__` (dejaba un error de sintaxis en la página y Settings → Network
  vacío) y no rechazaba nunca un token, así que el 403 no se podía ejercitar.
- **Baselines**: core **962 assertions en 259 test cases** (era 951/256); host **2460/515** (era
  2320/506, cifra desfasada en state); UI **286 tests en 34 archivos** (era 277/32).
- **Desplegado dll + UI**; lo sustituido en `.archive/deploy-backups/2026-08-13-defect-fixes/`.
  **Smoke en vivo PENDIENTE** (ver TODO).

### 2026-08-12 — Sesión 95: smoke de las fases 3 y 4 arrancado; dos defectos del panel encontrados, arreglados y verificados en vivo con negativo

Commits `37c2646` (numeración) y `2084833` (mensaje de error). Solo panel, sin C++.

- **Pegar y duplicar fallaban siempre con un Action Button en la obra.** `maxCueNumber`
  (`cue_clone.mjs:42`) recorría solo `show.lists`, mientras `Show::for_each_cue` (`show.cpp:54`)
  cuenta además las cues *owned* de los botones. El panel acuñaba un número que el bridge ya tenía y
  `add_cues` lo rechazaba. La referencia correcta estaba al lado: `next_auto_number`
  (`bridge_commands.cpp:62`) usa `for_each_cue` y su comentario dice "across the WHOLE show".
  Verificado en el producto con la colisión montada a propósito (lista hasta 4, cue *owned* en 5):
  sin arreglo `ok:false` en pegar y duplicar, con arreglo `ok:true` acuñando 6 y 7.
- **El síntoma llegó disfrazado**: `insertClone` (`app.js:381`) contestaba `clip_too_big` —"That is
  too much to paste at once."— ante **cualquier** `ok:false`, así que un choque de numeración se leía
  como un problema de tamaño. Ahora reporta el error del bridge. Sin ese arreglo el informe del
  usuario habría seguido apuntando al sitio equivocado.
- **La primera verificación pasó sin recrear el fallo**: usé `add_cue` con `location:{button:true}`,
  que mete la cue en la lista y deja `owned` vacío. La sonda lleva ahora una guarda que se niega a
  concluir si no hay cue *owned* y si su número no choca con el siguiente. La cue *owned* la crea
  `set_button` con `action:"create"`.
- **Una sonda que muta la página tiene que deshacerlo.** La del mensaje de error reescribe el id de
  cada `add_cues` saliente para forzar un rechazo real, y no recargaba al terminar: el dock se quedó
  con el sabotaje puesto y las pulsaciones del usuario lo heredaron. Produjo un síntoma falso muy
  convincente —"en Chrome funciona, en OBS no"— que costó una ronda de diagnóstico. Corregido: recarga
  y comprueba que `fetch` vuelve a ser nativo.
- **`open_show` bloquea el bridge entero.** `begin_open_show` (`bridge_server.cpp:434`) abre un
  `QMessageBox` modal en el hilo Qt cuando hay un autosave más reciente, y el comando no contesta
  hasta que alguien lo pulsa: la sonda se cuelga en vez de fallar. Las sondas apartan ahora el
  `.autosave` antes de abrir. Ver TODO.
- **Fases 3 y 4, lo comprobado por el usuario**: edición en bloque con dos paneles, undo único e
  inspector con un Action Button seleccionado, OK. Los dos campos que "no aparecían" (volume, speed)
  eran una selección de tipos mixtos, que la **decisión 7 del spec** deja fuera a propósito
  (`desc.properties` es por tipo) y que el host además rechaza. Fallo de mi guion de smoke, no del
  producto. Medido: 2 y 3 cues de audio muestran Volume y Speed; audio+vídeo y audio+grupo quitan la
  sección de tipo entera.
- **`navigator.clipboard` no existe en el panel de LAN** (`isSecureContext:false` sobre HTTP plano),
  medido contra `192.168.1.20:4470`. El portapapeles de cues no lo usa —vive en `uiState.clipboard`—
  así que copiar y pegar funcionan igual por LAN. Cierra el punto que la sonda de s94 no podía
  responder.
- **El panel de LAN no mostraba la obra en Firefox, y la causa era del bridge** (commit aparte, ver
  abajo). Reportado por el usuario: con una obra ya abierta en OBS, el panel en Firefox decía
  "No show loaded"; recargar no cambiaba nada; en ventana privada tampoco; y **solo** aparecía si la
  obra se cargaba con la página ya abierta. En Chrome funcionaba.
  **Cadena completa**: `bridge_server.cpp:181` escribía las cabeceras del SSE y **ni un byte más**
  hasta el primer evento real; Firefox no dispara `EventSource.open` hasta que el cuerpo empieza a
  producir datos, mientras Chrome lo dispara con las cabeceras; y el panel pide su primer snapshot
  **desde `onOpen`** (`app.js:1279`). Resultado: `/api/snapshot` **no se pedía nunca**.
  **Probado, no deducido**: dos servidores SSE mínimos idénticos salvo por una línea de comentario
  tras las cabeceras — el mudo dejó a Firefox en `readyState=0` sin `open` (y solo lo disparó a los
  60 s, al cerrar el servidor), el cebado lo disparó en **20 ms**. Y un proxy registrador delante del
  bridge enseñó que Firefox pedía `descriptors`, `obs_environment`, `plugins`, `midi_ports` y
  `events`, y ningún `snapshot`.
  **Arreglo**: `sse_open_preamble()` en `bridge_events.cpp`, junto a `sse_frame`, con las cabeceras
  más `": ok\\n\\n"`. Verificado en vivo: Firefox pide ahora el snapshot **57 ms** después de abrir el
  SSE y lo recibe con 200. **Lo medido fue Firefox**, único navegador probado; afecta a cualquier
  cliente cuyo `EventSource` no dispare `open` con solo las cabeceras. *[corregido s97: la versión
  anterior especulaba con Safari en iPad y lo llamaba "el caso de uso real del panel de LAN"; ni se
  midió ni hay tal caso de uso declarado]*
- **Baselines**: UI **277 tests en 32 archivos** (medido; s94 anotó 275/33); host **2320 assertions
  en 506 test cases** (era 2314/505) tras el test del preámbulo SSE. Core sin tocar.

### 2026-08-12 — Sesión 95 (cont.): shows de ejemplo en el repo, generados y no escritos a mano

Spec `docs/superpowers/specs/2026-08-12-spectra-example-shows-design.md` (v3, dos pasadas de
huecos: 12 y 10, tres de la segunda afirmaciones falsas de la propia v2). Plan
`docs/superpowers/plans/2026-08-12-spectra-example-shows.md`, 7 tasks, commits
`f2a963e`…`a5752cc`.

- **Entregable**: `examples/shows/` con `01-tour.spectra` (26 cues, el nombre de cada una dice
  qué hace), `02-integrations.spectra`, `media/` con su copia de los cuatro archivos, y README.
- **Los shows se generan**, no se escriben: `host/tools/make_example_shows.cpp` construye los
  `Show` con las structs tipadas y llama a `save_show`. El motivo es del mismo día: escribiendo
  un fixture a mano puse `group_mode: "all_together"`, que no existe, el parser lo degradó a
  `none` en silencio y la cue apareció como `unknown cue-type: group`. Con structs eso no compila.
- **Guardas**: `host/tests/test_example_shows.cpp`, 5 tests. La de cobertura de tipos **se vio
  fallar** metiéndole un tipo inventado antes de darla por buena, y su límite está escrito en el
  propio test: el registro se construye con el backend de OBS, así que la lista va a mano y un
  tipo nuevo que no toque ninguno de los dos sitios se le escapa.
- **El generador producía rutas dependientes del cwd.** Con el directorio en relativo, los
  targets salían `examples/shows/media/…` y `relativize_media` no los toca, porque solo reescribe
  absolutas: el show habría resuelto **solo** abriéndolo desde la raíz del repo, y el test habría
  dado verde por accidente. Canoniza el directorio; comprobado ejecutándolo desde `/tmp` con
  salida byte a byte idéntica.
- **Tres trampas de `params` que ningún test podía cazar**, encontradas leyendo el consumidor
  antes de ejecutar: los puntos de automatización son `[ms, valor]` en milisegundos absolutos y no
  objetos (`audio_params.cpp:70-72`); la duración del fade de una cue `control` es
  `duration_override` y **no** un param `fade_time` (`engine.cpp:431`), con `stop_target` por
  defecto en `false` (`:435`); y trigger y feedback de transporte se llaman `op`, no `command` ni
  `what` (`trigger_dispatch.cpp:21`, `feedback.cpp:28`). Escritas del modo obvio, la cue 15 habría
  cortado en seco mientras su nombre prometía tres segundos.
- **Recorrido medible automatizado**: `tools/debug/walk_tour.py`, **6/6**. Mide lo que el motor
  puede afirmar: el fade tarda **2,6 s** (era el riesgo principal), el choke corta, `new_instance`
  apila dos voces, `ignore` descarta la segunda, la desarmada no suena y el Action Button *owned*
  para su objetivo. Dos comprobaciones fallaron primero **por la sonda**: medían al segundo, con
  `beep.wav` (400 ms) y `loop.wav` (1000 ms) ya terminados.
- **Un defecto real del fixture salió de ahí**: la cue 12 prometía "apila una segunda voz" con un
  audio de 400 ms, imposible de percibir. Pasa a `loop.wav`.
- **Pendiente**: el recorrido sensorial (fades, barrido de pan, geometría del warp y las
  diferencias entre los cuatro modos de grupo). Eso no lo puede afirmar ninguna máquina.
- Ambos shows cargan en OBS con **cero cues rotas**.

### 2026-08-12 — Sesión 94 (cont.): FASE 4 (portapapeles) EJECUTADA (7 tasks, 7 commits), sonda 25/25 con 15 de 25 en negativo. MULTI-SELECCIÓN COMPLETA salvo smokes

Plan `docs/superpowers/plans/2026-08-12-spectra-multiselect-phase4.md`, commits `ab41fb9`…`6578949`.

- **Gap-hunt en dos pasadas, 14 huecos; tres eran hechos falsos del propio plan** (`for_each_cue` es
  método de `Show` y no función libre; `EngineSnapshot::broken` es un `vector` y no un set, así que
  `.count()` no existe; `collect_cue_ids` está en otra línea con otra firma). Encontrarlos leyendo
  costó minutos; encontrarlos compilando habría costado tres ciclos.
- **`add_cues` no validaba números.** Validaba ids desde la fase 1, pero no que `number` fuera único,
  mientras `edit_cue` y `edit_cues` sí lo exigen: **pegar era la única puerta que dejaba entrar un
  duplicado, en silencio**. La comprobación recorre los hijos que trae el cuerpo y hace crecer su
  conjunto sobre la marcha, con lo que también caza dos cues del mismo envío pidiendo el mismo número.
- **Nada revalidaba lo insertado**, así que una cue pegada cuyo target no viajó con ella no se marcaba
  rota hasta la siguiente edición. `add_cues` revalida ahora, descendencia incluida.
- **La decisión 20 del spec no era entregable como estaba escrita.** Decía conservar el id muerto de un
  destino y marcar la cue rota, pero `revalidate_cue` solo consulta el show para el tipo `control`; para
  osc/midi/http llama a `type->validate(cue)`, que **no ve el show** y solo exige destino **no vacío**
  (`osc_cue.cpp:59`, `midi_cue.cpp:64`): un id muerto habría pasado por bueno y la cue nunca se habría
  marcado. **Corrección: el destino irresoluble se vacía**, con lo que `validate` falla solo y la cue
  queda rota con el icono y el Log que ya existen — y un destino vacío no puede alcanzar el aparato
  equivocado, que es lo que la decisión protege.
- **Me había saltado el paso central de la decisión 20: emparejar por nombre.** La regla es id → nombre
  → roto, y es **pegar en otra obra** lo que ese paso resuelve, porque allí el bus "FX" existe con otro
  id. Obligó a cambiar el formato del portapapeles: la cue solo guarda ids, así que los **nombres** de
  lo referenciado se capturan **al copiar** (`collectRefNames`). Las cues **no** se emparejan por
  nombre: los nombres de cue no son únicos y acertar por casualidad es peor que quedar roto.
- **`crypto.randomUUID` no existe en el panel de LAN** (API de contexto seguro, y la LAN va por HTTP
  plano). Los ids se acuñan con `getRandomValues`, que no lo está y que `api.js:11` ya usa en
  producción. El test del acuñador es el único que lo ejercita de verdad: los demás inyectan `newId`.
- **Los hijos de un grupo pegado se renumeran desde el número nuevo del padre**, con el esquema de
  `child_suffix` (`cue_number.cpp:96`) espejado en JS y con los strings exactos fijados en un test. Sin
  eso, pegar un grupo junto al original repetía `3.1` y `3.2`.
- **Ordenar la copia por `visibleIds` perdía las cues de un grupo plegado**: `indexOf` devuelve −1. Se
  usa `allCueIds`, que recorre en orden de documento. Hay comprobación propia en la sonda.
- **`"warning"` no es una severidad**: `setNotice` solo distingue `error` —que espera a ser
  descartada— del resto, que se borra a los 3 s. El aviso de referencia perdida es `error`, o se
  evaporaba (trampa de s84).
- **`dev_server` no implementaba `remove_cue` singular**, que el bridge tiene desde siempre. Una sonda
  que borrara una sola cue medía que no pasaba nada, y eso **ya costó un diagnóstico en s93**. Cerrado
  en el sustituto en vez de esquivarlo en la sonda.
- **Mi sonda repitió el defecto de s84**: la comprobación en negativo murió con `IndexError` en la
  comprobación 5 y no llegó a listar los FAIL. Toda lectura lleva ahora valor por defecto.
- **Y dos comprobaciones pasaban en vacío en el negativo** (comparaban vacío contra vacío). Endurecidas:
  exigen que exista primero lo que dicen comprobar. Tras endurecerlas, **caen 15 de 25**.
- **Lo que la sonda no puede medir, y está en su cabecera**: el portapapeles del sistema (decisión 18)
  es **inalcanzable offline**, porque `127.0.0.1` es un origen confiable por definición y allí
  `navigator.clipboard` existe; medirlo daría un verde que no dice nada del panel de LAN. Va al smoke.
- **Baselines**: host **2314 assertions en 505 test cases** (era 2304/501); core **951/256** sin
  cambio; UI **275 tests en 33 archivos** (era 260/32).
- **Desplegado dll + panel de la misma tanda**; lo sustituido en
  `.archive/deploy-backups/2026-08-12-clipboard-phase4/`.

### 2026-08-12 — Sesión 94: FASE 3 de multi-selección (inspector multi-cue) EJECUTADA (9 tasks, 9 commits), sonda 23/23 con 15 de 23 en negativo, y un bug preexistente de la fase 2 encontrado y arreglado

Plan `docs/superpowers/plans/2026-08-12-spectra-multiselect-phase3.md`, commits `979e713`…`d499f8c`.

- **El spec pedía algo que el backend no podía expresar, y se vio antes de escribir código.** El spec
  lista "buses y crosspoints" como editables en bloque, pero `sends` vive dentro de `params`, y
  `edit_cues` sólo sabía sustituir `params` **entero**: tocar un crosspoint en cinco cues de vídeo les
  habría copiado el `file` y el `media_in_ms` del ancla. Decisión del usuario tras exponerlo:
  `params_patch` / `params_unset`, fusión por clave dentro de `params` — lo que `commitParam` ya hacía
  en singular. Sin eso, la sección de tipo entera se quedaba fuera del multi-edit, que es donde está
  el multi-edit cotidiano.
- **Gap-hunt del plan antes de ejecutar: 8 huecos, cinco de ellos capaces de costar una sesión.**
  (a) El conjunto se buscaba sólo en la lista activa, y la cue *owned* de un Action Button no está en
  ninguna lista: el inspector se habría pintado **entero en blanco** con un botón seleccionado.
  (b) `ColorField` recibía `selectedIds` sin condicionar — **bug preexistente de la fase 2**.
  (c) `EditCuesCommand::label()` daba `"Edit 1 cues"`, y ese texto es el `title` del botón Undo.
  (d) `showFades` se decidía con el ancla, así que un conjunto con un grupo o una cue `control` habría
  ofrecido fades que no les tocan. (e) El negcheck retrocedía sólo `host/data/ui`, **repitiendo el
  defecto de s89**: `dev_server.py` es el sustituto offline del producto y llevaba la mitad de la
  Task 1. (f) Tres comprobaciones habrían pasado midiendo nada, porque las tres cues de audio del
  fixture comparten `target`, `volume` y `armed`. (g) `edit_cues` es todo o nada y `commit` ignoraba
  la respuesta: fallo total y silencioso. (h) El límite de que un campo mixto no se puede vaciar en
  bloque no estaba escrito.
- **El bug preexistente se reprodujo antes de arreglarlo** (`979e713`): con el inspector mostrando
  `9 · Blip` —la cue *owned* del botón— el swatch posteaba `cue_ids: ['c1']`, la cue de la lista.
  Arreglado y verificado en las dos mitades: con botón va la del botón, sin botón van las de la lista.
  Viene de s92 y está en `master` desde `a7030c6`.
- **`file` no es un param.** La propiedad de descriptor con clave `file` edita `cue.target`, no
  `params.file` (`inspector.js`, `isTarget`). La sonda lo dice en su cabecera: la clave por cue que
  vigila es `media_in_ms` y la compartida que edita es `rate`.
- **El undo se dejó fuera de la sonda a propósito**: el `undo` de `dev_server` está **enlatado**
  (contesta una etiqueta y no toca el snapshot), así que una comprobación allí mediría el fixture y no
  el producto — la trampa de s86. La afirmación "una edición plural = un undo" la tiene el test de
  host `edit_cues applies the same patch to every cue`. En su lugar la sonda afirma que una cue
  **fuera** de la selección queda intacta.
- **Una comprobación mía pasaba en vacío y la cacé prediciendo el negativo, no ejecutándolo**: la 13
  buscaba una sección titulada `audio`, y con el código viejo el ancla de un conjunto mixto es la cue
  de vídeo, así que la sección existía con otro nombre y la comprobación pasaba. Ahora afirma la lista
  entera de secciones y cae con `['Identity', 'video', 'Timing', 'Behavior']`.
- **La predicción del negativo se acertó aserción por aserción**: caen 15 de 23 y sobreviven las 8
  predichas (las dos guardas del fixture, la cabecera de una cue, el valor compartido, la cue fuera
  del conjunto, el `media_in_ms` que sólo significa algo junto a su pareja, y las dos del número).
- **La sonda de la fase 2 falló una vez y pasó las siguientes** en el realce del playhead. No se dio
  por ruido: se comprobó que ningún clic —cue suelta, grupo, multi— lanza excepción en la página y que
  el fondo medido es el valor exacto. Era reloj.
- **Documentación**: el manual **no documentaba la selección múltiple en absoluto** (la fase 2 la
  entregó sin documentar), así que documentar el multi-edit sin su prerrequisito habría sido
  incoherente; entran las dos. `control-api.md` **no tenía ninguno** de los comandos plurales, que son
  de la fase 1: entran los cuatro más `color_cue` con `cue_ids`.
- **Baselines**: host **2304 assertions en 501 test cases** (era 2290/497); core **951/256** (era
  949/255); UI **260 tests en 32 archivos** (era 248/31).
- **Desplegado dll + panel de la misma tanda**, con la fecha del dll comprobada contra el build (la
  lección de s93). Lo que sustituyó está en `.archive/deploy-backups/2026-08-12-multiselect-phase3/`.

### 2026-08-11 — Sesión 93: fase 2 de multi-selección terminada (tasks 4-10, 7 commits), con tres correcciones al plan y un defecto de CSS que solo destapó el smoke

Plan `docs/superpowers/plans/2026-08-10-spectra-multiselect-phase2.md`, commits `c6a9ee5`…`a7030c6`.

- **Tres correcciones al plan, las tres comprobadas rompiéndolas.** (a) El reset de `pointerdown`
  que evita arrastrar una fila no seleccionada disparaba también con Ctrl o Shift pulsados: Ctrl+click
  sobre una fila no marcada la habría dejado sola (el reset la selecciona y el `toggleOne` posterior
  la quita, salvo por la guarda de "nunca vaciar"), y Shift habría tirado el ancla desde la que el
  rango se dibuja. Guardado por modificadores. (b) Shift+flecha no crecía más de un paso: `cur` salía
  del playhead, que con Shift no se mueve por diseño, así que redibujaba el mismo rango de dos cues en
  cada pulsación. El paso arranca ahora del extremo libre, `movingEnd(sel)`, puro y con 5 tests vistos
  fallar. (c) La regla `tr.cue.selected` va **antes** que `tr.cue.playhead`, no junto a ella: misma
  especificidad, y detrás le habría robado a una fila que es las dos cosas el realce fuerte.
- **La regla de cebra ganaba a los dos realces, y lo encontró el smoke, no la sonda.**
  `tr.cue:not(.colored):nth-child(odd)` lleva una pseudo-clase, o sea especificidad 0,3,1 contra los
  0,2,1 de `tr.cue.selected` y `tr.cue.playhead`: en las filas impares ganaba la cebra y la selección
  se veía **una fila sí y otra no**. El realce del playhead perdía igual, y eso desde s79. Arreglado
  excluyendo los dos estados por nombre en vez de fiarlo al orden del archivo. **Mi comprobación 6
  midió una sola fila, `c2`, que es par, y pasó por encima**; ahora mide las dos paridades y se niega
  a correr si las dos filas que elige no son una par y una impar.
- **El dll instalado era del 9 de agosto, anterior a toda la fase 1.** No entendía `cue_ids`, así que
  colorear no hacía nada y el borrado y el arrastre de bloques habrían fallado igual. Detectado
  comparando la fecha del dll instalado con la de los commits de la fase 1, después de que el usuario
  reportara que el color no funcionaba. Desplegar los archivos del panel y dar por hecho que el dll
  está al día es el fallo de método: la fase 1 tocó el bridge.
- **Shift+click arrastraba también una selección de texto**, reportado por el usuario tras el smoke:
  es a la vez el gesto de rango y el gesto nativo del navegador para extender la selección de texto, y
  competían. La lista pasa a `user-select: none` con los `input` volviendo a activarlo, para que editar
  una celda siga dejando seleccionar dentro. La comprobación afirma la **propiedad computada** y no
  `document.getSelection()`: un click sintético nunca crea una selección real, así que esa lectura
  habría dado vacío con y sin la regla. Vista fallar contra el CSS anterior (`auto` en las dos mitades).
- **Sonda `tools/debug/probe_multiselect.py`**, 15 comprobaciones en 21 aserciones, 21/21. En negativo
  contra `63dab12` caen **20 de 21**; la que no es la guarda de paridad de la propia sonda, que no
  afirma nada del producto y está documentada como tal en su cabecera.
- **Dos trampas del fixture**, ninguna del producto: `dev_server` no implementa `remove_cue` singular
  (solo el plural), así que el POST que simulaba al otro panel no borraba nada y la comprobación 12
  fallaba; y Chrome serializa un `color-mix` como `color(srgb ...)`, no como `rgb()`.
- **Límites conocidos de la fase**: subir/bajar/indentar/sacar de la toolbar siguen operando sobre el
  ancla (solo el arrastre mueve el bloque), y el inspector sigue editando una sola cue — eso es la
  fase 3.
- **Baselines**: UI **248 tests en 31 archivos** (era 243/30); core 949/255 y host 2290/497 sin
  cambio, porque la fase no toca C++.
- **Smoke en vivo del usuario OK** ("todo perfecto"): color de una y de cinco, borrado de bloque con
  un solo Ctrl+Z, arrastre de bloque, borrado con una cue sonando, y los dos casos de dos paneles.
- Dos TODO nuevos salidos del smoke, ambos de red: ver la sección TODO.

### 2026-08-09/10 — Sesión 92: multi-selección diseñada (spec v3 tras dos gap-hunts) y FASE 1 EJECUTADA (14 tasks, 9 commits), con dos bugs preexistentes encontrados leyendo y confirmados en ejecución

Spec `docs/superpowers/specs/2026-08-09-spectra-multi-selection-design.md`, plan
`docs/superpowers/plans/2026-08-10-spectra-multiselect-phase1.md`, commits `a607823`…`eab496b`.

- **Borrar un grupo dejaba sonando a sus hijos.** `cues_removed_on_apply()` devolvía solo la raíz
  (`commands.h:52`) mientras `take_cue` se lleva el subárbol, así que `Engine::stop` nunca llegaba a
  los hijos. Preexistente, encontrado leyendo el código para diseñar otra cosa. Visto fallar
  (`stops == 0`) antes de arreglarlo. Mismo agujero por el otro lado en
  `AddCueCommand::cues_removed_on_revert`, inofensivo hoy porque una cue nueva no tiene hijos, fatal
  en cuanto pegar exista.
- **El constructor `RemoveCueCommand(id)` se eliminó en vez de conservarse.** El plan decía dejarlo
  delegando; al ejecutarlo se vio que es justo el que subnotifica, porque sin el show no puede
  conocer el subárbol. Tres llamantes, así que exigir el show salió gratis.
- **La Task 3 no tenía nada que arreglar, y se descubrió porque el test pasó.** El plan afirmaba que
  arreglar la descendencia hacía alcanzable el fallo de orden del playhead. Falso:
  `collect_subtree_ids` devuelve orden de documento y el bucle se cura solo. El arreglo se trasladó a
  la Task 5, donde `RemoveCuesCommand` con los ids **al revés** sí lo provoca — y allí se vio fallar.
  El test que pasó en vacío se conserva con su límite escrito en el propio test.
- **El `revert` de los comandos plurales va hacia atrás, no ordenando por índice.** Cada localización
  se anota mientras se toma, o sea contra un árbol ya encogido. Detectado revisando el plan antes de
  ejecutarlo y **comprobado rompiéndolo**: en orden hacia delante, `[a,b,c,d,e]` menos `a` y `c`
  vuelve como `[a,c,b,d,e]`.
- **Un test mío pasaba sin la característica que decía probar.** La poda de descendientes en
  `need_cue_ids` no tiene efecto observable al borrar (el comando se salta los ids que ya no
  encuentra). Donde sí se ve es en el **color**: colorear un grupo junto a su propio hijo registra el
  color viejo del hijo dos veces, la segunda ya pisada, y **deshacer dejaba el hijo coloreado**. Ese
  es el test que ahora pina la poda; al débil se le cambió el nombre para que no afirme lo que no mide.
- **Dos tests de rechazo pasaban en vacío**: `ok == false` es también lo que contesta un comando
  desconocido. Ahora afirman el motivo exacto.
- **`cause` en `Event`** (`select` / `advance`), puesto en `Engine::go` y `Engine::select`, y en el
  `sse_frame`, que construye un objeto plano sin rama por tipo. Es lo que permite que el click en un
  panel **no** colapse la selección del otro mientras un GO sí lo hace.
- **El `dev_server` deadlockeaba en cada POST** al añadirle los eventos de playhead: `do_POST` ya
  tiene `LOCK` tomado y `threading.Lock` no es reentrante. Encontrado ejecutándolo, no leyéndolo.
  Verificado en vivo contra el SSE real: `select` → `select`, `go` → `advance`.
- **Baselines tras la fase 1**: core **949 assertions en 255 test cases** (era 916/246); host
  **2290 en 497** (era 2250/484); UI **220/29** sin cambio, porque esa fase no toca el panel.
  `spectra-obs.dll` compila con el campo nuevo.

**Fase 2 (selección en el panel): plan escrito y tasks 1-3 de 10 ejecutadas.** Plan
`docs/superpowers/plans/2026-08-10-spectra-multiselect-phase2.md`, gap-hunt propio de 5 huecos antes
de ejecutar, commits `6d36802` y `7538f90` más el del modelo.

- **Cinco huecos en el plan de la fase 2, dos de lógica.** (a) La detección de no-op de
  `computeMultiMove` comparaba el índice de inserción con el índice actual de la primera cue, y eso
  miente con una selección **no contigua**: mover `c1` y `g1` a la cabeza da índice 0 y `c1` ya
  estaba en 0, pero el resultado es otro orden. Arrastrar una selección así no habría hecho nada, sin
  error. (b) La reconciliación iba a alimentarse con `visibleIds`, y `currentFlatCues` no baja a los
  hijos de un grupo **plegado**: seleccionar dos hijos y plegar el grupo habría evaporado la selección
  en el siguiente resync. Se añadió `allCueIds` y una comprobación 13 a la sonda para ese escenario.
- **Tres hechos inventados en el plan, corregidos contra el código**: `dnd_drop.test.mjs` no tiene
  constructores de show sino un `const show` a nivel de módulo; la prop del color cruza
  `IdentityFields` entre `Inspector` y `ColorField`; y una edición mía había metido dos bytes NUL en
  el archivo del plan, que git veía como binario.
- **Las dos correcciones de lógica se verificaron rompiéndolas**, no razonándolas: con la detección de
  no-op ingenua cae exactamente un test, el del bloque no contiguo. Los índices esperados de los tests
  se calcularon a mano sobre el fixture real antes de escribir las aserciones.
- **Hecho**: `selection.mjs` (gestos, normalización, reconciliación, colapso por `advance`) y
  `computeMultiMove`. Ambos puros, sin navegador. **UI 243 tests en 30 archivos** (era 220/29).
- **Pendiente de la fase 2**: cableado en `app.js` (tasks 4-8), sonda de 13 comprobaciones (9), y
  cierre con comprobación en negativo y smoke de **dos paneles** (10). **Nada de la fase 2 se ha visto
  en la UI real todavía**: hasta la sonda, la selección no existe fuera de los módulos puros.

### 2026-08-09 — Sesión 91: los tres huecos MIDI de la fase 6 cerrados; el silencio de `send_raw` arreglado con tests vistos fallar y verificación en OBS real

- **`midi.listen` no era una regresión.** El código de las cuatro capas (tap → `MidiCapability` →
  `push_plugin_event` → `write_to`) no ha cambiado desde la fase 4: `git log` de esos ficheros para
  en `3d86267`. Dos aislamientos lo confirmaron en vivo con el dll de s90:
  `diag_midi_listen.py` (cliente SSE propio por HTTP, **sin panel ni plugin**) y
  `diag_midi_listen_panel.py` (panel y fixture reales). El instrumento que hace del segundo un
  diagnóstico y no un reintento es un **SSE sombra abierto con el client id del propio panel**:
  `write_to` reparte a todo socket con ese id, así que separa "el host no emitió" de "el panel no
  enrutó". Ambos entregaron.
- **La observación de s90 midió su instrumento, no el producto.** El smoke commiteado **nunca llama a
  `__s6Listen`** (grep): fue un intento manual, y tanto `window.__s6Heard` como el listener (que
  pertenece al cliente del panel) mueren en los `Page.navigate` a `about:blank` de sus comprobaciones
  5 y 6, mientras que lo que se comparaba —el dispatch de triggers— vive en el host y sobrevive.
  Instrumento de vida más corta que el sujeto.
- **El feedback declarado sale por un puerto real.** `diag_declared_feedback.py` cierra el bucle
  físicamente: la declaración escribe en el puerto de salida, loopMIDI lo devuelve al de entrada, el
  tap lo recoge y un `midi.listen` lo reporta. Oído `[144, 40, 127]`, exactamente lo declarado. Era el
  último hueco de verificación de la fase 6.
- **Dos nombres, un cacharro**: RtMidiIn llama al dispositivo `loopMIDI Port 0` y RtMidiOut
  `loopMIDI Port 1`. Enviar al nombre de entrada no llega a ninguna parte.
- **`midi.send` contesta `not_found`** cuando el nombre no está en la enumeración de salida, **antes
  de encolar**: `send_raw` corre en el hilo del motor con la respuesta ya escrita, así que allí el
  `false` no tiene a quién contestar. `kErrNotFound` ya existía y su comentario decía "path, **port**
  or ref"; el vocabulario estaba, la capacidad no lo usaba.
- **El feedback que no llega se reporta por `Engine::report_error`** (→ `cue_error` → toast + Log,
  la misma superficie que los errores HTTP async de s75), en los **dos** caminos: el declarado y el
  del show, que callaban igual.
- **La dedupe se corrigió a mitad, y por leer el mensaje que salía en real**: la primera versión
  reportaba por binding y decía `feedback "cue-9175…-4": MIDI destination "cue-9175…-3"`, dos ids
  internos sobre los que nadie puede actuar, y cinco lámparas en una superficie muerta habrían dado
  cinco líneas idénticas. Ahora la clave es el **dispositivo** (`dest:<id>` / `port:<nombre>`) y el
  mensaje lleva el nombre y el puerto que muestra Settings. Una racha = una línea; un envío que
  funciona la rearma.
- **Tres tests nuevos vistos fallar contra el código anterior** (`git stash push` solo de la
  implementación, s81): `!true`, `0 == 1` y `0 == 1`. La del feedback declarado **lleva coma en el
  nombre** y el filtro de Catch2 la partió en dos (trampa de s86): hubo que escaparla para verla
  fallar de verdad.
- **El riesgo de orden que crea el arreglo, comprobado en real y no solo razonado**: si el feedback se
  reevaluara antes de `sync_midi`, cada binding sano lloraría al abrir la obra. `load_show` emite
  `show_loaded`, cuyo listener **encola** el reevaluate, y `sync_midi` corre inline justo después.
  `diag_show_feedback_error.py` guarda una copia en `%TEMP%`, la reabre y afirma **cero** errores.
- **Verificación en vivo**: `diag_midi_not_found.py` 7/7 (incluido "no repite en las transiciones
  siguientes") y `diag_show_feedback_error.py` 12/12, con el dll recompilado e instalado.
- **Baselines**: host **2250 assertions en 484 test cases** (era 2228/480); core **916/246** y UI
  **220/29** sin cambio.
- **Cierre**: `smoke6` retirado de la carpeta de plugins (sigue en `.archive`), `enabled_plugins` en
  `[]`, declaración fantasma retirada, copia temporal borrada, OBS cerrado limpio.
- **Mantenimiento de `state.md` (1324 → 716)**: s78-s86 movidas a `.archive/state-history-2026-08.md`
  por concatenación de ficheros, nunca reescribiendo el texto a mano. Tres comprobaciones, las tres
  con `diff` vacío: la partición reconstruye el original, el cuerpo archivado es idéntico al bloque
  retirado, y la mitad conservada no cambió. La cabecera del smoke de la fase 6 se corrigió aparte
  (`2e827d4`): seguía acusando a la fase 4 de un fallo que no existía.
- **Preferencia del usuario confirmada**: `state.md` largo antes que corto a costa de la fidelidad —
  no inventar ni resumir para acortar.

### 2026-08-08 — Sesión 90: FASE 6 EJECUTADA, SISTEMA DE PLUGINS COMPLETO (12 tasks, 11 commits), sonda 18/18 con 18 de 18 en negativo y smoke en vivo 28/28

Spec revisado `docs/superpowers/specs/2026-08-03-spectra-plugin-system-design.md` (701→921 líneas,
22 marcas `[s90]`), plan `docs/superpowers/plans/2026-08-08-spectra-plugins-phase6.md`,
commits `b80de14`…`c2fab35`.

- **Auditoría del spec en dos pasadas, 22 huecos.** El más caro de la segunda: "reutiliza
  `FeedbackBinding`" no funciona. Su `output.destination` es un id de `MidiDestination` que resuelve el
  mapa que el host sincroniza desde el show, y un feedback declarado direcciona **por nombre de
  puerto**; ampliar el struct del core habría arrastrado `show_io` y `format_version` por un dato que
  nunca se persiste. Sin verlo antes, el descubrimiento habría llegado con el esquema del show delante.
- **`declareDestination` se cayó, y no por alcance.** `sync_osc`/`sync_http`/`sync_midi`
  (`bridge_commands.cpp:91-101`) **reasignan** el mapa del sender desde el show en cada comando, así
  que un destino declarado se borra solo; y la fase 4 ya había resuelto el problema real añadiendo
  `MidiSender::send_raw`. Entró `declareFeedback` en su lugar (decisión del usuario).
- **El contrato de la fase 4 ya sabía distinguir una declaración de un recurso, leído al revés.**
  `Capability::release(client, plugin)` documenta que una cadena vacía en un eje significa todos, y los
  dos únicos llamantes usan ejes opuestos: `release(cid,"")` al expirar un panel, `release("",id)` al
  desactivar. `DeclareCapability` **ignora el eje de cliente**. Sin mecanismo nuevo.
- **El tope no se puede cobrar contra la tabla** (apareció escribiendo los tests): `count_for` se lee
  en el hilo Qt y la tabla se muta en el del motor, así que la cuenta va desfasada exactamente en las
  llamadas en cola y un plugin que dispare su presupuesto en un turno pasaría entero. La capacidad
  lleva su propio índice de ids, solo del hilo Qt, que además es lo que `undeclare` necesita para
  contestar `not_found` sin ida y vuelta.
- **Que el kind esté en el catálogo no basta.** `command` sin `params.command` renderiza un `cmd`
  vacío que `dispatch_trigger` descarta en silencio. La validación **le pregunta a
  `action_to_command`** si ese cuerpo concreto produce algo, y a `midi_message::encode` si el tipo
  produce bytes, en vez de copiar sus reglas.
- **`capabilities` en el manifiesto** responde la pregunta que el spec aplazó a esta fase, por el lado
  de declarar y no el de consultar: un plugin sigue sin poder preguntar qué existe. No es un permiso —
  el despacho no lo consulta— sino compatibilidad, como `api` y `min_spectra`. Lista vacía de nombres
  conocidos = comprobación apagada, para no dejar sin cargar toda la máquina a un llamante sin registro.
- **Cinco defectos del plan corregidos antes de ejecutarlo.** El grave: la comprobación 7 de la sonda
  confundía dos comportamientos opuestos — el `dispose()` del panel debe **dejar** las declaraciones y
  `disable_plugin` debe **borrarlas** — y habría fallado contra código correcto o pasado contra código
  roto según la ruta. Su consecuencia: el `dev_server` no tiene `release`, así que la mitad del borrado
  medía un sustituto que nunca borra.
- **La sonda pasaba en vacío y lo vi prediciendo el negativo, no ejecutándolo.** Las tres
  comprobaciones del punto 9 comparaban un recuento consigo mismo, o sea `0 == 0` contra un árbol sin
  fase 6: la comprobación que da sentido a la fase habría salido verde. Emparejadas con "había
  alguna", **caen 18 de 18** (predije 15 antes de blindarlas; el blindaje movió exactamente esas tres).
- **El smoke en vivo pasó 21/21 sin demostrar nada, y lo rehíce.** Las comprobaciones 4, 5 y 6
  afirmaban que **la nota salió**, no que el trigger disparara, con el log en 0. Rehechas con estado
  observable: dos triggers declarados (`pause` en la 60, `resume` en la 62) y el flag leído de
  `/api/snapshot` **por HTTP directo, sin panel**, que es la única forma honesta de medir la
  afirmación central. Resultado 28/28, incluida **la declaración disparando con el panel cerrado**
  (`Page.navigate` a `about:blank`, cero targets Spectra, nota real → `transport_paused: true`) y el
  contrario: tras `disable_plugin`, la misma nota **no** hace nada.
- **`/api/cmd` va con token y `/api/plugins` también**: el primer smoke daba `enable_plugin ok:false`
  porque mi helper solo se lo ponía al segundo.
- **Dos nombres para un puerto**: winmm lo llama `loopMIDI Port` y RtMidi `loopMIDI Port 1`. Una
  declaración usa el de RtMidi, que es el que devuelve `/api/midi_ports`.
- **Límite honesto, y es el único**: el **feedback declarado se declara y se acepta, pero nadie lo ha
  visto salir por un puerto real**. `RealMidiSender::send_raw` movido por una declaración está
  construido y sin observar. El instrumento elegido —`midi.listen` del propio plugin sobre el loopback—
  no entregó nada, **ni una nota externa sin filtro**, mientras el MIDI de entrada sí llegaba al
  dispatch tres comprobaciones más abajo. Son caminos distintos (`parse_midi` vs. tap crudo →
  `push_plugin_event`) y el segundo es fase 4: TODO propio.
- **Baselines**: host **2228 assertions en 480 test cases** (era 1818/447); core **916/246** sin
  cambio; UI **220 tests en 29 archivos** sin cambio (`plugin_api.js` no es importable en Node);
  **nuevo: `examples/shot-log` 6 tests en 1 archivo**, con `cd examples/shot-log && node --test *.test.mjs`.
- **Cierre**: OBS cerrado limpio, plugins de prueba archivados en
  `.archive/deploy-backups/2026-08-08-plugins-phase6/`, `enabled_plugins` en `[]`.

### 2026-08-08 — Sesión 89: FASE 5b (`serial`) EJECUTADA (7 tasks, 7 commits), sonda 8/8 y 7 de 8 en negativo; sin smoke en vivo

Spec `docs/superpowers/specs/2026-08-08-spectra-serial-capability-design.md`, plan
`docs/superpowers/plans/2026-08-08-spectra-plugins-phase5b.md`, commits `c51b63c`…`ffa7dc6`.

- **El usuario estaba en remoto, así que la verificación en vivo se decidió como TODO desde el
  principio**, no como un descubrimiento a mitad de camino. La consecuencia se afirmó antes de escribir
  código: `real_serial_port.cpp` entero, unas 300 líneas, queda **construido y sin ejecutar ni una vez**.
  Es más superficie a ciegas que ninguna fase anterior.
- **Base elegida: Win32 crudo.** Las obs-deps de Qt6 no traen Qt6SerialPort (verificado en
  `poc/.deps/obs-deps-qt6-2025-07-11-x64/lib/cmake/`) y el plugin enlaza solo `Widgets Core Gui
  Network`. Añadir el módulo a las deps se descartó por cambiar la base sobre la que compila todo el
  plugin **sin poder verificar el resultado hoy**, que es lo peor de las dos opciones.
- **Dos pasadas de huecos sobre el spec, 23 en total.** Los que habrían costado una sesión: `list`
  dentro de la capacidad **rompe el target de tests**, que no enlaza Win32; `open` asíncrono **no puede
  devolver** lo que dice el driver, así que `busy` va por evento y no por retorno; `write` síncrono
  **congela la UI de OBS** si el aparato baja RTS (s87 aprobó `tcp.write` síncrono y esto se le parece
  solo en el nombre: `QTcpSocket::write` encola y vuelve, un `HANDLE` de COM no); y el hilo lector **al
  `QThreadPool` global** —que está tres líneas más arriba, sirviendo a `fs`— habría dejado sin hilos al
  pool con unos pocos puertos abiertos.
- **Nueve defectos más en el plan, antes de ejecutarlo.** El grave: **la comprobación en negativo, tal
  como estaba escrita, no podía fallar**. Retrocedía `host/data/ui`, y esta fase no cambia una sola
  línea del panel. Offline el sustituto del producto es `host/tools/dev_server.py`; `host/tools/
  fixtures/` es instrumento y no se retrocede (s81). El segundo: una comprobación afirmaba que
  `deactivate()` borra los hooks del fixture, y **no los borra** (`main.mjs:103` solo cuenta la
  llamada), así que habría fallado por el instrumento.
- **`path` se normaliza a mayúsculas al validar.** Para Windows `com3` y `COM3` son un dispositivo; sin
  normalizar eran dos filas en la tabla y el `busy` se escapaba, o sea dos plugins convencidos de tener
  el mismo aparato en exclusiva. Hay test.
- **Lo que la sonda no puede decir, dicho en su cabecera**: mide el envoltorio, el `ref` acuñado por el
  panel, el enrutado al handler y el camino de error para el nombre `serial`. No mide
  `serial_capability.cpp` —eso son los tests de host— ni toca un puerto COM.
- **La sonda falló una comprobación en su primer intento y el producto tenía razón**: el panel acuña un
  `ref` por invoke, así que el `open` rechazado de la comprobación 3 gastó uno y la segunda apertura
  buena es la `#3`, no la `#2`. Corregida la sonda, no el producto.
- **`negcheck` se negó a arrancar** con el cambio sin commitear, que es la salvaguarda de s85
  funcionando. Tras commitear: **7 de 8 caen**. La que pasa en los dos árboles (plugin desactivado →
  `capability called after deactivate`) mide el ciclo de vida de la fase 4, no esta fase.
- **Baselines**: host **1818 assertions en 447 test cases** (era 1731/424). `spectra-obs.dll` compila
  con el Win32 dentro.

### 2026-08-07 — Sesión 88: FASE 5 del sistema de plugins EJECUTADA (16 tasks, 12 commits), sonda 19/19 y smoke en vivo 35/35

Plan `docs/superpowers/plans/2026-08-06-spectra-plugins-phase5.md`, commits `3e7b9b9`…`8b785a6`.
Capacidades `udp`, `tcp`, `fs`, `process`, más la cola de eventos y `ctx.local`.

- **El gap-hunt del plan, antes de ejecutar nada, encontró 11 huecos.** Los tres que habrían costado
  una sesión: (a) el aviso de descarte que yo había diseñado como tipo nuevo `plugin_dropped` habría
  **inundado el Log con un repintado por evento**, porque `onEvent` (`app.js:975`) enruta al host de
  plugins sólo `plugin_event` y hace `appendLog` con todo lo demás — la inundación que la cola existe
  para evitar, por la puerta de atrás; (b) la comprobación en negativo de la sonda era **inganable**
  tal como estaba escrita; (c) `set_broadcast` ponía `MulticastLoopbackOption`, que **no activa
  broadcast**, así que el caso Art-Net habría fallado en el smoke. Los otros ocho: la regla `busy`
  bloqueaba sACN, doble evento `closed` en TCP al resetear, `fs.read` de 4 MB como trama única de
  ~16 MB en el hilo Qt, `still_wanted` truncando el fichero en silencio al trocear, job de `fs`
  sobreviviendo a la capacidad al descargar el módulo, latch del flag de flush por orden de operandos,
  mutex sostenido mientras se mata un hijo, y `bytes_from_json` copiado cuatro veces.
- **La tasa de `plugin_event` está gobernada**: cola acotada por (cliente, ref) drenada en un tick de
  20 ms, un invoke por ráfaga y **una escritura y un flush por cliente y tick**. Descartar es último
  recurso, cae el más viejo y se le dice al plugin cuántos perdió. Medido en vivo: **500 datagramas de
  golpe, 256 entregados y 244 descartados y reportados**, con el panel contestando durante la ráfaga.
- **El smoke en vivo encontró un hueco del producto que el plan no tenía**: un `plugin_call` demasiado
  grande **no se podía contestar legiblemente**. El buffer del bridge salta a mitad de la subida, el
  host escribe 413 y cierra mientras el navegador aún envía, y `fetch` reporta conexión rota sin llegar
  a leer el estado. El `400 bad request` → `413 too_large` de la task 1 es correcto y no suficiente: el
  error con nombre lo da ahora el panel, midiendo el cuerpo antes de enviarlo. **`fs.write` topa cerca
  de 250 KB de bytes reales** (un byte cuesta ~4 caracteres como entero JSON).
- **Bloqueo real y pequeño**: el test node de `ctx.local` que el plan pedía no puede existir —
  `plugin_api.js` no es importable fuera del navegador. Lo cubre la sonda, comprobación 1.
- **La comprobación en negativo salió mejor de lo previsto y destapó una trampa mía.** El plan
  predecía que sólo 2 de 19 podían fallar contra el código viejo (razonando que `ctx.capability` es un
  Proxy genérico); cayeron **16**, porque con el `dev_server` viejo las llamadas se rechazan de verdad.
  Y enseñó una comprobación que pasaba en vacío: "el ref es distinto del primero" es cierto también
  cuando no se acuñó ninguno. Ahora afirma el ref exacto. También: retroceder `host/tools/fixtures`
  **es la trampa de s81** — el fixture es instrumento de la sonda, no producto.
- **Lo que sólo se ve en vivo, y se vio** (35/35): un datagrama real entrando y saliendo por sockets
  reales; `busy` al segundo bind unicast y multicast compartido; TCP contra un servidor local con los
  bytes afirmados **en el lado lejano**; un puerto cerrado dando `closed` con motivo; ficheros escritos
  y releídos byte a byte, incluido uno de 200 KB que llega en 4 trozos numerados sin hueco y
  **reensambla exacto**; `too_large` a los 5 MB; `cmd /c echo` con su vida entera y un programa
  inexistente que aun así reporta salida; **un hijo `cmd /c pause` vivo y muerto al desactivar el
  plugin**; la puerta de loopback (`udp` 200, `fs` y `process` 403 desde la LAN); y **dos paneles**, con
  el de LAN sabiendo que no es local y sin oír los datagramas del dock.
- **Límite honesto anotado en el smoke**: el camino de la gracia de presencia comparte el mismo
  `release` que desactivar, pero **no se ejercita por separado** — el dock no se puede cerrar desde CDP
  y `process` es solo-loopback, así que el panel de LAN no puede lanzar nada.
- **Nota de cierre**: OBS cerrado limpio, plugin de prueba archivado en
  `.archive/deploy-backups/2026-08-07-plugins-phase5/` junto a los archivos que sustituyó el despliegue,
  `enabled_plugins` en `[]`.

### 2026-08-06 — Sesión 87: auditoría de la fase 5 del sistema de plugins (10 huecos), spec revisado, y un crash vivo arreglado

Sin ejecución de fase: la sesión fue gap-check del spec contra el código de la fase 4 (`ae9a2eb`),
tres decisiones del usuario, un arreglo fuera de fase (`a39e42b`) y la revisión `[s87]` del spec.

- **El hueco más grave no era de la fase 5: era un crash vivo, y se probó antes de arreglarlo.**
  `dump()` de nlohmann viene en `error_handler_t::strict` y lanza `type_error 316` ante UTF-8
  inválido; los tres bordes que salen del proceso (eventos del core `bridge_events.cpp`,
  `push_plugin_event` y la respuesta de `plugin_call`) corren en el hilo Qt dentro de un lambda
  encolado, **sin nadie que capture**, o sea `std::terminate`. Test `REQUIRE_THROWS` escrito primero y
  **visto pasar contra el código anterior**. El camino más fácil de alcanzar no era ninguna capacidad
  nueva sino un `cue_error` con un nombre de fichero en la codificación local; la segunda, una
  respuesta HTTP binaria por la capacidad `http` de s86. Arreglado con `dump_for_wire`
  (`error_handler_t::replace`) y los tres sitios pasando por él.
- **`serial` no tiene con qué construirse**: las obs-deps de Qt6 no traen Qt6SerialPort y el plugin
  enlaza solo `Widgets Core Gui Network` (`host/CMakeLists.txt:110,176`). Queda Win32 crudo o
  dependencia nueva en las deps. **Decisión del usuario: sale a una fase 5b propia.**
- **El despacho de capacidades corre en el hilo Qt** (`bridge_server.cpp:258`), no solo la entrega. Las
  cuatro de la fase 4 lo cumplen por construcción; `tcp.connect`, `fs.read`, `serial.open` y
  `process.spawn` congelarían la UI de OBS. **Decisión del usuario**: síncronas solo `fs.list`,
  `udp.send`, `tcp.write` y `process.kill`; el resto devuelve manejador y contesta por evento.
- **"El socket UDP existe en OSC, falta exponerlo" era falso en las dos mitades**: `OscSender::send`
  resuelve un `dest_id` del show, que un plugin no tiene (mismo problema que obligó a `send_raw` en
  `http`), y `RealOscSender` crea el `QUdpSocket` en la pila por envío y **sin bind**, así que no puede
  escuchar. `udp` cuesta como `tcp`.
- **`push_plugin_event` no pasa por el throttle** que sí tienen los eventos del core
  (`bridge_server.cpp:502` vs `:532`). La corrección s84 lo sacó del Log, que era necesario y no
  suficiente: cada evento es invoke encolado + write + flush en el hilo Qt. Política `[PENDIENTE]`.
- **Otros cinco huecos anotados**: sin vocabulario de errores ni regla para un recurso exclusivo con
  dos dueños; `ctx` no puede saber si es local (`IS_LOCAL` existe solo para la UI, `app.js:76`),
  así que el mismo plugin funciona o no según dónde se abrió el panel; el tope de 1 MB de petición da
  400 + desconexión en vez de error de capacidad y no hay tope de bajada; la gracia de presencia mata
  los procesos hijos al cerrar el dock; y los caminos reales caen fuera del target de tests, igual que
  los `real_*` de s86.
- **Decisión del usuario sobre payload binario**: array de enteros, como ya hace
  `midi_capability.cpp:58`. `dump_for_wire` es la red por debajo, no el transporte.
- **Dato para no volver a leerlo mal**: `plugin_capability_needs_loopback` **ya nombra `udp` y `tcp`**
  desde la fase 4 (`bridge_routes.cpp:131-132`), o sea que la fase 5 no toca esa lista; la decisión de
  seguridad estaba tomada. Consecuencia afirmada a conciencia en el spec: cualquiera en la LAN con el
  token puede hacer que la máquina que corre OBS emita UDP arbitrario.
- **Baselines**: host **1526 assertions en 376 test cases** (era 1521/374 en s86); core y UI intactos.
  `spectra-obs.dll` compila con el cambio; las dos líneas de `bridge_server.cpp` que ningún test
  alcanza quedan construidas pero **no ejercitadas en vivo** — se engancha al smoke de la fase 5.
- **Spec revisado**: `docs/superpowers/specs/2026-08-03-spectra-plugin-system-design.md`, de 512 a 662
  líneas, 18 marcas `[s87]`, tabla de revisión con los 10 huecos y tabla de las 3 decisiones. Cuatro
  `[PENDIENTE]` explícitos en vez de rellenar: forma de la consulta de alcance desde `ctx`, política de
  tasa de `plugin_event`, qué hace `reload_plugin` con un proceso vivo, y los huérfanos si OBS cae.

### 2026-08-05 — Sesión 86: FASE 4 del sistema de plugins EJECUTADA (14 tasks, 15 commits), sonda 16/16 y smoke en vivo 20/20

Plan `docs/superpowers/plans/2026-08-04-spectra-plugins-phase4.md`, commits `cab5cf7`…`17b3c52`.
Registro de capacidades, `plugin_call`, `push_plugin_event` por cliente, y `store`/`obs`/`midi`/`http`.

- **El gap-check previo al plan cambió el tamaño de la fase en dos puntos, y los decidió el usuario.**
  (a) **`midi.listen` no existía ni a medias**: `real_trigger_input.cpp:82` hacía
  `ignoreTypes(true,true,true)` y todo pasaba por `parse_midi` a un `InboundMessage`, o sea **cero
  bytes crudos en el camino**; el catálogo del spec lo daba por hecho. Entra en la fase (tap nuevo en
  el seam). (b) **`http` no cabía en el seam**: `send(dest_id, HttpCall, cue_id)` resuelve un destino
  del show y es fire-and-forget, sin status ni cuerpo. Se amplía el seam existente en vez de montar un
  QNAM aparte, que dejaría dos rutas HTTP en el host.
- **La segunda pasada de auditoría — la pidió el usuario, "busca huecos en el plan" — encontró dos
  fallos que habrían pasado los tests Y el smoke.** Ambos se manifestarían como un plugin que deja de
  recibir sin decir nada:
  1. **La reconexión del `EventSource` habría cerrado todo lo del panel.** El plan ataba el `release`
     al `disconnected` del socket, y el stream se reconecta solo (`app.js:1032` trata `onOpen` como
     "initial connect AND reconnect"). Un corte de un segundo cerraba los recursos de todos sus
     plugins con los `ref` aún vivos en el JS y nada que los reabriera.
  2. **Un recurso podía nacer sin desconexión que lo liberase.** `app.js:1027-1031` activa los plugins
     **antes** de `connectEvents`, deliberadamente: un `midi.listen` en `activate` se registra para un
     cliente sin socket, y sin gracia nunca habría tenido una desconexión que lo cerrara.
  Los dos los tapa `ClientPresence` (módulo puro, reloj inyectado, 6 tests): la presencia se mide por
  **tiempo**, no por flanco, con 15 s de gracia. Verificado en vivo: `__smokeEarlyRef` = `smoke-plugin#1`.
- **Tercer hueco: la ruta de errores tenía un agujero y mi propio comentario mentía sobre él.**
  `createEventRouter` capturaba el throw del manejador con un `catch` que decía "reported by the
  caller", y ningún llamante lo reportaba; y una llamada fallida sólo lanzaba al plugin, de modo que
  un plugin que no capture dejaba una promesa rechazada invisible. Ahora `onHandlerError` es
  obligatorio y sin defecto, e `invoke` reporta al Log **y** lanza.
- **La sonda destapó un bug real que la revisión no vio**: `capability.close({ref})` mete el ref en
  `args`, pero el host lo lee del sobre (`body["ref"]`), así que **`close` no cerraba nada**. Arreglado
  en el punto donde nace el sobre (`existingRef`, `plugin_calls.mjs`), con la regla escrita: una
  llamada o **abre** un recurso (pasa manejador, ref nuevo) o **direcciona** uno suyo (`{ref}`).
- **La comprobación en negativo destapó una sonda que medía el fixture**: "the plugin has
  ctx.capability" comprobaba `typeof window.__probeRun`, que lo define el propio fixture, así que
  pasaba con el código viejo. Reescrita contra estado del producto. Ahora caen **12 de 16** y las 4 que
  pasan son trivialmente ciertas sin plugins.
- **Trampa nueva del arnés: una coma dentro del nombre de un `TEST_CASE` parte el filtro de Catch2**,
  que contesta "No test cases matched" por cada mitad — el mismo falso verde que los tags. Hay que
  escaparla (`\,`) o correr la suite entera. Anotada en Tests.
- **Dato que corrige una nota general del proyecto**: `test_midi_parse.cpp` **sí** lleva tags
  (`"[trigger][osc]"`), así que "los TEST_CASE del proyecto no llevan tags" es cierto en general pero
  no universal.
- **Tres fallos del smoke que eran del arnés, no del producto**: dos por aritmética (el fixture abre un
  listener en `activate` **además** del explícito, así que una nota son dos entregas por panel, que es
  el producto siendo correcto) y uno por una espera fija de 2 s frente a QNAM, que tarda más en
  rendirse contra un puerto cerrado. Ahora se sondea con tope en vez de dormir.
- **Lo que sólo se ve en vivo, y se vio**: `store` escribiendo `data.json` **de verdad** en la carpeta
  del plugin (offline vive en memoria del `dev_server`); `obs.enumerate` devolviendo las escenas reales
  de la sesión; una **nota MIDI real** por loopMIDI llegando al plugin con sus bytes exactos;
  `http.request` contra un receptor local (200 con cuerpo) y contra un puerto cerrado
  (`status 0` + `Connection refused`); la puerta de loopback contra el bridge real (**`store` 200 desde
  la LAN, `fs` 403**); y **dos paneles** con ids distintos recibiendo cada uno lo suyo y sólo lo suyo,
  con el del dock intacto tras cerrarse el otro y agotarse la gracia.
- **Límite honesto anotado en el propio smoke**: `obs.set_scene` sólo se afirma como **aceptado**. No
  hay lectura de vuelta — `enumerate` no devuelve la escena de programa — y el setter va encolado al
  hilo UI de OBS (`obs_queue_task(..., false)`), así que afirmar el cambio en el mismo instante mediría
  el reloj.
- **Baselines**: host **1521 assertions en 374 test cases** (1362/341), UI **220 tests en 29 archivos**
  (211/28), core 916/246 intacto.
- **Verificación extra al cierre, y no era ceremonia: los tres archivos `real_*` que la fase tocó
  (`real_http_sender`, `real_midi_sender`, `real_trigger_input`) NO entran en el target de tests ni los
  alcanza una sonda offline** (el `dev_server` usa los fakes), y el smoke no cubría lo que ya existía
  en ellos. `tools/debug/smoke_phase4_regressions.py`, **11/11**: `midi.send` da la vuelta completa por
  loopMIDI (salida real → entrada real → plugin), una nota real **sigue disparando su trigger** tras
  reescribir el callback y su puntero `user`, y una cue `http` contra un puerto cerrado **sigue
  reportando su error con el texto exacto de s75** (`http GET http://127.0.0.1:1/ -> Connection
  refused`). Ninguna de las tres estaba verificada al dar la fase por hecha.
- **Y esa verificación destapó una comprobación que pasaba en vacío, en el smoke de la fase**: contar
  `.log-row` **sin abrir la pestaña Log** da 0 pase lo que pase, porque esas filas no existen si la
  pestaña no está renderizada. Ahora se abre la pestaña, se afirma que el Log **está pintando filas** y
  que ninguna es un evento de capacidad. Smoke de la fase reejecutado: **21/21**. Misma familia que la
  trampa de s81 (afirmar presencia en vez de valor).
- **Nota de cierre**: OBS cerrado limpio, plugin de prueba archivado en
  `.archive/deploy-backups/2026-08-05-plugins-phase4/` junto a los archivos que sustituyó el despliegue,
  `enabled_plugins` en `[]`.

### 2026-08-04 — Sesión 85: FASE 3 del sistema de plugins EJECUTADA (12 tasks, 13 commits), smoke en vivo 15/15 con dos paneles

Plan `docs/superpowers/plans/2026-08-04-spectra-plugins-phase3.md`, commits `3b08a34`…`d7e5e9f` más el
smoke. Huecos de UI, pantalla de plugins, modo seguro y `plugins_changed`.

- **La auditoría del propio plan (tras escribirlo) evitó dejar el panel muerto cuatro tasks.** Al mudar
  `resolveBottomTab` a `panel_tabs.mjs`, `app.js:21` seguía importándolo de `layout.mjs`, y un import
  que no resuelve tira el módulo entero: de la task 3 a la 8 no habría panel que sondear, y las
  verificaciones intermedias (`node --test`, `node --check`) no lo habrían destapado porque ninguna
  resuelve imports. Otros cuatro: **no existe la variable CSS `--error`** que el plan daba por buena
  (la paleta tiene `--broken`); los dos componentes nuevos tenían `setStrings` y **nadie lo llamaba**,
  o sea el aviso de vista rota saldría vacío; el `git stash` de la comprobación en negativo sobraba y
  habría fallado por archivo sin trackear; y el `draw()` tras `plugins_changed` **no es redundante**
  porque `applyEvent` acaba en `default: return` y nunca llama a `notify()`.
- **Dos defectos reales los destaparon las sondas, no la revisión de código.**
  (a) **`activate` no era reentrante**: la guarda `active.has(id)` está antes del `await import(...)`,
  así que la llamada directa de `setPluginEnabled` y la que dispara `plugins_changed` pasaban las dos y
  activaban el plugin **dos veces**. Lo vio `probe_plugin_host` en cuanto el evento empezó a circular.
  Arreglado serializando por id, con la recarga como unidad: una sincronización entre su desactivar y
  su activar arrancaría una segunda instancia.
  (b) **El boundary colgaba la página** en el camino de `componentDidCatch` — el repintado que programa
  la propia captura corría antes de que `setState` fuera visible, se volvía a renderizar el hijo que
  revienta y se reentraba en la misma captura. El fallo se anota ahora en un campo llano y el reporte
  al Log se difiere: repintar el panel entero mientras Preact desenreda un árbol con error es
  renderizado reentrante.
- **Caí en el riesgo que el propio plan advertía**: hice la comprobación en negativo con el arreglo del
  boundary **sin commitear**, y `git checkout HEAD -- host/data/ui` se lo llevó. Recuperado a mano. La
  regla que el plan ya traía escrita —verificar `git status` limpio en esa ruta antes de retroceder— es
  exactamente lo que no apliqué.
- **`probe_inspector_bottom.py`: mi diagnóstico inicial era erróneo y se corrigió en la misma sesión.**
  Dije "caduca desde s78, verificado que falla igual contra el código anterior". Esa verificación **no
  probaba nada**: la sonda no arranca su propio `dev_server` —lo espera ya corriendo, sin decirlo— así
  que corrió sin servidor en los dos lados y por eso daba todo en falso. Arreglado en el cierre de la
  sesión: arranca el suyo. Caduca sí estaba, además, pero por otra cosa: usaba la pestaña **Buses**,
  que s78 se llevó del panel inferior. Ahora usa una pestaña de plugin, incondicional como lo era
  aquella, y de paso cubre que un panel de plugin no se cierre al seleccionar otra cue. **PASS true.**
- **Sonda nueva `probe_plugins_screen.py`: 24/24.** Comprobación en negativo contra `37ebc8e`
  retrocediendo solo `host/data/ui`: **caen 17 de 24**, y las 7 que pasan son las que deben (el panel
  sigue vivo, y las de "la pestaña ya no está" se cumplen trivialmente cuando nunca hubo pestaña).
- **Smoke en vivo `smoke_plugins_phase3.py`: 15/15, cero excepciones a nivel de protocolo.** Lo que solo
  se ve ahí: la recarga en caliente contra el caché del CEF (editado el `main.mjs` **instalado**), la
  reactivación sola al recargar el panel desde `enabled_plugins`, y **el escenario de dos paneles** —
  un Chrome headless contra la URL de LAN del mismo bridge ve aparecer y desaparecer la pestaña sin que
  nadie toque nada en él, y su interruptor sale deshabilitado con el texto de cabina.
- **Dos fallos del smoke que eran del arnés, no del producto**: `SERVER` apuntaba a `:9333`, que es el
  puerto CDP y no el del `dev_server` (`:8765`); y esperar `tr.cue` como señal de arranque cuelga contra
  una instalación real con la obra vacía — la señal buena es el transporte.
- **Baselines**: UI **211 tests en 28 archivos** (201/27), host **1362 assertions en 341 casos**
  (1359/339), core 916/246 intacto.
- **Cierre de la sesión: tres arreglos de arnés, no de producto.** (1) `negcheck.py`, que hace la
  comprobación en negativo y se niega a empezar con la ruta sucia — la regla estaba escrita en el plan
  y aun así la incumplí, así que ahora es una guarda y no un recordatorio. (2) Watchdog en las
  evaluaciones CDP: el bucle del boundary se manifestaba como **cuelgue**, que es peor que un FAIL
  porque no dice nada. (3) `probe_inspector_bottom.py` reparado.
- **Una comprobación explícita de la reentrancia se intentó y se descartó**: pasaba con y sin el
  arreglo, o sea no medía nada. Validado quitando la serialización a mano: lo que se pone rojo,
  determinista, es la comprobación 2 de `probe_plugin_host` ("activate ran once"), porque la carrera
  ocurre ya en el primer enable. Anotado ahí mismo para que nadie la "mejore" quitándola.
- **Nota de cierre**: OBS cerrado limpio, plugins de prueba borrados, `enabled_plugins` de vuelta a `[]`.
  Backups del despliegue en `.archive/deploy-backups/2026-08-04-plugins-phase3/` (13 archivos; los tres
  nuevos no generan `.bak` y hay que copiarlos a mano o el panel instalado no arranca).

### 2026-08-04 — Sesión 84: auditoría del spec de plugins (7 correcciones) y FASE 2 EJECUTADA (11 tasks, 10 commits)

Plan `docs/superpowers/plans/2026-08-04-spectra-plugins-phase2.md`, commits `9910132`…`5282d1f`.

- **La auditoría del spec destapó cuatro huecos de diseño, no solo citas envejecidas.** El de más
  alcance: **el spec entero estaba escrito como si hubiera un solo panel abierto**. El bridge sirve a
  la LAN desde s69 y mantiene una lista de clientes SSE (`bridge_server.h:98`), así que el dock y una
  tablet pueden convivir; con los recursos nativos etiquetados solo por id de plugin, desactivar desde
  un panel cerraría el socket que usa el otro, y `plugin_event` difundido llevaría el flujo UDP de un
  plugin a paneles que no lo activaron. Corregido a (cliente, plugin) + evento `plugins_changed`.
- **Los Action Buttons no podían ser la superficie de invocación que el spec daba por hecha.**
  `ButtonSlot` (`show.h:129-136`) solo tiene `cue_ref` y una cue desligada: no hay destino de tipo
  comando, y añadirlo es cambiar el esquema del show file. Y **contradecía la regla de persistencia
  del propio spec** —un botón guardado apuntando a `<plugin>:<comando>` mete en la obra una
  dependencia del software instalado—, que es el argumento que ese mismo documento usa dos secciones
  antes para no escribir los bindings declarados en el show. Retirados.
- **`plugin_event` por el store habría inundado el Log**: `logEntry` registra todo tipo no filtrado y
  `appendLog` hace `notify()`, o sea repintado. Un `udp.listen` a 100 datagramas/s daría 100
  repintados por segundo y vaciaría el buffer de 200 en dos segundos. Mismo problema que obligó a
  filtrar `cue_progress` en s80. Ahora no pasa por el store; en el Log solo entra `plugin_error`.
- **Modo seguro con dos mecanismos para una cosa** (parámetro de URL y marca en `settings.json`):
  todo el JS de plugin corre en el panel, así que el host no tiene nada que evitar al escanear. Queda
  solo el parámetro de URL, que además no deja la pregunta de quién limpia la marca si el panel muere.
- **Defecto vivo de la fase 1 encontrado al planificar: `entrypoint` no se validaba como ruta.**
  `parse_plugin_manifest` aceptaba cualquier cadena y el escaneo solo comprobaba que el fichero
  existiera, así que `"entrypoint": "../../settings.json"` daba `loadable: true`; el panel habría
  pedido una ruta que **el navegador normaliza antes de enviarla**, de modo que la guarda de
  confinamiento del servidor nunca vería el `..`. Es exactamente el límite honesto que se anotó en la
  verificación de s83. Cerrado en el manifiesto (task 1) y **verificado en vivo**: el bridge lo lista
  con el motivo.
- **Fase 2 ejecutada inline**: 11 tasks, cada test visto fallar antes de implementar. UI **201 tests
  en 27 archivos** (baseline 179/25), host **1359 assertions en 339 casos** (1348/337), core 916/246
  intacto.
- **Sonda nueva `probe_plugin_host.py`, PROBE OK 11/11 a la primera.** Acciona el ciclo de vida por
  `import('/app.js')`, que devuelve la instancia ya cargada del panel. **Comprobación en negativo**
  contra `db564ab` retrocediendo solo `host/data/ui`: caen 8 de 11 y las 3 que pasan son las que deben
  pasar sin plugins. `probe_log.py` sigue en verde: el cableado de `onEvent` no rompió nada.
- **Smoke en vivo 9/9 + 6/6, cero excepciones a nivel de protocolo.** Lo que solo se ve en vivo: la
  **recarga en caliente contra el caché del CEF** (editado el `main.mjs` instalado, `reloadPlugin`, y
  el toast dijo el texto nuevo) y la **reactivación sola al recargar el panel** desde
  `enabled_plugins`, que offline no se ve porque el `dev_server` reinicia su estado.
- **Dos fallos del smoke que eran de la sonda, no del producto**: afirmar el texto de un toast tras
  una recarga mide el reloj, porque un aviso `info` se autolimpia a los 3 s (`store.js:54`); y leer
  `window.__x` sin `|| 0` hace que la comprobación en negativo reviente con `TypeError` en vez de
  listar los FAIL. Ambas anotadas en la sección de sondas.
- **Nota de cierre**: OBS cerrado limpiamente, plugins de prueba borrados, `enabled_plugins` de vuelta
  a `[]`. Backups del despliegue en `.archive/deploy-backups/2026-08-04-plugin-host/`; respaldo del
  spec previo a la auditoría en `.backups/`.

### 2026-08-03/04 — Sesión 83: sistema de plugins — spec, plan y FASE 1 EJECUTADA (7 tasks, 7 commits)

Tres entregas: auditoría del análisis de s71, spec nuevo, y la fase 1 construida y verificada en vivo.

- **El análisis de extensibilidad de s71 había envejecido en el punto que más manda: el alcance.**
  Auditado contra el código en `26da3a4`, 7 correcciones marcadas `[s83]` en el propio documento, con
  tabla de revisión al principio. La de fondo: el spec cerraba diciendo que el runtime bidireccional
  MIDI/OSC/HTTP era "la única pieza nativa del v1", y **se construyó entero entre s72 y s75**. Otras:
  `control-surface` ya está hecho host-side (feedback s74) y sube de diferido a candidato; el MIDI
  learn (`bridge_commands.cpp:563-571`) no estaba contemplado; no existe un cue-type genérico de
  integración (son tres, registrados a mano); `AppSettings` descartaba claves desconocidas; los tres
  huecos de `ui-surface` identificados y el slice de UX imponiendo reglas de estilo que el análisis no
  conocía; `media`/`theme`/`language-pack` recolocados; la mitad "bridge" de la documentación ya
  escrita (s76).
- **Corrección de marco del usuario a mitad del brainstorming**: mis dos primeras decisiones estaban
  argumentadas por coste ("menos trabajo", "cubre el caso común"), que es razonamiento de MVP. Se
  retiraron y se reinició. Recortar exige argumento técnico, nunca esfuerzo.
- **Obsidian consultado en su documentación oficial, a petición del usuario.** Todo JS, sin ABI;
  `manifest.json` + entrypoint por carpeta; `onload`/`onunload` con **registro auto-revertible**;
  `data.json` por plugin; sin sandbox; y su techo alto viene de Electron, porque un plugin puede
  `require` módulos de Node. **La asimetría que decidió el diseño**: el panel de spectra es CEF sin
  Node, así que copiar el modelo tal cual daría un sistema más pobre que el suyo. De ahí las
  **capacidades del host**. Y eso desmontó mi propio argumento anterior: Art-Net desde JS no necesita
  C++ por protocolo, necesita una primitiva UDP.
- **Gap-check del spec antes de planificar: 5 huecos.** Los tres que habrían roto la ejecución:
  (a) los eventos de capacidad **no pueden ir por el `EventBus`**, que dispara en el hilo del motor
  (`bridge_server.cpp:91-93`) y cuyo `sse_frame` toma un `spectra::Event` — se añadió un
  `push_plugin_event` host-side; (b) la capacidad `media` era **redundante y su justificación falsa**
  (el panel ya decodifica con WebAudio, `waveform_data.js:29-38`), eliminada; (c) **el agujero de LAN**:
  sin tocar `command_needs_loopback`, cualquiera en la red podría pedir `plugin_call` con
  `process.spawn`. Más: la guarda de path traversal ya existía (`bridge_routes.cpp:55-65`) y se
  reutiliza, y los plugins deben importar Preact de `/vendor/` o habría dos instancias.
- **Dos gap-checks del plan: 4 + 4 huecos.** Bloqueantes: añadir el `.cpp` a CMake antes de que exista
  falla en configuración, no en compilación, así que el RED nunca llegaría; el filtro `[plugin]` de
  Catch2 **no casa con nada** porque ningún `TEST_CASE` del proyecto lleva tags, y Catch2 responde "No
  test cases matched", que se lee como verde. Y me había inventado la forma de `BridgeServer`: no tiene
  settings **por diseño** (`bridge_server.h:48-49`), todo entra por `std::function` inyectadas.
  El hallazgo de fondo: **la puerta por capacidad estaba escrita como deny-list y falla abierta** —
  invertida a allow-list, con tres casos de test (vacío, typo, mayúscula).
- **Fase 1 ejecutada inline**: 7 tasks TDD, 7 commits, cada test visto fallar antes de implementar.
  Host **1348 assertions en 337 test cases** (baseline 1243/314). Core 916/246 intacto.
- **Verificación en vivo contra OBS real** (la Task 6 no tiene cobertura automática: `bridge_server.cpp`
  solo entra en el target con Qt): carpeta creada al cargar; plugin válido listado; `enable_plugin`
  persiste en `settings.json`; manifiesto roto **sigue listado con su motivo**; asset servido; tres
  intentos de escape a 404. Y **la puerta probada desde la IP de LAN de la propia máquina**:
  `enable_plugin` 403, `plugin_call`+`process` 403, `plugin_call`+`udp` pasa y llega al despacho (que
  es de la fase 4), `go` sigue funcionando.
- **Límite honesto de esa verificación**: el 404 de los `../` en vivo **no prueba que actuara la
  guarda**, porque el cliente HTTP puede normalizar la ruta antes de enviarla. Lo que sí lo prueba es
  el test unitario de `resolve_plugin_asset`, que recibe la ruta sin normalizar.
- **Nota de cierre**: OBS cerrado limpiamente; plugin de prueba desactivado y su carpeta borrada;
  `enabled_plugins` de vuelta a vacío.

### 2026-08-02 — Sesión 82: auditoría de `state.md` contra el código — 2 desviaciones corregidas

Sin código tocado. Comprobación de los TODOs abiertos contra el árbol en `c59bab8`.

- **Un TODO llevaba abierto cuatro sesiones estando hecho**: "inspector sobrecargado + diálogo de
  configuración global" (petición s78) lo cerraron los planes 2 y 3 del propio slice de UX, en la
  misma s78. `layout.mjs:13` tiene las 5 secciones del inspector y `resolveBottomTab`
  (`layout.mjs:77`) solo devuelve inspector/timeline/waveform/warp. La cita del TODO apuntaba a
  `layout.mjs:59`, línea que ya no existe: la referencia envejeció con el archivo y nadie la releyó.
- **El TODO de hex fijos subestimaba el alcance**, tercera vez en dos sesiones que pasa lo mismo (5
  `<select>` que eran 9 y 4 glifos que eran 17, ambos en s81): inventariaba 7 sitios y hay al menos 15
  reglas en 8 zonas. Ampliado, y anotado que **el recuento sigue sin ser definitivo** porque el grep de
  s82 solo buscaba los hexes ya listados.
- **Verificado que sí se sostiene**: UI **179/179 en 25 archivos**; **cero `<select>` reales** (los 7
  hits del grep son comentarios "never a native `<select>`", incluido el de `styles.css:327`);
  `.ac-num` en `var(--dim)` y `.ac-row:hover` en `var(--row)`, como afirma el arreglo de contraste de
  s81; thumbnails de vídeo y peaks precomputados sin una sola aparición fuera de `state.md`, así que
  ese TODO es correcto.
- **Mantenimiento hecho en la misma sesión**: `state.md` estaba en ~1500 líneas contra el objetivo de
  <300 de su propia regla. Las 18 entradas de julio (s77 a s62, incluidas las tres de la s62) se
  movieron a `.archive/state-history-2026-07.md`; quedan en History las s78-s82. **708 líneas**, y las
  cabeceras cuadran: 65 + 18 = 83 en el archivo. Respaldo previo de ambos archivos en `.backups/`.
- **El propio archivo llevaba el título mal**: decía "sesiones 1-33" cuando ya contenía hasta la 61,
  y no registraba el movimiento de las s39-61 del 2026-07-26. Corregido, y anotado allí que **el
  archivo no está en orden cronológico**: las s1-38 ascendentes y cada bloque posterior añadido al
  final tal cual venía de state.md, o sea descendente (61→39, luego 77→62).

### 2026-08-02 — Sesión 81 (cont.): capa de consistencia (plan 7 de 7) — EJECUTADO, smoke en vivo 8/8. SLICE DE UX CERRADO

Plan `docs/superpowers/plans/2026-08-02-spectra-ux-consistency.md`, 10 tasks, 9 commits
(`165464a`…`7c61e74`). Secciones 6, 10, 11 y 12 del spec. Solo cliente, sin recompilar el dll.

- **Auditoría del spec antes de escribir el plan, a petición del usuario: 8 huecos.** Los dos de
  fondo eran subestimaciones de alcance del mismo tipo que el recuento de `<select>` de la fase
  anterior: §10 listaba **4 sitios de glifos y hay 17 solo para "eliminar"**, con **tres grafías**
  (`✕` en 9, ASCII `x` en 6, `×` en 2). La auditoría de origen (s78) recorrió la lista de cues y el
  inspector, nunca los seis paneles globales. **Decisión del usuario: entra el inventario completo**,
  porque migrar 4 de 17 dejaría conviviendo SVG con tres grafías, peor que el punto de partida.
  Otros: el playhead de contorno y los valores de §11 seguían marcados como pendientes cuando ya
  estaban resueltos; la sección de Verificación predecía tocar `action_buttons.test.mjs` y
  `cue_icons.test.mjs`, y no hizo falta ninguna; §7 decía que `dropdown.js` "no tiene `tabIndex`",
  cierto e irrelevante porque `.dd-btn` ya es un `<button>`. El spec lleva ahora una tabla de Estado
  de ejecución y las correcciones marcadas.
- **Contradicción interna resuelta**: §4 crea la columna de estado y §10 manda quitar los glifos.
  Como la 4 se ejecutó antes, sus marcadores nacieron como texto con un comentario que lo justificaba
  (un estado no es un tipo de cue). **Decisión del usuario: también a SVG**; el argumento sigue siendo
  válido y `ui_icons.mjs` es justo el catálogo hermano que faltaba.
- **`ui_icons.mjs`** (5 casos): expone `icon(key, size)` en vez de cadenas fijas como `cue_icons.mjs`,
  porque hacen falta tres tamaños reales (12 en la columna de estado, 14 en botones, 16 con texto). Un
  test afirma que **todo marcador de `rowMarkers` tiene icono**: uno sin él dejaría la celda vacía y la
  fila diría que no pasa nada mientras una cue suena.
- **17 sitios migrados**, más el caret del desplegable y el play/pausa del warp. El `●` de "sin
  guardar" **no** entra: es un indicador, no un control, y está escrito para que no se "arregle" de más.
- **`warp.js` no tenía cadenas ni estaba en el reparto de `setStrings`**, descubierto al añadirle un
  `title`: `S` no existía y habría lanzado `ReferenceError` en cuanto se abriera la pestaña Warp. Se le
  añadió el cableado en vez de quitar el `title`, porque un `title` es texto visible y la regla del
  proyecto es que salga de `strings.json`. También desaparece `title="Remove send"`
  (`inspector.js:355`), que era el único literal de interfaz escrito en un `.js`.
- **§11 medido, no estimado**: `.transport .view-toggle.off` al 45% daba un efectivo `#72757c` =
  **3.41:1** y `.ab-cell.empty` al 50% dejaba el texto en `#50545b` = **2.33:1**, ambos bajo el mínimo
  AA de 4.5. `--dim`, que ya existía, mide 4.61:1 y 5.47:1: **sin variable nueva**.
- **Dos sondas anteriores quedaban invalidadas y se arreglaron en la misma fase**, detectado leyéndolas
  antes de tocar nada: `probe_active_cues.py:122` afirmaba `textContent === '▶'` y
  `probe_corner_pin.py:196-197` los glifos del warp. Ahora identifican el botón por su `title` y por la
  presencia de un `<svg>`.
- **Verificación offline**: UI **179/179 en 25 archivos** (baseline 174/24) más `node --check` sobre los
  22 `.js` de componente, que no entran en la suite. `probe_consistency.py` **PROBE OK a la primera** y
  **verificado que falla** contra el código anterior (`row actions still hidden: hidden/true`). Las
  otras cinco sondas en verde, corridas de una en una.
- **Smoke en vivo 8/8 a la primera, cero excepciones** — el primero del slice que no falló por su
  propio fixture. El punto que importaba: sobre fila coloreada los botones de acción toman `#cba1aa`,
  derivado del color de la cue, en vez del `#8a8f99` global.
- **Despliegue**: 15 archivos de UI, los 15 con hash idéntico; 14 backups **archivados** en
  `.archive/deploy-backups/2026-08-02-consistency/`.
- **Nota de proceso**: la regla CSS de la task 7 acabó dentro del commit de la task 6, por editar
  `styles.css` para las dos antes de commitear. Sin efecto en el resultado; el reparto no es limpio.
- **Nota de cierre**: OBS **cerrado limpiamente**. Las cues de prueba se deshicieron con undo; el show
  quedó vacío y sin marca de modificado.
- **Arreglo posterior, ya cerrando la sesión** (`93e7903`): la auditoría de los propios hallazgos —"¿has
  anotado todo lo que requiere arreglo?"— destapó un defecto que el slice no cubría, el contraste de
  Active Cues en pausa (ver el TODO cerrado). Se arregló, se desplegó y se verificó en el CEF vivo:
  `opacity: 1`, barra `rgb(204,204,51)` y número en `rgb(138,143,153)`. **No se logró una fila pausada
  real** (la cue de prueba nunca llegó a sonar pese a apuntarla al `beep.wav` instalado), así que se
  inyectó la fila para leer los valores computados: eso verifica la hoja desplegada, no la interacción,
  que queda cubierta por `probe_active_cues.py`. **La comprobación en negativo se engañó primero**:
  `git stash` sin ruta guardó la sonda junto al arreglo y pasó por vacío; con
  `git stash push host/data/ui/styles.css` falló como debía. Variante nueva de la trampa ya conocida.

### 2026-08-02 — Sesión 81: foco, teclado del Dropdown y migración de los `<select>` (plan 6 de 7 del slice de UX) — EJECUTADO, smoke en vivo 10/10

Plan `docs/superpowers/plans/2026-08-02-spectra-ux-focus-dropdown.md`, 9 tasks, 8 commits
(`c78086c`…`16b931f`). Solo cliente: sin C++, sin ruta nueva, sin recompilar el dll.

- **El slice pasa de 6 planes a 7.** Decisión del usuario al abrir la fase: las secciones 7-12 del spec
  se parten en dos planes en vez de uno, siguiendo las fases 7 y 8 del orden de implementación. Un plan
  único habrían sido ~20 tasks escritas contra un árbol que la primera mitad ya habría movido, que es
  justo lo que la regla just-in-time del proyecto evita. La sección 9 (cadenas) sí se plegó aquí: son
  literalmente las etiquetas de los arrays de opciones que la migración reescribe.
- **Gap-check del plan a petición del usuario, comprobando cada supuesto contra el código: 4 huecos,
  3 habrían roto la ejecución.**
  (a) **La trampa de foco del diálogo habría envuelto sobre una opción del desplegable**: `modal.js:12`
  empieza el selector por `button`, y un `<button tabindex="-1">` casa con `button`, así que las
  opciones nuevas entrarían en el ciclo de Tab de cualquier diálogo — y `buses.js` y `triggers.js` ya
  pintan desplegables ahí. Resuelto filtrando por `el.tabIndex >= 0`.
  (b) **La sonda apuntaba a un control que no está operable**: Behavior arranca plegada (`layout.mjs:13`)
  y `Section` usa `<details open=...>`, que deja los hijos en el DOM — `querySelector` los encuentra,
  `focus()` no hace nada y `dispatchEvent` funciona igual. Resuelto desplegando la sección y afirmando
  `document.activeElement` tras cada `focus()`.
  (c) **Y al desplegable equivocado**: las cues del fixture de `dev_server` no traen `retrigger`, al
  revés que el bridge real (`show_io.cpp:308`), así que `currentIdx` sería −1 y la comprobación del
  movimiento fallaría. Se apunta a Continue, y el selector deja de ser posicional para buscarse por su
  etiqueta.
  (d) **La migración perdía el valor visible de los campos sin correspondencia**: un `<select>` nativo
  cuyo `value` no casa muestra la primera opción, el `Dropdown` muestra el placeholder. `retrigger` y
  `enum` se defaultan explícitamente.
- **`dropdown_keys.mjs` puro** (9 casos): devuelve `{action, index, preventDefault}`. **`preventDefault`
  se devuelve en vez de deducirse de la acción** porque `Tab` es el único caso que cierra la lista sin
  consumir la tecla — deducirlo habría atrapado el foco dentro del control.
- **El punto que decide si la fase funciona: `stopPropagation`.** `classifyKey` (`key_gate.mjs:11-17`)
  clasifica una flecha sobre un `BUTTON` como `"global"`, y el manejador de `app.js:863` mueve el
  playhead: sin detener la propagación, abrir un desplegable con el teclado habría arrastrado el
  playhead por la lista de cues mientras el usuario recorre las opciones.
- **Patrón combobox**: el foco se queda en el botón y la opción activa se nombra con
  `aria-activedescendant`. Mover el foco a la lista habría peleado con el `pointerdown` de documento que
  cierra al pulsar fuera, y habría debido restituirlo al cerrar.
- **9 `<select>` migrados**, no los 5 del spec: los 4 de `feedback.js` no estaban en la auditoría de
  s78. Cierra el TODO abierto desde s33.
- **La comprobación en negativo destapó un falso positivo de la sonda misma.** Contra el código
  anterior falló en la aserción 2, no en la 1: **Chrome pinta su propio anillo `:focus-visible`**
  (`1px rgb(16,16,16)`), así que "existe un outline" pasaba con y sin la regla nueva. Corregida para
  afirmar el ancho y color exactos (`2px rgb(122, 167, 255)`); entonces sí falla en la aserción 1.
- **Verificación offline**: UI **174/174 en 24 archivos** (baseline 165/23). `probe_focus_dropdown.py`
  **PROBE OK a la primera**, y verificado que falla contra el código anterior. `probe_modal_keys.py`,
  `probe_settings.py` y `probe_inspector_groups.py` siguen en `PROBE OK` (la de inspector falló una vez
  por carrera de puerto al encadenar sondas, no por el producto).
- **Smoke en vivo en el CEF de OBS, 10/10**, cero excepciones a nivel protocolo: anillo de foco en el
  transporte y en el desplegable, flechas que recorren la lista **sin mover el playhead**, End que salta
  al final y desplaza la opción a la vista, Escape que cierra **sin disparar PANIC**, Enter que commitea,
  las etiquetas nuevas ("Restart", "Timeline") y, dentro del diálogo, **cero opciones en el ciclo de Tab**
  (0/3), que es la prueba del arreglo de `focusables`. **El primer intento falló por el fixture del
  smoke, no por el producto**, igual que en s78, s79 y s80: el show estaba vacío y el respaldo de buscar
  un botón "+" no encontró nada; se pasó a crear las cues por `add_cue` del bridge.
- **Despliegue**: 7 archivos de UI, los 7 con hash repo/instalado idéntico. Sin recompilar. Backups de
  lo reemplazado **archivados** en `.archive/deploy-backups/2026-08-02-focus/`.
- **Nota de cierre**: OBS **cerrado limpiamente** (`CloseMainWindow` + `WaitForExit`). Las cues de
  prueba se deshicieron con undo; el show quedó vacío y sin marca de modificado.

### 2026-08-02 — Sesión 80: errores con severidad + pestaña Log (plan 5 de 6 del slice de UX) — EJECUTADO, smoke en vivo 16/16

Plan `docs/superpowers/plans/2026-08-02-spectra-ux-errors-log.md`, 7 tasks, 6 commits
(`fae17f8`…`51dd19b`). Solo cliente: sin C++, sin ruta nueva, sin recompilar el dll.

- **Tres gap-checks del plan antes de ejecutar, a petición del usuario: 11 huecos.** Los dos que
  habrían dolido: (a) la comprobación en negativo de la sonda usaba `git stash`, pero llegado ese
  paso todo está commiteado, así que no habría guardado nada y la sonda habría pasado, leyéndose
  como "detecta la regresión"; (b) faltaba **toda la documentación** — el manual describía el
  sidebar como "two tabs" y el fallo HTTP como "a notice". El tercero, real pero silencioso:
  `probe_sidebar_lists.py` afirma la lista exacta de pestañas y la tercera la rompía, dejando roja
  una sonda que nadie iba a correr hasta la fase siguiente. Otros: `findCue` sin guarda sobre
  `show.lists` (un throw en render desmonta la raíz por el error boundary), `.log-what` sin
  `min-width: 0` (el `text-overflow: ellipsis` no actúa y la línea desborda el sidebar), tres
  pestañas donde cabían dos, `HEAD~4` frágil ante un commit intercalado, y el baseline de tests de
  `state.md` que se quedaba viejo.
- **Módulo puro `log_buffer.mjs`** (9 casos): `logEntry` filtra `cue_progress` y `bus_level` —los dos
  que llegan a decenas por segundo—, marca `cue_error`/`cue_broken` como `error`, y el llamante sella
  la hora, así que los tests son deterministas. `pushLog` recorta a 200 por la izquierda.
- **Toast con severidad**: `notice` pasa de string a `{message, severity}`; `info` se autodestruye a
  los 3 s, `error` espera un descarte manual. El fallo de importación pasa a `error`; el aviso de
  copiado sigue siendo `info`.
- **Pestaña Log**, tercera del sidebar, más reciente arriba y sin autoscroll. La `key` de fila la
  asigna el store con un contador propio, no el módulo puro, para que este siga sin estado.
  **Enganchado en `onEvent`, no en `applyEvent`**: `applyEvent` nunca ve `show_loaded`/`show_edited`
  y recibe desordenados los encolados durante un resync.
- **`_emit_event` en `dev_server`** (dev-only, sin tocar `GENERATION`): inyecta un evento arbitrario
  en el stream SSE. Sin él no se puede ejercitar offline ni el toast de error ni el log.
- **Verificación offline**: UI **165/165 en 23 archivos** (baseline 156/22). `probe_log.py`
  **PROBE OK a la primera**, y verificado que **falla** contra el código anterior
  (`no Log tab: Lists & Sets|Active Cues`), retrocediendo la UI al SHA anotado antes de la task 1.
  `probe_sidebar_lists.py` de nuevo en `PASS` con la pestaña añadida.
- **Smoke en vivo en el CEF de OBS, 16/16**, cero excepciones a nivel protocolo (`obs_listen.py`).
  **Los dos primeros intentos fallaron por el fixture del smoke, no por el producto**, igual que en
  s78 y s79: (a) el `stop_cue` caía sobre una cue que ya había terminado —el beep es corto— así que
  nunca hubo `cue_stopped`; (b) el parámetro de la cue HTTP se llama `destination`, no
  `http_destination` (ese es el *kind* del campo, `http_cue.cpp:53`), de modo que el toast saltaba
  por "unknown destination" y **no** por el fallo de red, que es el caso interesante. Corregidos,
  el error real llegó **a los 4 s** (`http GET http://127.0.0.1:9/nope -> Connection refused`), con
  la cue ya terminada: exactamente lo que justifica que el toast no se autodestruya.
- **Despliegue**: 7 archivos de UI, los 7 con hash repo/instalado idéntico. Sin recompilar. Backups
  de lo reemplazado **archivados** en `.archive/deploy-backups/2026-08-02-log/`.
- **Revisión completa del manual, en la misma sesión** (el hallazgo se anotó como TODO aparte y el
  usuario pidió hacerlo ya): el manual se había quedado atrás en los planes 2, 3 y 4, no solo en el 5.
  6 de las 11 páginas corregidas — el diálogo de configuración no aparecía en ninguna parte y el panel
  inferior seguía documentado con las 6 pestañas globales. Ver el TODO cerrado para el detalle.
- **Atajos de teclado del panel documentados** (`423d10c`), hueco preexistente que salió al revisar: el
  manual solo documentaba los 5 hotkeys de OBS. Los 6 atajos leídos de `app.js:828-870` y, sobre todo,
  **las tres condiciones en que NO se disparan** (campo de texto, diálogo abierto, control activable
  enfocado), que es lo que decide si un operador puede fiarse de la barra espaciadora en directo.
- **Nota de cierre**: OBS **cerrado limpiamente** (`CloseMainWindow` + `WaitForExit`). El show de
  pruebas (cues Smoke Beep / Smoke HTTP y el destino "Smoke Dead") era en memoria y no se guardó.

### 2026-08-01 — Sesión 79: color de cue y estados (plan 4 de 6 del slice de UX) — EJECUTADO, smoke en vivo 9/9

Plan `docs/superpowers/plans/2026-08-01-spectra-ux-cue-color.md`, 11 tasks TDD, 9 commits
(`9c4edec`…`e6509b9`). Única fase del slice que toca C++.

- **Gap-check del plan a petición del usuario, antes de ejecutar: 9 huecos**. Los tres que habrían roto
  la ejecución: (a) el test de la task 2 estaba escrito contra un fixture inexistente (`Fixture f` +
  `f.dispatch`) cuando el idioma real es `EngineFixture` + la función libre `apply_command`; (b) abría un
  segundo `namespace {}` anónimo en `commands.cpp`, que ya tiene uno; (c) la zebra condicionada con
  `[style*="--cue-bg"]`, que deja de casar en silencio si cambia el orden de las propiedades — sustituido
  por una clase `colored`. Dos contradicciones del spec resueltas a favor del código: la regla del número
  en verde **se borra** en vez de renumerarse (es uno de los tres mecanismos de estado que el slice saca
  de la fila, y borrarla elimina el único acoplamiento de orden entre dos tasks), y el desplegable de
  next action no necesita nada porque `.dd-cell .dd-btn` ya declara `color: inherit`. Faltaba
  `td.cue-icon` (fijaba `--dim`) y faltaba **documentar el comando nuevo**: `control-api.md` lista los
  comandos del bridge y la auditoría de s77 verificó que cuadraban exactamente, así que pasan a 69.
- **Core**: `ColorCuesCommand(cue_id, color)` colorea la cue y toda su descendencia guardando el color
  previo de cada una, molde de `RenumberCommand`. Con `edit_cue` habrían sido N comandos y por tanto N
  entradas de deshacer. `Engine::execute_command` ya emite `show_edited` para todo comando: sin trabajo
  de eventos.
- **Bridge**: `color_cue` (`cue_id`, `color`), reutilizando el helper `need_cue()`.
- **UI, dos módulos puros**: `cue_color.mjs` (paleta de 6, mezcla en sRGB al 70% sobre `--row`, luminancia
  WCAG) y `cue_status.mjs` (marcadores ordenados de la fila). **El color de texto no sale de un umbral de
  luminancia sino de comparar el ratio de contraste de los dos candidatos**: con umbral fijo, el amarillo
  mezclado (luminancia ≈0.29) recibiría texto claro a 2.7:1 cuando el oscuro da 5.9:1.
- **Render**: la fila declara `--cue-bg`/`--cue-fg`/`--cue-fg-dim` y la hoja compone; desaparecen el
  `background` en línea y la banda lateral. Columna de estado nueva (playhead, sonando/pausado, rota,
  desarmada) que se lleva los tres mecanismos que competían con el color: fondo azul de playhead, número
  en verde y badges rojas. Zebra solo en filas sin color. Playhead = contorno de acento 2 px + realce
  sobre su propio fondo. `td.target`, `td.actions button`, `td.cue-icon` y `.group-toggle` derivan de
  `--cue-fg-dim`; `.drop-into` pasa de lavado a contorno. Action Buttons bajo la misma regla
  (`--ab-fg`/`--ab-fg-dim`).
- **Dos comprobaciones de la sonda se estaban engañando y se corrigieron**: la cue `c1` del fixture de
  `dev_server` **ya trae color** (`0xFF8800`), así que "una fila sin color no lleva estilo en línea"
  estaba mirando una fila coloreada; y la comprobación del swatch habría pasado sin que el clic llegara,
  porque solo miraba si existía `--cue-bg`. Ahora afirma el valor exacto que produce el rojo (`#9d3f4e`)
  y el invariante correcto (ninguna fila lleva `background` en línea).
- **Verificación offline**: core **916 aser./246 casos** (baseline 903/243), host **1243/314** (baseline
  1232/312), UI **156/156 en 22 archivos** (baseline 145/20). `probe_cue_color.py` **PROBE OK**, y
  verificado que **falla** contra el código anterior (`first cell is not the status column: cue-icon`).
- **Smoke en vivo en el CEF de OBS, 9/9**: la fila viste el color exacto calculado (`#a29242` para el
  amarillo, no un lavado oscuro), texto oscuro sobre el amarillo y claro sobre el violeta, el playhead
  conserva el color de la cue, la columna de estado muestra el marcador, cero badges junto al nombre,
  colorear un grupo pinta sus 3 filas y **un solo undo las devuelve todas** al color anterior, sin
  excepciones in-page. **Los dos primeros intentos fallaron por el fixture del propio smoke, no por el
  producto**: creó 1 fila en vez de 3, y contar filas coloreadas no probaba nada porque la primera fila
  *es* el grupo y ya estaba pintada por los pasos anteriores; se pasó a comparar los valores de
  `--cue-bg` antes y después.
- **Decisión del usuario sobre el punto que el spec dejaba abierto**: el playhead **se queda con el
  contorno**, sin plan B. Sobre fila sin color se lee muy claro; sobre fila de color es más sutil pero
  visible y el triángulo de la columna de estado refuerza. La cue seleccionada conserva su color.
- **Despliegue**: dll RelWithDebInfo (literal `color_cue` verificado en el binario) + 7 archivos de UI,
  los 8 con hash repo/instalado idéntico. Backups de lo reemplazado **archivados** en
  `.archive/deploy-backups/2026-08-01-color/`.
- **Nota de cierre**: OBS **cerrado limpiamente** al final de la sesión (`CloseMainWindow` +
  `WaitForExit`, nunca `-Force`: un kill forzado lo hace arrancar en modo seguro y deshabilitar el
  plugin). El show de pruebas (un grupo con 2 hijos + 3 cues coloreadas) era en memoria y no se guardó.

### 2026-08-01 — Sesión 78: auditoría de UX + slice de UX (spec único, plan 1 de 6 EJECUTADO)

Auditoría de UI pedida por el usuario, decisión de arreglarlo todo en un slice, y ejecución del primer
plan. Spec y planes en `docs/superpowers/` (gitignored).

- **Auditoría (solo lectura sobre `host/data/ui`)**: 10 hallazgos en 3 grupos. A1 atajos globales activos
  con modal abierto; A2 controles de fila ocultos hasta el hover; A3 errores en el mismo toast efímero
  que los avisos; B1 cero estilos de foco y cero ARIA; B2 dos sistemas de desplegable conviviendo; B3
  jerga sin traducir en `retrigger`/`group_mode`; B4 glifos de texto donde el resto usa SVG; B5
  atenuación por opacidad sin medir; C1 edición en línea sin pista visual; C2 `choke_group` como entero
  desnudo; C3 inspector plano de ~15 campos.
- **Decisiones del usuario**: (1) arreglarlo todo, incluido C3, unificado con los dos TODO de UX abiertos
  ese mismo día, en **un solo slice**; (2) diálogo de configuración = **modal con nav lateral**, con la
  navegación partida en bloques **Show** (se guarda en el `.spectra`) y **Application** (`AppSettings`);
  (3) el **Log NO va en el modal** (propuesta suya, retirada tras exponer que el modal es bloqueante y
  con A1 además desarma el teclado): queda como pestaña del sidebar; (4) inspector en **5 grupos**
  (Identity, ‹tipo›, Timing, Behavior, Buttons) con la sección del tipo en segundo lugar; (5) paleta de
  **6 colores** + None + Custom, sin subir a 8 por accesibilidad porque Custom ya cubre el caso; (6) el
  color pinta **la fila entera** (referencia Reaper), no un velo; (7) selección múltiple **fuera** del
  slice.
- **Regla de superficies fijada**: sidebar = qué está pasando (Lists, Active Cues, Log); panel inferior =
  la cue seleccionada (inspector, timeline, waveform, warp); modal = ajustes que persisten.
- **Consultado en la doc de QLab 5** (no de memoria): el estado no vive en el fondo de la fila — playhead
  = triángulo en el borde, reproducción = barra de progreso (verde/amarillo), problemas = columna de
  estado con iconos; 20 colores (8+12) ampliados por deficiencia de visión del color; segundo color al
  arrancar (descartado aquí). Se adopta la separación: fondo para el usuario, estados a una **columna de
  estado** nueva.
- **Spec único** `2026-08-01-spectra-ux-slice-design.md`, 12 secciones, 8 fases, con **dos gap-checks**
  que añadieron: comando de color de grupo en core/host (colorear N hijos con `edit_cue` daría N
  entradas de undo); el teclado del `Dropdown` como **requisito previo** a migrar los `<select>` (si no,
  se sustituyen controles accesibles por otros que no lo son); filtrado de `cue_progress`/`bus_level` en
  el Log; enganche del Log en `onEvent` (no en `applyEvent`); sello de hora en cliente; contraste también
  en Action Buttons; zebra solo para cues sin color; `Application` vacío visto desde LAN; y **aplicar el
  color por propiedad `--cue-color`, no por `background` en línea** (un estilo en línea gana a las clases:
  es la razón por la que hoy el playhead descarta el color).
- **Bugs preexistentes encontrados por los gap-checks**: (a) **cerrar un desplegable con Escape disparaba
  `panic`** — `dropdown.js` escuchaba en captura sin detener la propagación y el manejador global lo
  recibía después; (b) Espacio nunca podía activar un botón enfocado (`preventDefault` + `go`
  incondicional); (c) `RenumberModal` reinicializa `start`/`step` en cada render mientras los inputs no
  controlados conservan lo tecleado → renumerado desde 1 en silencio si el panel repinta (anotado en TODO,
  no arreglado).
- **Ejecución troceada en 6 planes**, uno por fase, escritos **just-in-time**: un plan lleva rutas con
  número de línea y código exacto, y escribir cinco contra un árbol que van a modificar los anteriores
  fabrica referencias muertas. Dependencias reales: 2 depende de 1, 6 depende de 3.
- **PLAN 1 (teclado y modales) EJECUTADO**, 9 tasks TDD, 8 commits (`86c0ad8`…`f19ef6c`): módulos puros
  `key_gate.mjs` (5 casos) y `modal_stack.mjs` (4 casos); componente `modal.js` compartido con backdrop,
  trampa de foco, Escape y restitución; los 3 diálogos migrados (ya no queda ningún `modal-backdrop` en
  `app.js`); el manejador global consulta en vez de decidir.
- **El gap-check del plan cazó un bug antes de escribirlo**: el `ref` inline de `Modal` se reinvoca en
  cada repintado (preact llama al viejo con null y al nuevo con el elemento cuando cambia la identidad),
  lo que habría desregistrado el diálogo y devuelto el foco al primer control en cada evento del motor.
  Resuelto con callbacks estables cacheados por `id`.
- **La sonda CDP pasaba por vacío y se corrigió**: los `KeyboardEvent` sintéticos no llevaban `code`, y
  `app.js` decide con `e.code` — ni `panic` ni `go` se habrían disparado nunca. Verificado que la sonda
  **falla** contra el código sin arreglar (`Escape on a dropdown fired panic: ["panic"]`) y pasa con él.
- **Verificación**: suite UI **130/130 en 18 archivos** (baseline 121/16). Sonda offline `PROBE OK`.
  **Smoke en vivo en el CEF de OBS, 5/5 concluyentes**: Escape sobre desplegable abierto cierra sin
  postear nada; el foco entra en el diálogo; **el foco se mantiene en el último campo tras un repintado
  real del motor** (índice 1 → 1, la prueba del `ref` estable); Escape cierra y devuelve el foco al botón
  que abrió; Espacio sin diálogo sigue disparando `go`. Las dos primeras versiones del smoke daban falsos
  verdes (show vacío sin desplegables; inputs con HTML idéntico que no distinguían primero de último).
- **Despliegue**: 7 archivos de UI copiados, hashes repo/instalado verificados; backups de `app.js` y
  `dropdown.js` **archivados** en `.archive/deploy-backups/2026-08-01-ui/`. Sin recompilar: el plan no
  toca C++.
- **PLAN 2 (diálogo de configuración) EJECUTADO**, 8 tasks TDD, 8 commits (`f538afe`…`676bc15`):
  `settings_nav.mjs` puro (5 casos) con el reparto Show/Application; `settings.js` con navegación
  lateral que **reutiliza los seis paneles sin tocarlos**; `Modal` gana `className` para el diálogo
  ancho; `resolveBottomTab` pierde las seis ramas globales; `NetworkModal` eliminado y su contenido
  convertido en la sección Network del bloque Application; botón Settings en el transporte.
- **El gap-check del plan 2 cazó dos cosas**: (a) cerrar el diálogo dejaba el **Learn corriendo** —
  `startLearn` (`app.js`) mantiene un poll de 120 ms que solo para al capturar, así que un Learn
  abandonado habría reescrito un binding con el diálogo cerrado; resuelto desarmando en
  `setSettingsOpen(false)`. (b) `.set-body` debe ser contenedor flex en columna: los paneles fueron
  escritos como hijos de `.bottom-panel` y `.bus-panel` es `flex:1; min-height:0; overflow-y:auto`.
- **Trampa de caché en las sondas, corregida en las dos**: Chrome se lanza con la URL, así que la
  primera carga ocurre **antes** de que `setCacheDisabled` tenga efecto, y `cdp_profile` se comparte
  entre ejecuciones. La sonda del plan 2 falló por eso con un mensaje engañoso ("no Settings button")
  cuando en realidad servía un `strings.json` cacheado. Ambas sondas hacen ahora
  `Page.reload{ignoreCache:true}` tras conectar.
- **Verificación plan 2**: suite UI **135/135 en 19 archivos**. `probe_settings.py` y
  `probe_modal_keys.py` en `PROBE OK`. **Smoke en vivo 7/7**: panel inferior solo con lo contextual;
  diálogo con ambos bloques y 7 secciones; las 6 secciones de Show pintan; alta real de un bus desde el
  diálogo (1→2 filas); sección Network con URLs y puerto; Escape cierra y devuelve el foco; Espacio no
  dispara GO con el diálogo abierto; y **el `learn_poll` se congela en 8 al cerrar** (armado→8, tras
  cerrar→8, 2 s después→8), que es la prueba del desarmado.
- **PLAN 3 (inspector agrupado + choke group) EJECUTADO**, 7 tasks TDD, 8 commits (`7f79b38`…`dbe77be`):
  `choke_groups.mjs` puro (6 casos); `inspectorSections` en `layout.mjs` con `clampInspectorSections`
  (4 casos); `inspector.js` repartido en `IdentityFields`/`TimingFields`/`BehaviorFields` + componente
  `Section`; orden **Identity → ‹tipo› → Timing → Behavior → Buttons** (la sección del tipo sube al
  segundo puesto y Buttons baja al último); `ChokeField` con desplegable None + grupos usados + "New
  group (n)"; `tab_basics` borrado de `strings.json`.
- **El gap-check del plan 3 cazó tres cosas antes de escribir código**: (a) `Section` definido dentro de
  `Inspector` habría tenido identidad nueva en cada dibujo y preact habría remontado el subárbol
  `<details>` entero **perdiendo el foco mientras escribes** — va a ámbito de módulo; (b) el plan ponía
  Buttons la primera, contra la tabla del spec; (c) el evento `toggle` de `<details>` no tiene
  precedente en el codebase y un fallo silencioso ahí significaría que el plegado nunca se guarda — se
  usa `onClick` en el `summary` con `preventDefault` y estado controlado por props.
- **Fallo de proceso propio**: se commiteó `eadca3f` sin comprobar la suite (verificación y commit en el
  mismo comando). Había un caso rojo real — el round-trip preexistente de `layout.test.mjs` comparaba
  contra un literal sin el campo nuevo. Corregido en `c55b297`.
- **Verificación plan 3**: suite UI **145/145 en 20 archivos**. `probe_inspector_groups.py` **PROBE OK a
  la primera**, con la comprobación de orden en positivo (`["identity","audio","timing","behavior"]`,
  posible porque la primera cue del fixture es `c1` tipo audio y no grupo). **Smoke en vivo 4/4**: orden
  y estado inicial correctos; **el foco se mantiene tras un repintado del motor dentro de una sección**
  (prueba del `Section` a ámbito de módulo); el plegado de Behavior llega a `localStorage`; choke
  ofrece `None, New group (1)`.
- **Bug de `RenumberModal` ARREGLADO** (fuera de plan, a petición del usuario): los valores se leen de
  los inputs al pulsar OK en vez de rastrearse en variables de la función. **Reproducido primero contra
  el código anterior** desplegando el `.bak`: teclear 50 + un repintado del motor →
  `{"cmd":"renumber","start":1,"step":1}`; con el arreglo → `start:50`. Desaparecen los dos `onChange`.
- **Nota de cierre**: OBS quedó abierto (lanzado con `--remote-debugging-port=9222`); show vacío, solo
  el bus `Main`, cero triggers: las cues, el bus y el trigger de las pruebas se deshicieron.


<!-- Anexado en s112 (2026-08-16): sesiones 98-107, extraídas de state.md por
concatenación, texto literal, orden como estaba en el fuente (de la 107 a la 98). -->

### 2026-08-15 — Sesión 107: el corte del final de cue tampoco era nuestro

Montaje verificado antes de medir: dll instalado con sha256 idéntico al construido
(`E54C7E1A…`) y los dos posteriores al último C++ (fuente 17:07, build 17:09, deploy 17:17). OBS
relanzado con `--remote-debugging-port=9222`; bridge en el 4470, obs-websocket en el 4455.

- **La lectura previa mató mi propia hipótesis antes de encender nada.** El detalle de s104 —audio
  extra a nivel pleno *añadido* pasado el final— no lo explica un desmontaje, que corta y no añade,
  así que apunté al anillo del bus. Se cae en `attach_to_bus:440-443`: el primer miembro es el
  reloj y el reloj se alimenta de `audio->data` (`:599`), de modo que una sola cue en Main no toca
  ningún anillo. De ahí sale el TODO nuevo del anillo, que es otro caso.
- **De los dos candidatos que anotaba s104 no queda ninguno**: `clear_on_media_end` no aparece en
  ningún `.h` ni `.cpp` de `host`, así que ese ajuste lo pone libobs y no nosotros.
- **La pregunta que se midió no fue "cuál de nuestros candidatos es" sino "es nuestro".** s104 midió
  el corte solo sobre una cue de Spectra; la comparación contra una fuente estándar de OBS por la
  misma cadena nunca se había hecho.
- **Instrumento validado antes de creerle nada**: el propio wav del tono, pasado por el mismo
  analizador, enseña la rampa como escalera (94,6 · 83,9 · 69,0 · 51,8 · 47,2 · 34,2 · 18,9 · 7,4).
- **Resultado, 8 parejas**: fuente estándar con descensos `0 0 0 0 0 1 2 5`, cue de Spectra
  `0 0 0 0 1 2 2 3`. **Media 1,0 bloques las dos, mediana 0 las dos.** Indistinguibles.
- **No es el codificador**: el control offline (`aac_control.py`) pasó el tono por la cadena exacta
  del perfil —`Output/Mode` es `Simple`, `RecFormat2` `hybrid_mp4`, `RecAudioEncoder` `aac`— en
  diez desfases del marco de 1024 muestras, y la rampa sobrevivió los diez con desviación máxima de
  0,2 puntos.
- **Los ~80 ms de audio extra del TODO no existen.** Las 16 tomas dan entre 4,980 y 4,996 s
  audibles contra 5,000 s del archivo: todas cortas, ninguna larga.
- **"Le pasa a cualquier cue que acabe con señal" también era falso**: es intermitente, y en la
  tanda intermedia la cue reprodujo la rampa entera en 4 de 6 tomas.
- **Dos defectos de medición propios, los dos destapados por seguir midiendo y no por revisar.** La
  primera métrica tomaba el último bloque por encima del 50% del pico, así que **no podía** informar
  por debajo del 50%: una rampa perfecta tocaba fondo en "52%" y se leía como un corte, y sobre esa
  lectura llegué a afirmar lo contrario de lo que acabó saliendo. Y silenciar la fuente estándar
  entre tomas dejó 4 de 5 mudas, con lo que la primera comparación se apoyaba en n=2.
- **`Lossless` se descartó por coste, no por criterio**: en modo `Simple` graba AVI con vídeo
  huffyuv, decenas de GB para 16 tomas. El control de AAC hizo innecesario tocar el perfil.
- **Anotado sin explotar**: la tanda con el bus en `none` dio descensos de 5, 7, 8 y 7; la tanda
  audible con `monitor_and_output` dio 0 en la mitad. Encaja con la inanición de CPU del monitoring
  que estableció s104 en esta máquina de 4 hilos, pero con una tanda de cada no se afirma.
- **Cero archivos de producción tocados.** Las **9** herramientas de la sesión viven en el
  scratchpad y no en el repo, como las de s105. Las dos que valdría persistir en `tools/debug` son
  `probe_cue_tail_pcm.py` (la comparación de colas que cerró el defecto) y
  `probe_loop_seam_audible.py` (la del bucle, que sirve al TODO que sigue abierto); las otras siete
  son andamiaje de un solo uso.
Segunda parte: **el artefacto del punto de bucle, que era la otra mitad del plan, queda medido y
resulta ser real.** El detalle está en su entrada del TODO; lo que no cabe allí:

- **El material se eligió para que un transitorio en la costura solo pudiera ser del mecanismo**:
  480 Hz son 100 muestras por ciclo a 48 kHz, así que una región en milisegundos enteros es un
  número entero de ciclos; a 440 Hz (el tono de s104) un ciclo son 109,09 muestras y **toda costura
  clickearía por construcción**, midiendo el tono en vez del plugin. La región va por dentro
  (1000-3000 ms) para que las rampas del archivo no caigan nunca en una costura.
- **Ese diseño no se sostuvo del todo en la práctica**, y es el límite de la toma: el periodo salió
  1,963 s contra los 2,000 de la región, o sea que el seek no aterriza donde se le pide.
- Suelo plano (mediana 32, p95 34) y pico 8043: la toma es limpia y el recuento vale.
- **Segunda corrida con `SPECTRA_LOOP_DEBUG` vivo**, que es la que atribuye los tres transitorios y
  destapa el error de región. OBS se cerró con `CloseMainWindow()` —un `WM_CLOSE` limpio, no un
  `Stop-Process`— y se relanzó con la variable puesta en el entorno del proceso. El patrón se
  reprodujo idéntico: 13 transitorios, mismos tríos, periodo 1,962 s.
- **El `auto_devamp` de la última vuelta no produce transitorio**, y el `media_ended` cae 135 ms
  antes de lo que predice la alineación. Ninguno de los dos se ha perseguido.

Sin hacer, por decisión del usuario al cerrar: **el arreglo del bucle, que arranca con brainstorming
en la próxima sesión**. Los cuatro caminos y la recomendación quedan en el TODO.

- **Queda en la máquina**, contado y no estimado: **30 grabaciones** de esta sesión en
  `C:\Users\mykl\Videos` (4,6 MB, de 19-20-33 a 20-12-25; el directorio tiene 44 de hoy, las otras
  14 son de s104-s106) y **5** `01-tour.spectra.autosave.aside-*`, uno por corrida. La escena
  `spectra-endtest`,
  el routing del bus Main y la escena de programa `spectra OBS testing` quedaron restaurados.

### 2026-08-15 — Sesión 106: el host deja de abrir modales que nadie le pidió

Petición del usuario: el TODO de `open_show` colgado tras un modal, y de paso el resto de modales
bloqueantes.

- **Inventario completo antes de tocar nada: cinco modales, los cinco en `bridge_server.cpp`** y
  ninguno fuera de ahí (`core` no enlaza Qt). Los cinco cuelgan de comandos que
  `command_needs_loopback` ya restringe, así que un peer de LAN nunca pudo dispararlos.
- **El defecto no era "el host abre modales", sino que dos comandos que el llamante tiene razón para
  creer no-interactivos se volvían interactivos sin avisar.** Uno era el conocido; el otro **no
  estaba anotado en ninguna parte**: un `save_show` liso sobre una obra nunca guardada caía en la
  rama `need_path` y el transporte reentraba en `begin_save_show` con `save_as`, abriendo un
  `QFileDialog` que nadie pidió.
- **Y de la explicación de s95 —que el bridge sigue atendiendo por el event loop anidado de Qt— sale
  un tercer defecto que nadie había medido**: nada impedía que un segundo comando de diálogo apilase
  un segundo modal sobre el primero, con el orden de desmontaje decidido por quien pulsara.
- **Principio del arreglo**: un comando o hace su trabajo, o contesta al momento con un error legible
  por máquina que dice qué le falta. Quién pregunta, y cómo, lo decide el panel.
- `open_show` contesta `autosave_newer` **con la ruta que resolvió**, porque el Open del panel manda
  el comando sin ruta y sin ese dato el reintento volvería a abrir el selector. La ausencia de la
  clave `from_autosave` es la pregunta; `from_autosave: false` es una respuesta y sigue adelante.
- **`result_json` descartaba `data` en los fallos** (`bridge_commands.cpp:972`), así que un error no
  tenía dónde devolver contexto. Levantado, con test propio y su negativo.
- **`DialogGuard`**, ligado a ámbito para que ningún `return` temprano deje el flag encendido; el
  segundo comando recibe `dialog_busy`. El panel lo trata como `cancelled` y no como error: el
  diálogo que pedía está en pantalla, no ha fallado nada.
- **El `#include <QMessageBox>` se va del árbol entero**: era su único uso.
- **Comprobado que `apply_command` también atiende `save_show`** (`:504`), alcanzable **solo desde
  triggers** porque el transporte lo intercepta antes. Ahí el `need_path` ya moría sin diálogo antes
  de este cambio: sin regresión, y es lo correcto — una nota MIDI no debe abrir un Save As.
- **Cuatro sondas mandaban `open_show` sin respuesta** y quedaban expuestas al rechazo nuevo: llevan
  ya `from_autosave: False`. El `aside_autosave` de `probe_cue_clicks.py` queda redundante y así está
  anotado; no se retira porque además garantiza medir la obra tal como está commiteada.
- **Suites**: host **2521/522** (era 2512/520, los dos casos nuevos), core **966/260** y UI
  **295/295** sin cambio. `bridge_server.cpp` no entra en el target de tests, así que se verifica
  compilando el plugin.
- **Smoke en vivo nuevo, `tools/debug/smoke_dialog_answers.py`: 20 comprobaciones, 20 en verde.** La
  cifra que cierra el TODO: la negativa de `open_show` llega en **3 ms**, contra los **más de 120 s**
  que midió s105. Las dos últimas recorren la cadena entera sin nada simulado — botón Open, selector
  nativo conducido por `WM_SETTEXT`, la pregunta del panel y su respuesta.
- **Dos fallos eran de la sonda y quedan escritos en ella.** Esperaba por reloj y leyó el DOM 2 s
  antes de que el modal llegase, declarando un fallo que el producto no tenía; y seleccionaba por
  `#confirm`, que **no existe** — `modal.js:74` usa el `id` solo para el `ref` de foco y nunca lo
  renderiza, así que la lista salía vacía y se leía como "no hay modal".
- **Desplegado dll + `app.js`/`inspector.js`/`strings.json`**, verificados por sha256 y `diff` contra
  el fuente. Lo sustituido, en `.2026-08-15-e.bak` junto a lo desplegado.

Aparte del producto: **cerré OBS con `Stop-Process -Id <pid>` y arrancó en modo seguro**. El hook
`obs-kill-guard.js` no lo paró por dos agujeros a la vez — el comando no contenía la cadena `obs64`
(mataba por pid numérico) y no llevaba `-Force`, que era lo único que el hook miraba. **`-Force` no
era la línea**: `Stop-Process` llama a `TerminateProcess` con o sin él. Hook reescrito para exigir
`stop-process`/`taskkill` más OBS como objetivo, reconocido por nombre **o resolviendo el pid contra
`tasklist`**; 7 casos probados, incluido el comando exacto que falló. Ya no bloquea por `-Force` a
secas, así que el rodeo de s91 y s102 con `Copy-Item` queda obsoleto. Vive fuera del repo.

### 2026-08-15 — Sesión 105: el motor giraba, y con él se van el exceso del bucle y el salto de la barra

Se desplegó por fin la instrumentación que s104 dejó escrita sin compilar. El primer `repeat 5` con
el dll instrumentado dio 64680, 18001, 27478, 7839 y 7922 ms contra 7000 declarados: el defecto
reproducido, y más disperso que nunca.

- **El número que no cuadraba no era ninguno de esos.** `stale:end` contaba **17984, 14254 y 19144
  ticks del motor en ~93 ms** — unos 200 por milisegundo, cuando `engine_thread.cpp:41` está escrito
  para esperar 5 ms. Confirmado desde fuera antes de tocar nada, midiendo CPU del proceso: en reposo
  19% de un núcleo, **reproduciendo una sola cue, 116%**. Dos señales independientes.
- **El motor se autoalimentaba.** `EngineThread::run` salía de `cv_.wait_for` en cuanto la cola no
  estaba vacía, y cada tick la llenaba él mismo: `MediaPlayback::update` → `cb_.on_progress`
  (`audio_cue.cpp:118`, incondicional en cada tick) → `marshal_` (`engine.cpp:241`) → `post`. Cada
  tick compraba el siguiente sin esperar. En una máquina de 4 hilos, un cuarto de la máquina por cue
  viva.
- **Arreglo**: el tick pasa a tener plazo propio (`wait_until` sobre `next_tick`); los comandos se
  siguen atendiendo en cuanto llegan, así que el GO no gana latencia.
- **El test falla primero y offline**, sin OBS: un tipo de cue falso que emite progreso en cada
  `update` daba **9120 ticks en 200 ms** contra el tope de 200 (la cadencia de 5 ms da ~40).
- **El exceso del bucle era la inanición del hilo de medios de OBS, no la costura del bucle.** Tras
  el arreglo, **15 corridas** entre 6752 y 6868 ms contra 7000 declarados: dispersión de **104 ms**,
  donde antes era de 56.841. Cero cierres por `region_eof` —la rama que s103 señalaba como
  sospechosa— y las ventanas `stale` bajan de ~17.000 ticks a **15**. En vivo, reproducir pasa de
  116% a **26%** de un núcleo (reposo 20%). El TODO del bucle queda cerrado; ni la fórmula ni el
  recorrido del runtime tenían nada que ver, como ya decía la aritmética de s103.
- **La pista de s104 queda corregida**: el `audio is lagging` **no era la causa** y sigue ahí tras el
  arreglo, una vez por salto de bucle y en una banda estrecha de 345-440 ms. Lo que sí desapareció es
  su cola larga. Está en el TODO.
- **Segunda parte, por observación del usuario: la barra de progreso da saltos.** Medido en los
  eventos SSE que el panel pinta: **dos saltos atrás por corrida, de 18,9 y 19,9 puntos**, uno por
  vuelta. En el pico, `progress=0.572` con `media_pos=2507` cuando lo correcto era 0,358.
- **Las dos mitades del cálculo no estaban sincronizadas**: el cruce suma la región a
  `region_consumed_` de inmediato (`media_playback.h:198`) mientras `media_time` sigue devolviendo la
  posición previa al salto durante los ~100 ms que tarda en aterrizar. Quien suma las dos —el
  progreso de `audio_cue.cpp`— contaba la región dos veces.
- **Arreglo en el accesor de publicación**, no en la lógica: `MediaPlayback::media_time()` devuelve
  `loop_start_` mientras el salto está en vuelo (`vamping_ && !region_armed_`), que es lo que
  `loops_done` ya dice en ese mismo instante. `update()` sigue leyendo el backend directo, así que
  el bucle y el out-point no cambian. La explicación de s103 para este síntoma (`region_consumed_`
  avanzando a tirones) queda sustituida por esta.
- **En vivo tras el arreglo: cero saltos atrás**, serie continua (0.345 → 0.357 → 0.384) con
  `media_pos=1000` y `loops_done=1` coherentes. El escalón residual es de 2,7 puntos y se reabsorbe
  en una muestra. Duraciones remedidas después: 6759-6819, sin cambio.
- **Suites**: core **966/260** (era 962/259), host **2512/520** (era 2509/519). Los dos incrementos
  son los dos tests nuevos. UI sin tocar.
- **Herramientas de la sesión, en el scratchpad y no en el repo**: el medidor de CPU del proceso y el
  registrador de eventos `cue_progress` (un `EventSource` propio en la página, que no perturba el del
  panel).
- Los dll sustituidos quedan como `.2026-08-15-b/-c/-d.bak` junto al desplegado.

Tercera parte: la observación con la que cerré la sesión —que las cifras de clicks de s104 estaban
contaminadas por el giro— **era falsa, y la retiro**. El arnés de s104 crea un `ffmpeg_source` propio
como fuente bajo prueba, no una cue, así que el motor estaba parado durante aquellas tomas. Lo que sí
falta es el caso que nunca se midió, el camino propio de Spectra, y para eso queda
`tools/debug/probe_cue_clicks.py` nuevo, que monta ese caso: el tono como cue de audio, el bus Main
en `monitor_only` para que llegue al monitor y no a la mezcla, y el loopback grabando el endpoint.
Deja la obra, el bus y las fuentes como estaban, y no guarda nada en disco.

- **La primera toma no valía, por la trampa que el arnés de s104 ya documenta**: el usuario estaba
  escuchando otro audio en la misma máquina y el loopback captura el dispositivo entero. Salieron 62
  transitorios con el suelo desigual (mediana 54, p95 204). La sonda lo detecta sola comparando p95
  contra mediana, y el aviso saltó.
- **Con la máquina en silencio, tres tomas: 2, 3 y 2 clicks por 30 s**, las tres con el mismo suelo
  (mediana 9, p95 10 — más plano aún que el 18/19 de s104) y pico ~2600, o sea ninguna muda.
- **Y la comparación sale a favor del plugin**: la fuente estándar de OBS daba 9 y 7 con prioridad
  Normal, y 1-2 sólo con la prioridad subida. La cue de Spectra da 2-3 **con la prioridad sin
  tocar**, medida con OBS en `Normal`. El camino propio no añade clicks.
- **Un matiz que la sonda no puede resolver**: en la primera toma buena, uno de los dos transitorios
  cae en 2,626 s, antes del disparo nominal de la cue a los 3,0 s. El inicio real de la grabación no
  coincide con el `StartRecord`, así que el origen de tiempos no es exacto y ese hit puede no ser
  audio de la cue.

- **La sonda nueva pisó tres trampas y las tres quedan escritas en ella**: `StopRecord` contesta
  antes de que el muxer cierre el archivo (la primera toma salió de 7,64 s en vez de 14, con errores
  de decodificación), el `routing` del bus sale vacío si se lee antes de que `BusManager` escriba de
  vuelta el monitoring aplicado, y el `.autosave` hay que apartarlo antes de `open_show`.

### 2026-08-15 — Sesión 104: los clicks no eran de Spectra, y el medidor que lo demostró

Petición del usuario al abrir el TODO del bucle: "a veces oigo artefactos y clicks, a ver si algo
está haciendo que no se reproduzcan los archivos correctamente". Resultó ser un asunto aparte del
bucle, y el que más importa para su uso principal, que es directo: **el monitoring de OBS es la
salida del espectáculo, no un accesorio**.

- **La cadena de descartes, cada eslabón con su medición.** No es el material: los tres wav de
  ejemplo están limpios a nivel de muestra, con las fronteras de nota en cruce por cero exacto y
  paso de wrap de 0-1 — aunque su envolvente de pico es plana de principio a fin, o sea tonos con
  puerta dura sin ataque ni caída. No es el remuestreo: OBS va a 48000 y los ejemplos a 44100,
  pero un tono generado a 48000 clickea igual. No es el dispositivo ni el driver: `ffplay` del
  mismo archivo por el mismo dispositivo suena limpio. **No es Spectra: una fuente de medios
  estándar de OBS, sin plugin y sin bus, clickea igual.** Y no es la mezcla de salida: la
  grabación directa de una reproducción monitorizada salió impecable.
- **La arquitectura del bus fue la hipótesis principal y cayó.** `spectra_bus` es una fuente
  asíncrona propia: los miembros entregan por `obs_source_add_audio_capture_callback`, el miembro
  reloj mezcla los rings y reinyecta con `obs_source_output_audio` usando **el timestamp y el
  tamaño de bloque del miembro** (`real_obs_backend.cpp:626-631`), con la ruta directa silenciada
  y monitoring `NONE` en el miembro (`:451-452`). Explicaba bien la asimetría medida. La descartó
  la fuente estándar de OBS, no la lectura del código.
- **Dejar de preguntar al oído fue lo que desbloqueó la sesión.** El rig: una fuente
  `wasapi_output_capture` del dispositivo por defecto con monitoring `NONE` captura por loopback
  lo que suena; la fuente bajo prueba en `MONITOR_ONLY` para que no llegue a la mezcla; OBS graba
  disparado por obs-websocket; y un detector de segunda diferencia cuenta los transitorios, que
  sobre un seno puro destacan ~200 veces sobre el suelo.
- **Cifras, todas con el mismo suelo (mediana 18, p95 19)**: colección vacía con una sola
  monitorización y prioridad Normal, **9 y 7** clicks por 30 s; con prioridad **High**, **1, 2 y
  2**; colección real del usuario con prioridad Normal, **5**.
- **La causa es planificación de CPU**, y lo confirmó el usuario desde fuera: los clicks aparecen
  siempre al abrir o minimizar otra aplicación. La máquina es un HP EliteDesk 800 G3 DM con un
  i5-6500 de **4 núcleos y 4 hilos**. El log de OBS añade `Running as administrator: false` y Game
  Bar / Game DVR encendidos.
- **OBS ignora su propio `ProcessPriority`.** Estaba en `global.ini`; la hipótesis del usuario
  —que la instalación por Steam leyese otro archivo— llevó a `user.ini`, que es donde OBS 30+
  guarda los ajustes de usuario. Puesto en los dos, el proceso sigue arrancando en `Normal`. No es
  modo portable: el cambio de `MonitoringDeviceId` en `basic.ini` sí surtió efecto. Subirla en
  caliente funciona y no persiste, así que queda un lanzador en ACTA [15].
- **Dos tomas se perdieron por defectos del propio rig, y las dos dejaron firma en el suelo.** Una
  se contaminó con un vídeo de YouTube sonando a la vez (suelo 18/243 en vez de 18/19). La otra
  salió muda porque apunté el monitoring de OBS a un dispositivo explícito mientras el loopback
  seguía escuchando el de por defecto — y ahí **cero clicks no era éxito**. El medidor avisa ahora
  de la toma muda.
- **Herramientas nuevas, verificadas contra tomas conocidas**: `tools/debug/audio_click_meter.py`
  (reproduce el 7 y el 1 de las tomas de hoy) y `tools/debug/obs_audio_loopback.py` (corre entero
  y borra lo que crea). Los límites están escritos en sus cabeceras: el loopback captura todo el
  dispositivo, la grabación es AAC, y el detector presupone material simple.
- **Sale un defecto nuevo, ese sí nuestro y sí en la salida**: el corte a amplitud plena al final
  de cue. Está en el TODO.
- **Y una pista para el bug del bucle**, sin explotar: el log de OBS guarda entre las 12:36 y las
  12:40 retrasos de 164, 371, 613, 1432, 2329 y 2425 ms con `at max audio buffering. Restarting
  source audio`, sobre `spectra_audio` y `Spectra Bus: Main`. Mismo orden de magnitud que los
  excesos medidos en s103.
- **Instrumentación del bucle escrita y sin desplegar**: `media_playback.h` emite `media_ended`,
  `end:restart`/`end:restarted`/`end:finish`, `crossing`, `auto_devamp`, `out_point`, `seek_file`
  (con posición antes y después del seek) y `stale:begin`/`stale:end` con el número de ticks.
  Gateada por `SPECTRA_LOOP_DEBUG`: sin la variable no abre archivo. Suite host **2509/519**,
  idéntica a la baseline. **El dll del plugin no se ha recompilado ni desplegado.**
- **Configuración del usuario que queda tocada**: `ProcessPriority=High` en `global.ini` y en
  `user.ini` (inocuo, OBS los ignora), backups `.2026-08-15.bak` de los tres ini, y la colección
  de escenas `spectra-audio-test` creada y no borrada. "Sin Título" restaurada y verificada con
  sus 12 fuentes.

### 2026-08-15 — Sesión 103: el dispositivo que un `open` fallido dejaba bloqueado

- **El estado era un `bool` para un dominio de tres valores.** `Port::opened` valía `false`
  tanto en "registrada y aún sin abrir" como en "ya muerta", y la exclusividad
  (`serial_capability.cpp:147`) ni lo miraba: reclamaba la ruta por el hecho de existir la fila.
  Ahora `Port::State` con `pending`/`open`/`closed`; la exclusividad rechaza contra `pending` y
  `open`, y `do_write` exige `open` — misma respuesta que antes en los dos casos que eran `false`.
- **Y `closed` no significaba lo mismo en las tres rutas que lo emiten**, que es lo que decidió
  el arreglo. En los dos fallos de `open` (`real_serial_port.cpp:100`, `:105`) el dispositivo
  está libre; cuando muere el lector (`:137`), `handle_` seguía abierto hasta el destructor.
  Liberar la ruta con cualquier `closed` habría cambiado un `busy` falso por un `open` que
  contesta ok y muere con `busy`. Arreglado en el puerto: el lector cierra el handle bajo
  `write_mutex_` antes de anunciar, y el destructor toma ese mismo mutex para su `CancelIoEx`,
  que hasta ahora leía `handle_` sin sincronizar.
- **La sonda afirmaba el defecto como comportamiento correcto**: `smoke_serial_live.py`
  esperaba `ERR:busy` en "the host still refuses it, from its own table". Invertido, y con una
  comprobación nueva de que la fila **sigue viva** para que su dueño la cierre — borrarla al
  recibir `closed` haría que `write` contestase `not_found` en vez de `closed`.
- **Medido en vivo con el dll de hoy** (sha256 del desplegado igual al compilado): sonda
  **40/40**. El bloque 4 sigue en verde, así que la ventana `pending` no perdió su reclamación.
- **Sin verificar en vivo**: la rama del lector muriendo con el dispositivo aún presente. Un par
  de com0com no se desenchufa.
- Suite host **2509/519**, era 2507/518.
- Lo sustituido, en `spectra-obs.dll.2026-08-15.bak` junto al desplegado.

Segunda parte de la sesión: el TODO de la duración con bucles, medido y no resuelto. El detalle
está en su entrada del TODO; lo que no cabe allí:

- **`tools/debug/probe_loop_duration.py`** es nuevo: barre `loop_count`, repite una configuración
  N veces para ver dispersión, y cambia el archivo de la cue por otro para separar "pasadas de más"
  de "coste de seek". No guarda la obra, así que `01-tour.spectra` en disco no se toca.
- **Los beds de 2, 4 y 10 s se generaron fuera del repo** (mismo formato que `bed.wav`: mono,
  16 bits, 44100, notas de 500 ms), porque son material de una medición y no de la obra de ejemplo.
- **Los vúmetros de OBS se mueven y no se oye nada: es configuración, no defecto.** El monitoring
  por defecto es `none` (`app_settings.cpp:28`) y se aplica por bus (`bus_manager.cpp:52-58`); con
  `none` OBS manda el audio a la mezcla de emisión y no a los altavoces, y los vúmetros se mueven
  igual. Hay que poner el bus en `monitor_and_output` para oírlo. En s101 sí se oía, así que cambió
  entre medias.
- **La línea de progreso a saltos que se ve en la cue 3 es el mismo fenómeno**: `region_consumed_`
  sólo avanza cuando la vuelta se cierra por la rama que la contabiliza (`media_playback.h:150`
  y `:169`).

### 2026-08-15 — Sesión 102: `real_serial_port.cpp` ejecuta por primera vez, 37 comprobaciones

Último de los cuatro smokes en vivo que quedaban. Los 23 test cases de
`test_serial_capability.cpp` ya cubren la capacidad entera contra el fake, así que el smoke no
mide nada de eso: sólo lo que hay bajo la costura, que nunca había corrido.

- **Secure Boot apagado es lo que hizo esto posible** (`UEFISecureBootEnabled: 0`, HVCI sin
  correr): la build firmada de com0com es de 2016 con firma cruzada, y con Secure Boot activo
  no habría cargado. La firma no es del autor del proyecto sino de un tercero, *CyberCircuits*;
  válida por el sello de tiempo, con el certificado expirado en 2018.
- **El instalador creó dos pares, y sirven para cosas distintas**: COM4/COM5 queda en la clase
  `Ports` estándar y obtiene friendly name, CNCA0/CNCB0 queda en la clase propia de com0com y
  ejercita la rama de fallback (`info.name = info.path`). Yo había predicho que com0com no
  entraría en `Ports`, y era falso.
- **El par se verificó antes de construir nada encima**: datos en las dos direcciones, cruce
  RTS→CTS afirmado en **los dos estados** (no sólo el alto), y una escritura con CTS bajo
  bloqueando 3015 ms contra un WriteTimeout de 3000.
- **El `busy` que pedía el TODO no llega a Win32.** `serial_capability.cpp:151` contesta desde
  su propia tabla antes de tocar el sistema, y el fake ya lo cubría. La rama de
  `open_error_name` sólo se abre con el puerto tomado por **otro proceso**, y entonces la forma
  es otra: `open` devuelve ok y el fallo llega como evento `closed`.
- **`list` ofrece puertos que `open` rechaza**: CNCA0 y CNCB0 salen en la lista porque
  `SERIALCOMM` los registra, y abrirlos da `bad_args` por el prefijo que exige `valid_com_path`.
- **La cota de escritura documentada es real**: 2014-2019 ms para 7 bytes contra los 2007 que
  dan `kWriteConstMs` + 1 ms/byte.
- **Y esa escritura congela el bridge entero.** `caps_.dispatch` corre inline en el hilo de Qt
  (`bridge_server.cpp:294`), sin el `engine_.post` que sí usan los comandos (`:338`). Una
  petición lanzada 200 ms dentro de una escritura de 2019 ms tardó **1816 ms**: exactamente lo
  que le quedaba a la escritura. No es como el modal de s95, que sí seguía atendiendo.
- **El agrupado de lecturas se midió por primera vez**: 200 bytes de golpe llegaron como **1
  evento**. La afirmación de `real_serial_port.cpp:17-19` se sostiene.
- **El cierre al desactivar se afirmó desde fuera del panel**, con otro proceso intentando
  tomar el puerto, y en los dos estados: `denied` mientras el plugin lo tenía, `ok` después.
- **Sale un defecto nuevo**, en el TODO: un `open` fallido deja el puerto bloqueado en la tabla.
- **Sin cubrir**: la rama `denied` de `open_error_name`, que no se pudo provocar con estos
  dispositivos.
- **Cero archivos de producción tocados**: tres nuevos en `tools/debug`
  (`smoke_serial_live.py`, `serial_far_end.ps1`, `fixtures/serial-live-plugin/`).
- **OBS está instalado por Steam** (`steamapps\common\OBS Studio`), no en Program Files.

### 2026-08-14 — Sesión 101: tres de los cuatro smokes en vivo cerrados, y cinco cues del tour mentían

Montaje verificado antes de empezar: dll desplegado de las 21:19 contra el último C++ de las 18:51,
UI desplegada idéntica al fuente, OBS parado. Conducido por CDP contra el CEF vivo.

- **La entrada OSC caída pedía un bind exclusivo para reproducirse.** `QUdpSocket::bind` sin flags es
  `DefaultForPlatform`, que en Windows es `ShareAddress`: un ocupante normal deja que el segundo bind
  le robe el puerto. Con `SO_EXCLUSIVEADDRUSE` el fallo es real. Las tres capas coinciden — log
  (`OSC input port 9000 in use; OSC input disabled`), `GET /api/host_status`
  (`{"osc_input":{"active":false,"port":9000}}`) y el aviso en Settings → Control con el puerto y
  color `--broken`. **Negativo hecho**: con el puerto libre, `active:true` y el aviso desaparece.
- **La comprobación del filtro no se ejercitaba con un source inexistente**: falla antes, en el
  source, y el toast que sale es el del source. Con un source real (`Fuente NDI 2`) sale el suyo:
  `OBS filter not found: "Filtro Fantasma" on "Fuente NDI 2"`, que nombra las dos cosas.
- **El contraste cue/plugin se ve en la línea del Log, no en una marca de fila**: la de una cue es
  `Error 3 filtro inexistente — …` y la de un plugin sale sin cue delante, con **0 de 5 filas**
  marcadas. Para provocarlo hubo que escribir un plugin mínimo con capacidad `obs` (no había ninguno
  instalado), retirado al terminar.
- **Una doble línea en el Log no era un defecto**: al habilitar el plugin salían dos entradas
  idénticas. Era el panel de LAN, abierto en Chrome, ejecutando el mismo plugin; el error del host
  llega a los dos paneles por SSE. Con sólo el dock: 1 activación, 1 llamada, 1 línea.
- **Copy en LAN se pudo afirmar de verdad** porque este Chrome tiene cabeza: el portapapeles de
  Windows pasó del centinela a la URL, por la rama `execCommand` (`isSecureContext:false`,
  `navigator.clipboard.writeText` undefined). El fallo pinta `Could not copy…` y **no** se autolimpia.
- **La comprobación de la IP de LAN no probaba nada al principio**: Tailscale corría pero sin
  conectar (IP link-local `169.254.83.107`), así que el código de ordenación no tenía que elegir.
  Conectado (`100.64.0.7`), la LAN sale primera en el log y en el panel.
- **Rechazo real del bridge desde la IP de LAN**: 403 `local only` en `set_network_port`,
  `set_osc_input_port` y `save_show`, mientras `add_bus` pasa con 200 — se restringe la máquina y los
  archivos, no la edición de la obra.
- **Cinco cues del tour no hacían lo que prometía su nombre.** La 2 pedía fades de 2 s y 1 s sobre un
  archivo de 1 s (medido: `loop.wav` son 1000 ms exactos, `beep.wav` 400). La 3 tenía `loop_end_ms`
  2000 y `media_out_ms` 3000 **fuera** del archivo. La 7 y la 8 decían "el grupo acaba cuando el
  primer/último hijo acaba", y esos modos arrancan **sólo el primer hijo** (`engine.cpp:346-353`): lo
  que los distingue es dónde queda el playhead — medido, la 7 lo deja en el hijo 7.2 y la 8 lo saca a
  la cue 9. La 9 prometía "GO again to stop" con `retrigger: restart`, y ninguna de las tres políticas
  existentes (`restart`, `new_instance`, `ignore`) puede parar.
- **La cue 17 no era un defecto propio, y la prueba que lo decidió fue comparar contra la 16**: tras
  devamp la cue 3 seguía viva **241 ms**, tras stop **0 ms**. El motor distingue los dos casos; la
  cola era inaudible porque los puntos de la 3 caían fuera del medio.
- **Arreglo**: `examples/shows/media/bed.wav` nuevo (4 s, ocho notas de 500 ms — con un tono plano no
  se puede oír si el centro se repite), cues 2 y 3 apuntando a él con los puntos dentro del medio, y
  nombres de 7, 8 y 9 reescritos para describir lo que hacen. Tras regenerar: la cola del devamp pasa
  de 241 a **3914 ms**, los tres loops se completan, y el usuario confirmó por oído la 2 y la 3.
- **Tres sospechas mías se cayeron al medirlas**, y las tres venían de leer en vez de medir: que
  `<\div>` en `triggers.js:119` rompía el aviso (el DOM sale correcto), que el snapshot no emitía los
  fades de la cue 2 (los emite; mi lectura pedía campos concretos), y que la cue 15 no tenía duración
  de fade (la tiene, se serializa como `duration_ms` y llega como 3000).
- **Suites tras el cambio**: core **962/259**, host **2507/518**, UI **295/295**, `walk_tour.py`
  **6/6**. Todas iguales a sus baselines.
- **Sin hacer**: el smoke de `serial` (bloque c), que sigue en el TODO.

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
  (`docs/archive/poc-resultados.md`); lo que se fue es el localizador que lo acompañaba.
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

