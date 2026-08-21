# Show propio de la suite de audio — diseño

Fecha: 2026-08-21 (sesión 124). Estado: aprobado sección a sección en conversación, sin implementar.

Continúa `2026-08-20-audio-suite-design.md`, que diseñó la suite. Aquí se cambia **quién declara las
cues y los buses** con los que la suite mide.

## Qué problema resuelve

Hoy cada escenario construye sus cues con `add_cue` + `edit_cues` sobre `01-tour.spectra` y el
corredor aparta el autosave del show de ejemplo (`run_suite.py`, `aside_autosave()`). Tres
consecuencias, las tres medidas o vistas en s123:

- **Se mide de paso el editor.** Un defecto en `add_cue`/`edit_cues` no sale como criterio en rojo:
  sale como criterio **"no medido"**, que es la lectura que menos dice.
- **Los buses no están declarados en ninguna parte.** `ensure_buses` los crea por nombre contra lo
  que el show traiga. Pedir `fx` sobre un show que trae `FX` duplicó el bus, y por la insensibilidad
  a mayúsculas de Windows los dos taps abrieron el mismo archivo.
- **El arnés deja un autosave por tanda.** Siete apartados y sin trackear al empezar la sesión 124,
  tres de s121 y cuatro de s123.

## Decisión

La suite abre un **show propio**, generado por el banco en la carpeta de artefactos de la tanda
(`%TEMP%`), con los buses y todas las cues ya declarados. Ningún escenario crea, edita ni borra
cues.

No se commitea: los `target` son rutas absolutas a `poc/tools/` —ignorado por git— y a
`host/data/video/clip.mp4`.

Se hace ahora y no antes porque los umbrales ya existen: la undécima tanda de s123 dejó los 19
criterios con número, y son ellos los que validan que el show nuevo reproduce lo mismo.

## El editor sale del camino entero

Siete de los ocho escenarios sustituyen `build()` por declaración directa. El octavo no era
sustitución trivial: `video_sync.during()` **edita la cue a mitad del tramo** para dar la segunda
pasada con el pan invertido (`scenarios/video_sync.py:159`).

Decisión del usuario en esta sesión: sacarlo del todo. `video` declara **dos cues** —pan −0,8 y pan
+0,8— y `during()` para la primera, espera el hueco y dispara la segunda. Los tiempos son los de hoy
menos la ida y vuelta del `edit_cues`, así que el tramo conserva su forma —dos pasadas separadas por
silencio— y `split_passes` y el criterio no se tocan.

Alternativa descartada: dejar ese `edit_cues` porque ya funciona. Coste concreto de dejarlo: el
criterio del pan de vídeo seguiría cayendo a "no medido" ante un defecto del editor, que es lo que
este trabajo viene a quitar.

## Dónde vive la declaración

**Cada escenario declara las suyas.** `Scenario` gana `cues()`, que devuelve las cues, y `fires()`,
que devuelve el id a disparar. Un módulo nuevo ensambla el show recorriendo `ORDER`.

Razón, y es la que decide el diseño: los params contra los que se juzga un criterio siguen viviendo
en el mismo archivo que el criterio. En `scenarios/loop.py`, `LOOP_START_MS`/`loop_count` están a
doce líneas de la cota que los juzga.

No es un patrón nuevo: `envelopes`, `routing` y `video_sync` ya separan `cue_params()` del envío, y
el de `scenarios/envelopes.py:125` lo justifica con "so a test can hold the declaration against it".
`cues()` es ese método llevado hasta la cue entera.

Alternativas descartadas:

- **Un módulo central que declare el show entero**, con los escenarios referenciando ids por cadena.
  Un cambio de `LOOP_END_MS` obligaría a tocar dos archivos sin que nada avise si te dejas uno.
- **Show fijo commiteado** con rutas relativas. Las rutas del material son absolutas y a `poc/`, que
  está ignorado.

## Contrato de `Scenario`

| Hoy | Después |
|-----|---------|
| `build(panel)` crea cues y devuelve el id a disparar | `cues()` devuelve las cues declaradas |
| — | `fires()` devuelve el id a disparar, o `None` |
| `teardown(panel)` borra las cues | desaparece |
| `material()` | desaparece |
| `during(panel)` | igual, solo transporte |
| `duration()`, `criteria`, `bounds`, `buses` | igual |

`material()` se retira porque **no lo llama nadie**: comprobado en esta sesión sobre `tools/` entero,
no aparece fuera de las propias definiciones de los ocho escenarios. El spec de s122 lo describía
como "qué archivos necesita, generados por `make_material`", y ese paso nunca se cableó. Con `cues()`
declarando los `target`, su papel lo cubre la prueba de que todo `target` existe en disco.

`build()` y `teardown()` se retiran de la clase base y de los ocho escenarios. `run_batch` deja de
llamarlos. El `SETTLE_S` del bloque `finally` **se queda**: es lo que da tiempo a que la línea de
holgura aterrice dentro de la ventana del escenario, medido en s123.

## Piezas nuevas

- **`tools/audio_bench/suite_show.py`**: `build_show(scenarios)` devuelve el dict del show;
  `write_show(scenarios, path)` lo escribe. Formato leído de `examples/shows/01-tour.spectra`:
  `format_version: 3`, `buses`, `lists`, cues con `children`, `group_mode`, `params`, `pre_wait_ms`.
- **`verify_show(declared, loaded)`**: devuelve las discrepancias entre lo declarado y lo que el
  host cargó.
- **`tools/audio_bench/test_suite_show.py`**: las pruebas de ambos.

## Qué muere en `run_suite.py`

- `ensure_buses()` — los buses los trae el show.
- `aside_autosave()` — no hay show de ejemplo que proteger. Aquí muere la causa de los autosaves.
- La constante `SHOW` — pasa a ser el archivo generado en la carpeta de artefactos de la tanda,
  junto a la derivación y el informe.
- La resolución por snapshot de `routing.build()` (`scenarios/routing.py:72-82`): existía porque
  `add_bus` acuñaba su propio id. Los ids del show son los que piden los escenarios, y `FX_BUS` pasa
  de nombre (`"FX"`) a id (`"fx"`).

`bus_paths()` **sí se queda entera**, indexado por nombre incluido. `test_run_suite.py:78-84`
documenta ese indexado con un caso propio —un bus alcanzable por su nombre además de por su id— y
retirarlo sería borrar una prueba a cambio de nada.

`colliding_paths()` **se queda**. Los nombres los elegimos nosotros y no deberían chocar, pero es la
guarda que convierte un choque en "no medido" en vez de en un número falso.

`open_session(derive_base, needed_buses)` pierde `needed_buses` y gana la ruta del show.

## Un show por tanda, no uno por sesión

Una tanda abre OBS **dos veces**: `buffer` corre en proceso propio y el resto comparten sesión
(`run_suite.main`). El show se genera **una vez**, al empezar la tanda, y las dos sesiones abren el
mismo archivo.

Consecuencia buscada: la sesión de `buffer` abre el show completo, que es lo que tiene que medir —lo
que cuestan abrir el show y construir los buses—. Generar un show recortado por sesión le haría
medir el coste de abrir un show vacío, que no es el coste real de ninguna tanda.

Se escribe en `main()`, en la carpeta de artefactos de la tanda, **después** de la comprobación del
dll y antes de la primera sesión: una tanda que va a abortar por binario viejo no deja un show
huérfano. Con extensión `.spectra`, como los demás.

## Lo que declara el show

Buses: **tres**, `main` (nombre `Main`), `fx` (nombre `FX`) y `monitor` (nombre `Monitor`, con
`routing.monitoring: "monitor_only"` y `tracks: 2`). Las derivaciones quedan `Spectra Bus: Main`,
`Spectra Bus: FX` y `Spectra Bus: Monitor`, que no colisionan bajo `normcase`. Los envíos nombran el
bus por id.

**El bus de monitorización no lo lee ningún criterio, y se declara a propósito.** Es lo que el
escenario `buffer` mide: s121 midió 21 ms de búfer global en `Spectra Bus: Monitor` y 128 ms en
`Spectra Bus: FX`, y el TODO abierto de los ~150 ms es sobre esos dos. Un show que declarase solo
los buses cuyas derivaciones se leen dejaría el criterio C5 midiendo dos tercios de lo que mide hoy,
sin ponerse rojo —su cota es 250 por arriba— y sin que nada lo dijera. Es el bus que hoy trae
`01-tour.spectra` como `tour-bus-monitor`, así que la medida sigue siendo comparable con s121 y s123.

Por eso el conjunto de buses del show es una **lista explícita** en `suite_show.py`, no
`buses_needed()`. Un test comprueba que esa lista cubre todo lo que `buses_needed()` pide: la lista
puede traer de más, nunca de menos.

**El `routing` del bus es otro blob opaco, y declararlo mal vaciaría este arreglo en silencio.**
`bus_from_json` lo guarda verbatim (`core/src/show_io.cpp:86`) y quien lo interpreta es
`BusManager::apply_routing` (`host/src/bus_manager.cpp:50-58`), que lee `tracks` —máscara, por
defecto `0x3F`— y `monitoring` —cadena, valores válidos `none`, `monitor_only` y
`monitor_and_output`, `mon_parse` en `bus_manager.cpp:16-21`—, y ante cualquier otra cosa cae al
default del gestor. Un `monitoring` mal escrito daría un bus que no monitoriza, C5 perdería los
21 ms igual, y `verify_show` no podría verlo: es el mismo blob opaco que los params.

Por eso el show declara **las formas exactas que trae `01-tour.spectra`**: `routing: {}` en `main` y
en `fx`, y `{"monitoring": "monitor_only", "tracks": 2}` en `monitor`. Copiadas, no deducidas, que es
lo que mantiene C5 comparable con s121 y s123.

El id del bus principal es `main` y no es cosmético: `kMainBusId` vale `"main"`
(`core/include/spectra/show.h:15`) y es el destino al que `audio_params_from_cue` manda todo envío
sin bus (`host/src/audio_params.cpp:29-36`).

En `scenarios/routing.py`, `FX_BUS` pasa de `"FX"` —que era un **nombre**, y por eso hacía falta
resolverlo contra el snapshot— a `"fx"`, que es el id declarado.

Cues: 19 en una sola lista, dos de ellas grupos.

| Escenario | Cues | Notas |
|-----------|------|-------|
| `buffer` | ninguna | mide lo que cuestan abrir el show y construir los buses |
| `loop` | `suite-loop` | región marcada, `loop_count` 5 |
| `mix` | `suite-mix` + 3 hijos | grupo timeline, `pre_wait_ms` 0, regiones 2000/1500/1000 ms |
| `envelopes` | `suite-envelopes` | automatización de `volume` |
| `routing` | `suite-routing` | dos envíos, `main` a 1,0 y `fx` a 0,5 |
| `video` | `suite-video-left`, `suite-video-right` | pan −0,8 y +0,8 |
| `streaming` | `suite-streaming` | región de 35 s, 2 vueltas |
| `load` | `suite-load` + 8 hijos | grupo timeline, `volume` 1/8 por hijo |

**Campos que el show tiene que traer aunque parezcan de adorno:**

- `number` en cada cue. Sin él, `cue_from_json` las numera todas como `"0"`
  (`core/src/show_io.cpp:324`). El generador las numera secuencialmente; los hijos de un grupo, con
  el decimal que ya usa `01-tour` (`6.1`, `6.2`).
- `active_list_id` apuntando a la lista de la suite. La suite dispara por id explícito, pero un
  show cuya lista activa no existe deja el cabezal en ningún sitio.

**Diferencia conocida en `video`:** hoy la segunda pasada re-dispara la **misma** cue, ya caliente de
la primera; con dos cues, la segunda entra en frío. El criterio es una razón de RMS entre las dos
pasadas y no mide arranque, así que no debería moverse — pero es un cambio real y se mira en la
tanda de validación, no se da por bueno.

**Diferencia conocida en la sesión compartida:** las 19 cues coexisten desde que se abre el show, y
`snapshot_json` calcula la duración natural de **todas** las cues del show
(`host/src/bridge_snapshot.cpp:69-71`), lo que toca los doce archivos de material. Hoy las cues
aparecían de una en una. Se vigila en la tanda de validación por si mueve C5 o la holgura del primer
escenario.

Los recuentos son argumentos de constructor —`MixScenario(members=3)`, `LoadScenario(cues=8)`,
`LoopScenario(loops=5)`—, así que el show se genera **desde las mismas instancias** que corre la
tanda: `main()` pasa el resultado de `select(args.only)` a `write_show` y a `run_batch`. Efecto
lateral: con `--only loop` el show trae solo esa cue.

## La guarda contra el show mal generado

**Qué sí caza `verify_show`.** Tras `open_show`, el corredor lee el show cargado y lo compara con lo
declarado: cue declarada que no está, `target` distinto, param declarado cuyo valor cargado no
coincide, grupo cuyos hijos no están. Un escenario con discrepancias sale **"no medido" con
mensaje**, por el mismo camino que ya usa `colliding_paths`.

**Qué NO caza, y es distinto de lo que este documento afirmaba antes.** Una clave de param mal
escrita pasa la guarda. `show_io` guarda `params` **verbatim**, como blob opaco
(`core/src/show_io.cpp:345`), y el núcleo nunca los interpreta; quien los lee es
`audio_params_from_cue`, que aplica defaults en silencio clave por clave
(`host/src/audio_params.cpp:18-52`). Así que `loop_end` en vez de `loop_end_ms` se declara, se
guarda, se carga y se compara **igual a sí mismo**: la guarda no tiene contra qué contrastarlo.

Lo que sí caza una clave mal escrita es **el criterio que depende de ella, poniéndose rojo**. Un
`loop_end_ms` perdido rompe el periodo y las marcas; un `sends` perdido manda todo a `main` a unidad
y dispara el error de nivel de `fx`; un `volume` perdido en `load` satura la suma y dispara el pico
de bus. Los params cuya pérdida no mueve ningún criterio son los que ya valen su default —
`media_in_ms: 0`— y por definición no cambian nada.

Como red **antes** de pagar una tanda de 300 s, la lista blanca de claves es un test offline (ver
Pruebas), no trabajo del corredor.

**Cuándo corre.** Una vez por sesión de OBS, justo después de `open_show`, no una vez por escenario:
el show es el mismo durante toda la sesión. Las discrepancias se reparten al escenario que declaró
cada cue, que es lo que permite dejar en "no medido" solo a ese y medir el resto.

**Una migración que sí reescribe params al cargar.** `cue_from_json` mueve un `duration_ms` de una
cue de audio o vídeo a `params.media_out_ms` y borra el original
(`core/src/show_io.cpp:346-356`). El show de la suite **no declara `duration_ms`**: donde haga falta
un punto de salida, se declara `media_out_ms` directamente. Declarar `duration_ms` daría una
discrepancia real de `verify_show` que no sería un defecto.

`SNAP` (`tools/debug/probe_cue_clicks.py:50`) proyecta hoy solo `buses` y los ids vivos. La lectura
nueva **no toca ese módulo compartido**: el banco añade su propia expresión sobre `panel.ev()`, que
ya es pública, y se trae `s.show.lists`. Son 19 cues.

Comprobado que la comparación es posible: `snapshot_json` sirve `show_to_json(engine.show())` sin
relativizar —la relativización vive en el camino de guardado, `core/src/show_io.cpp:490`—, así que
los `target` que vuelven son las rutas absolutas declaradas.

## Rutas absolutas en `target`

Verificado en `core/src/show_io.cpp:233-237`: al cargar, una ruta relativa se absolutiza contra el
directorio del show y **una absoluta se deja tal cual**. El show generado en `%TEMP%` con material
en el repositorio carga sin más.

## Pruebas

Del generador, en `tools/audio_bench/test_suite_show.py`:

- Hay bus para cada bus que pide cada escenario, y dos nombres de bus no colisionan bajo `normcase`
- El id que devuelve `fires()` es una cue del show, o `None`
- Todo `target` existe en disco
- Los grupos traen sus hijos, con `group_mode: "timeline"` y `pre_wait_ms` explícito
- Ids únicos en todo el show
- **Anti-deriva**: los params declarados coinciden con las constantes contra las que juzgan los
  criterios — `loop_end_ms` es `LOOP_END_MS`, el envío a `fx` es el de `SENDS`

- **Lista blanca de claves**: toda clave de param que la suite declara es una de las que
  `host/src/audio_params.cpp` lee — `loop`, `play_count`, `rate`, `sends` (`bus`, `level`), `bus`,
  `volume`, `media_in_ms`, `media_out_ms`, `loop_start_ms`, `loop_end_ms`, `loop_count`,
  `automation`. Es la red que caza una clave mal escrita **antes** de pagar una tanda de 300 s, ya
  que `verify_show` no puede. La lista va escrita en el test con su referencia al archivo, no
  extraída del C++ por grep: un grep que se rompe con un cambio de formato del código deja el test
  pasando por accidente
- Ningún cue declara `duration_ms`
- **El `routing` de cada bus usa claves que el gestor lee**: `monitoring` con uno de los tres
  valores que acepta `mon_parse`, y `tracks` entero. Misma razón que la lista blanca de params, y el
  mismo motivo por el que `verify_show` no puede cubrirlo

De `verify_show`: que detecta una cue que falta, un `target` cambiado, un param con otro valor y un
grupo sin sus hijos.

**Los nueve `test_scenario_*.py` existentes entran en el alcance.** Dos afirman contra
`cue_params()`, que se pliega dentro de `cues()`: `test_scenario_envelopes.py:38` y
`test_scenario_routing.py:36`. El resto se revisa uno a uno al retirar `build`, `teardown` y
`material`.

Implementación con TDD: el test antes que el generador.

## Validación en vivo

Una tanda entera y `--compare` contra el informe de s123. Si esa carpeta de `%TEMP%` ya no está, la
comparación se hace contra los umbrales: cada `Bound` lleva el número de s123 escrito en su `origin`.

Criterio de aceptación: **los 19 criterios en verde con los mismos márgenes**. Un margen que se mueva
sin causa es señal de que el show declaró algo distinto de lo que construía el editor.

## Cambio en el informe

La cabecera gana la ruta del show generado, junto a `obs`, `dll` y `machine`. Es la evidencia de
contra qué se midió, y ahora cambia por tanda.

**Y precisamente por eso no entra en `_HEADER_KEYS`** (`tools/audio_bench/report.py:10`). Esa tupla
—hoy `obs`, `dll`, `machine`— es la que hace que `compare` avise de que dos tandas no son
comparables. La ruta del show lleva la marca de tiempo de la carpeta de artefactos, así que cambia
en **toda** tanda: meterla ahí haría saltar el aviso siempre, y un aviso que salta siempre es un
aviso que todo el mundo aprende a ignorar. El propio banco ya razona así en `dll_is_current`.

`render_text` nombra las claves de la cabecera una a una (`report.py:21-22`), así que `report.py` y
`test_report.py` entran en el alcance del cambio.

Los informes anteriores no traen la clave `show`. `compare` lee la cabecera con `.get`
(`report.py:51`), así que el informe de s123 sigue comparándose sin tocarlo.
