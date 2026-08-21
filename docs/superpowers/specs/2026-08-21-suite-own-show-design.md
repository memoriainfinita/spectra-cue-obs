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
| `material()` | igual |
| `during(panel)` | igual, solo transporte |
| `duration()`, `criteria`, `bounds`, `buses` | igual |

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
- La resolución por nombre e insensible a mayúsculas de `bus_paths()` y de `routing.build()`
  (`scenarios/routing.py:72-82`): existía porque `add_bus` acuñaba su propio id. Los ids del show
  son los que piden los escenarios.

`colliding_paths()` **se queda**. Los nombres los elegimos nosotros y no deberían chocar, pero es la
guarda que convierte un choque en "no medido" en vez de en un número falso.

## Lo que declara el show

Buses: `main` (nombre `Main`) y `fx` (nombre `FX`). Las derivaciones quedan `Spectra Bus: Main` y
`Spectra Bus: FX`, que no colisionan bajo `normcase`. Los envíos nombran el bus por id.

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

Los recuentos son argumentos de constructor —`MixScenario(members=3)`, `LoadScenario(cues=8)`,
`LoopScenario(loops=5)`—, así que el show se genera **desde las mismas instancias** que corre la
tanda: `main()` pasa el resultado de `select(args.only)` a `write_show` y a `run_batch`. Efecto
lateral: con `--only loop` el show trae solo esa cue.

## La guarda contra el show mal generado

El parser ignora en silencio las claves que no reconoce (lección de s119). Sin guarda, escribir
`loop_end` en vez de `loop_end_ms` deja el criterio en verde sobre una cue que no hace lo que dice.

Tras `open_show`, el corredor lee el show cargado y llama a `verify_show`. Un escenario con
discrepancias sale **"no medido" con mensaje**, por el mismo camino que ya usa `colliding_paths`.
Discrepancias que cuentan: cue declarada que no está, `target` distinto, param declarado cuyo valor
cargado no coincide.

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

De `verify_show`: que detecta una cue que falta, un param cambiado y una clave ignorada.

Implementación con TDD: el test antes que el generador.

## Validación en vivo

Una tanda entera y `--compare` contra el informe de s123. Si esa carpeta de `%TEMP%` ya no está, la
comparación se hace contra los umbrales: cada `Bound` lleva el número de s123 escrito en su `origin`.

Criterio de aceptación: **los 19 criterios en verde con los mismos márgenes**. Un margen que se mueva
sin causa es señal de que el show declaró algo distinto de lo que construía el editor.

## Cambio en el informe

La cabecera gana la ruta del show generado, junto a `obs`, `dll` y `machine`. Es la evidencia de
contra qué se midió, y ahora cambia por tanda.
