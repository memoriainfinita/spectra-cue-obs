# Shows de ejemplo en el repo — diseño

Fecha: 2026-08-12 (sesión 95)
Versión: v3, tras dos pasadas de huecos (12 la primera, 10 la segunda; tres de la segunda
eran afirmaciones falsas de la propia v2). Versiones previas en `.backups/`.

## Objetivo

Una carpeta en el repo con shows de prueba que permitan ejercitar las funcionalidades
del producto abriéndolos en OBS.

## Decisiones del usuario

| # | Decisión |
|---|----------|
| 1 | **Dos shows**: uno base con lo que tiene que funcionar solo, y otro con el resto |
| 2 | El show base es un **recorrido guiado**: cues en orden, nombres con instrucción, se prueba pulsando GO de arriba abajo |
| 3 | Ubicación **`examples/shows/`**, junto al plugin de referencia `shot-log`; solo repo, no se instala con el plugin |
| 4 | Arreglar los huecos de las dos pasadas de revisión, incluido generar los shows desde el producto |

## Hechos del código que condicionan el diseño

- `kShowFormatVersion = 3` (`core/include/spectra/show_io.h:12`).
- **Media relativo solo en las listas.** `save_show` relativiza `copy.lists`
  (`core/src/show_io.cpp:490`), `load_show` resuelve y relinka `result.show.lists`
  (`:517-519`) y `autosave_show` relativiza `copy.lists` (`:529`). **Ninguno recorre
  `button_sets[].layout[].cue`**, así que el media de una cue *owned* de Action Button se
  guarda con ruta absoluta y no se resuelve al cargar. Ver "Restricciones" y el TODO.
- Media versionado hoy: `host/data/audio/beep.wav` (35 KB), `.../loop.wav` (88 KB),
  `host/data/image/still.png` (4,5 KB), `host/data/video/clip.mp4` (228 KB). Total 356 KB.
- Tipos registrados (`host/src/plugin_main.cpp:199-216`): `audio`, `video`, `image`,
  `control`, `obs`, `osc`, `midi`, `http`. Más `group`, reservado (`cue.h:60`).
- `GroupMode`: `none`, `timeline`, `start_first_enter`, `start_first_exit`, `playlist`
  (`cue.h:35`). `NextAction`: `do_nothing`, `trigger_after_postwait`,
  `trigger_after_end` (`cue.h:21`). `RetriggerPolicy`: `restart`, `new_instance`,
  `ignore` (`cue.h:28`).
- Automatización: **los únicos targets vivos son `volume` y `pan`**
  (`host/src/audio_params.cpp:101-107`).
- Claves de audio/vídeo: `media_in_ms`, `media_out_ms` (`audio_params.cpp:49`),
  `loop_start_ms`, `loop_end_ms`, `loop_count` (`:50-52`), `rate`, `sends`, `volume`.
- Params de vídeo: `x`, `y`, `scale`, `rotation`, `opacity`, `anchor`, `fill`
  (`host/src/video_cue.cpp:186-195`). Warp: `corners`, 4 puntos
  (`host/src/geometry_params.cpp:58`).
- Params de `control`: `target_cue`, `action`, `fade_time`, `param`, `to`, `curve`
  (`host/src/control_cue.cpp:10-22`). **Referencia ids de cue, no números**:
  `revalidate_cue` hace `show_.find_cue(c->target)` (`core/src/engine.cpp:1042`).
- **`validate` de las cues de integración no comprueba que el otro lado exista**:
  `osc` exige destino no vacío y dirección que empiece por `/` (`osc_cue.cpp:56-61`);
  `midi`, destino no vacío (`midi_cue.cpp:62-64`); `http`, destino y método conocido
  (`http_cue.cpp:68-73`); `obs`, que las claves de su acción sean strings no vacíos
  (`obs_cue.cpp:105-111`), **sin mirar si la escena o la fuente existen**. En una máquina
  limpia estas cues son **válidas e inertes**, no rotas.
- **`choke_group` es un entero suelto**, 0 = ninguno; las opciones se derivan de los
  valores en uso (`host/data/ui/choke_groups.mjs`). No hay nada a lo que "referenciar".
- El formato vigente escribe **`button_sets`** más `active_set_id` (`show_io.cpp:411-419`);
  `button_rows`/`button_cols`/`button_layout` es el dialecto anterior, que
  `test-show.spectra` todavía usa y la migración acepta.
- **La cue *owned* de un Action Button cuenta para la numeración**: `Show::for_each_cue`
  recorre listas **y** `button_sets` (`core/src/show.cpp:54-61`), y de ahí sale
  `next_auto_number` (`host/src/bridge_commands.cpp:62`).
- `triggers` y `feedback` son campos del show y se serializan (`show.h:164-165`,
  `show_io.cpp:397-400`).
- Un bus solo hace algo con `routing`: `apply_routing` lee `tracks` y `monitoring`
  (`host/src/bus_manager.cpp:50-55`). **Crear buses crea fuentes en OBS**: el log de cierre
  de OBS de s95 lista `Spectra Bus: Main` y `Spectra Bus: FX`.
- El autosave lo dispara un `QTimer` mientras hay obra abierta
  (`host/src/plugin_main.cpp:421-426`) y escribe `<show>.autosave` **junto al show**
  (`show_io.cpp:524-526`). `save_show` **borra** el autosave al guardar (`:494`).
- Precedente de test de fixture: `host/tests/test_bundled_show.cpp`, con
  `SPECTRA_HOST_DATA_DIR` inyectado desde CMake (`host/CMakeLists.txt:118`).

## Estructura

```
examples/shows/
  README.md
  01-tour.spectra
  02-integrations.spectra
  media/  beep.wav  loop.wav  clip.mp4  still.png
```

`media/` es una **copia commiteada** de los cuatro archivos de `host/data/` (356 KB), no
un symlink: git en Windows no los reproduce de forma fiable. Rutas en los shows:
`media/loop.wav` y equivalentes.

## Cómo se autoran los shows

**No se escriben a mano.** Un generador construye los dos `Show` con las structs tipadas
del core y llama a `save_show()`; su salida es lo que se commitea.

Razón, con precedente del mismo día: escribiendo un fixture a mano puse
`group_mode: "all_together"`, que no existe; el parser lo degradó a `none` en silencio y
la cue de grupo acabó marcada `unknown cue-type: group`. Con structs tipadas ese valor no
compila. Un round-trip de cargar-y-guardar **no** sirve como salvaguarda: normaliza el
archivo sin avisar de que el valor se degradó.

- Ubicación: `host/tools/make_example_shows.cpp`, target propio, enlazando **solo
  `spectra-core`** (`save_show` es del core; no necesita OBS ni Qt).
- **Orden obligatorio**: `examples/shows/media/` tiene que existir con sus cuatro archivos
  **antes** de generar, y los targets deben apuntar a esas copias. `relativize_media` solo
  reescribe si la ruta relativa **no empieza por `.`** (`show_io.cpp:215`), así que apuntar
  a `host/data/...` no daría `../../host/data/...`: dejaría la **ruta absoluta de la
  máquina que generó**, en silencio y sin error.
- **Ids literales, nunca `new_id()`**: `Cue::make` acuña ids aleatorios, así que regenerar
  produciría un archivo distinto cada vez, con diffs enormes y con los targets de las cues
  `control` apuntando a ids nuevos. Todos los ids del generador son cadenas escritas a
  mano, y regenerar sin cambiar contenido debe dar un archivo **byte a byte idéntico**.
- **El generador valida lo que las structs no pueden**: los enums los cubre el compilador,
  pero los nombres de archivo son strings. Antes de guardar, comprueba que cada `target`
  de media existe en disco y **falla ruidosamente** si no.
- Se ejecuta a mano cuando cambie el formato o el contenido, y se commitea la salida.
- Desaparecen por construcción: el dialecto vigente (`button_sets`), los ids coherentes de
  las cues `control`, y la numeración que cuenta la cue *owned* del botón.

## Restricciones que impone el producto

- **El botón *owned* del tour usa una cue `control`, sin media.** Una cue *owned* con
  audio o vídeo guardaría ruta absoluta y no resolvería en otra máquina, porque los bucles
  de media no recorren `button_sets`. El otro botón del set va por `cue_ref`, que
  referencia una cue de la lista y no tiene el problema.

## `01-tour.spectra` — lo que funciona sin nada externo

Cues numeradas en orden de recorrido; el nombre de cada una dice qué hacer y qué esperar.

| Área | Qué se ejercita |
|------|-----------------|
| Reproducción | audio suelto; vídeo con `scale`, `x`/`y`, `rotation`, `opacity`, `anchor`, `fill`; imagen con `duration_override` |
| Timing | `pre_wait`, `post_wait`, `duration_override`, `trigger_after_postwait`, `trigger_after_end` |
| Fades | `fade_in` y `fade_out` por cue, con las cuatro curvas |
| Loop | `loop_start_ms`/`loop_end_ms`, `loop_count` finito y devamp; `media_in_ms`/`media_out_ms`; `rate` |
| Automatización | lanes `volume` y `pan`, los dos únicos vivos |
| Warp | cue de vídeo con `corners` de 4 esquinas |
| Grupos | `timeline`, `start_first_enter`, `start_first_exit`, `playlist`; `playlist_repeat` y `playlist_shuffle` |
| Cues `control` | `fade`, `start`, `stop`, `pause`, `resume`, `devamp` sobre otra cue, por id |
| Retrigger | `restart`, `new_instance`, `ignore` |
| Otros por cue | `choke_group` (dos cues en el grupo 1, para que cortarse se oiga), `color`, una cue con `armed: false` |
| Buses | Main, FX y Monitor; **el Monitor lleva `routing`** o sería decorativo. Sends a varios buses con su `level` por envío |
| Action Buttons | un `button_set` con un botón *owned* de tipo `control` y otro por `cue_ref`, con teclas |
| Listas | más de una cue list |

"Crosspoint" no se usa como término: lo editable es el **`level` de cada send**, y esa
palabra no aparece en la UI.

## `02-integrations.spectra` — lo que exige algo al otro lado

Cues `osc` (destino `127.0.0.1:9000`), `http` (`http://127.0.0.1:8080`), `midi`
(destino "loopMIDI Port"), `obs` (escena y fuente por nombre), más `triggers` y
`feedback`.

Separado del tour **no porque salgan rotas —no salen—, sino porque sin receptor son
indistinguibles del silencio**: disparan, no pasa nada, y no hay forma de saber si falló
el producto o falta el entorno. El tour tiene que poder juzgarse solo mirando y oyendo.

El README indica, por bloque, qué levantar y qué se ve si no está.

## Tests

En `host/tests/`, siguiendo `test_bundled_show.cpp` y con un `SPECTRA_EXAMPLE_SHOWS_DIR`
inyectado desde CMake igual que `SPECTRA_HOST_DATA_DIR`.

Sobre `01-tour`:
1. Parsea y `format_version` es el vigente.
2. **Las condiciones que harían rota una cue no se dan**, hasta donde un test sin OBS
   alcanza: para `audio`/`video`/`image`, que el `target` resuelto existe en disco (lo que
   ya hace `test_bundled_show.cpp:36`); para `control`, que `find_cue(target)` encuentra su
   objetivo dentro del show. No calcula `broken`: eso exige el registro de cue-types, que
   se construye con el backend de OBS.
3. Que cada `sends[].bus` existe en `show.buses`.

Sobre `02-integrations`:
4. Parsea, y **cada cue de integración nombra un destino que existe** en la colección
   correspondiente del show. Comprobable sin red.

Cobertura de tipos:
5. Una lista de tipos esperados, afirmando que todos aparecen en alguno de los dos shows.
   **Es un recordatorio, no una prueba**: el registro se construye en `plugin_main.cpp` con
   el backend de OBS, y un test que no enlaza OBS no puede consultarlo, así que la lista va
   a mano con un comentario apuntando a `plugin_main.cpp:199-216`. Si alguien añade un tipo
   y no toca ninguno de los dos sitios, esto no lo caza. El límite se documenta en el
   propio test en vez de aparentar más.

## README de la carpeta

Entregable con contenido definido:

1. Qué es cada uno de los dos shows y cuál abrir primero.
2. Cómo abrirlos: botón **Open** del panel, ruta `examples/shows/`.
3. Para `02-integrations`, por bloque: qué levantar (receptor OSC en 9000, receptor HTTP
   en 8080, puerto virtual loopMIDI, escena y fuente con esos nombres) y qué se ve si no
   está — la cue dispara y no pasa nada, sin error.
4. Tres advertencias: abrir un show deja `<show>.autosave` junto a él y la siguiente
   apertura puede preguntar "A newer autosave of this show exists" (contestar **No** deja
   el fixture como está en git, y **Save** borra el autosave); **pulsar Save reescribe el
   archivo trackeado**; y **abrir el tour crea fuentes de bus en la colección de escenas
   de OBS** (`Spectra Bus: Main`, `Spectra Bus: FX`, …).

## Higiene del repo

- `.gitignore`: `examples/shows/*.autosave`.

## Fuera de alcance

- La capacidad `serial` y el sistema de plugins: no se expresan en un archivo de show, y
  los plugins ya tienen su ejemplo en `examples/shot-log`.
- Instalar estos shows con el plugin: la carpeta es solo del repo (decisión 3).
- **Arreglar** que el media de las cues *owned* no se relativice: es un bug del producto
  descubierto al escribir este spec, y va a TODO. Aquí solo se esquiva.
