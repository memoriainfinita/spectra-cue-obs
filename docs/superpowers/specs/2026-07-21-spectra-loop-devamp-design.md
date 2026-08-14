# Loop points + devamp

Diferido nº2 del editor de clip de audio (sesión 53). Cuarto slice del grupo A+B, orden 7→5→1→2.

## Objetivo

Una región de loop propia dentro del clip (loop start / loop end), y un verbo para salir del
bucle en directo y dejar sonar la cola que hay detrás.

## Estructura: dos partes ordenadas, una sola entrega

El slice lleva dentro dos cambios de naturaleza distinta. Se ejecutan en orden y con la suite
verde entre ambos, pero se compilan y despliegan juntos (decisión del usuario: un solo ciclo).

| Parte | Qué | Por qué va primero |
|-------|-----|--------------------|
| **A** | Mover el out-point de `duration_override` a `media_out_ms` | Sin features nuevas. Desbloquea B: mientras el out sea el override, el reloj del engine mata el vamp |
| **B** | Loop points + devamp | Se construye sobre el modelo ya saneado: dos params, sondeo, verbo, handles, botón |

La parte A no es alcance añadido por gusto: es la causa raíz del choque descrito abajo. El out es
un concepto de media, como el in, y quedó guardado como override de duración por atajo en la
sesión 25. El loop solo lo destapa.

Al hacer smoke, mirar las dos cosas por separado: primero que el out siga comportándose igual en
shows existentes (parte A), después el bucle y la cola (parte B).

## Precedente en QLab

Verificado en la documentación oficial durante el brainstorming:

- **Slices**: la onda se divide en tramos con marcadores; cada tramo tiene su cuenta de
  repeticiones. Cuenta infinita = *vamp*.
- **Devamp cue**: salir del bucle es un verbo propio que apunta a la cue que vampea. Stop
  sigue significando stop.
- La salida es precisa al final del loop: no salta en el instante del disparo, espera a que el
  tramo termine y continúa al siguiente en vez de volver atrás.

Decisión: se copia el modelo del verbo aparte (no atar el release al stop). No se copian los
slices de N tramos; una región + cola cubre el caso y equivale a un archivo de dos slices.

Fuentes: `qlab.app/docs/v5/other-cues/devamp-cues/`, `qlab.app/docs/v4/control/devamp-cues/`,
`qlab.app/cookbook/devamps-demystified/`.

## Estado del código verificado en esta sesión

- El loop actual (sesión 45) lo dirige el host desde `media_ended`: `media_restart` +
  `apply_in_point()` entre vueltas (`host/include/spectra_host/media_playback.h:106-115`). La
  vuelta se cierra en el final natural del archivo.
- El out-point no vive en el host: es derivado a `duration_ms`. Con `play_count == 0`,
  `effective_media_duration` devuelve `nullopt` (`media_playback.cpp:10`) → duración indefinida →
  **el out-point no se aplica hoy en una cue en loop**.
- `MediaPlayback` ya expone `media_time()` y `seek()`, y `update()` corre en el hilo del engine.
- `CueInstance::seek` es un virtual con default no-op (`core/include/spectra/cue_type.h:57`).
- `Engine::begin_control` despacha las acciones instantáneas (`core/src/engine.cpp:372-398`);
  `control_cue.cpp` es metadata-only, el enum de acciones está en `control_cue.cpp:12-13`.
- `bridge_commands.cpp:113-134` contiene `seek_cue` / `pause_cue` / `resume_cue`.

### Costura del loop: ya medida, no hace falta spike

El spec de la sesión 45
(`docs/superpowers/specs/2026-07-15-spectra-loop-counted-in-point-design.md:29-30`) mide la
costura del restart+seek en **~40-50 ms, media ~44 ms**, y la registra como **inapreciable al
oído** (juicio del usuario en el smoke del spike); la vía gapless de doble fuente se descartó por
innecesaria. Ese mismo spec anticipa este slice por su nombre (línea 180: "loop start/release
independientes del in-point: territorio del futuro editor de clip de audio").

El caso de aquí es más barato que el medido: volver desde un loop end a mitad de archivo no
necesita `media_restart`, solo el pausa-seek-resume que ya usa el scrubbing del timeline
(sesión 43). Se añade el sondeo de `media_time()` en el tick del engine, que puede pasarse del
punto hasta ~5 ms — mismo orden de magnitud que los 44 ms ya aceptados.

## Parte A — colisión con `duration_override` (hueco crítico del gap-check)

`Engine::duration_of_cue` aplica el override antes de preguntar al cue-type
(`core/src/engine.cpp:542`), y el handle de out del inspector escribe precisamente ese override
(`duration_ms`, sesión 25). Consecuencia: una cue con `Loop` on **y** out definido tiene duración
finita, y el engine la termina al llegar a ella. El vamp moriría en el out en vez de repetir.

Vías consideradas:

| Vía | Problema |
|-----|----------|
| Que `duration_of_cue` ignore el override cuando la cue vampea | El core tendría que conocer el concepto de vamp; radio de impacto amplio sobre todas las cues |
| Que el cue-type devuelva `nullopt` | No sirve: el override cortocircuita antes (`engine.cpp:542`) |
| Que el out se guarde en un param propio **solo con `Loop` on** | Apagar `Loop` evapora el out: `media_out_ms` se ignora y `duration_ms` no está puesto. Obligaría a migrar el valor en cada toggle |
| **Sacar el out de `duration_override` siempre** | Migración de una pasada (ver abajo) |

**Decisión: la cuarta.** El out-point pasa a ser `media_out_ms`, un param de media de pleno
derecho, simétrico con `media_in_ms`, con `Loop` on y con `Loop` off. `duration_ms` recupera su
significado literal — override manual de duración — y `duration_of` del cue-type deriva la
duración de `media_out − media_in` en vez de `fin de archivo − media_in`.

Consecuencias:

- `engine.cpp:542` no se toca. Como el out ya no escribe el override, no hay nada que
  cortocircuite: una cue en loop reporta `nullopt` y el vamp sobrevive solo.
- **Corrección al escribir el plan**: el override no solo cortocircuita la duración, además hace
  que el engine **programe una parada dura** (`engine.cpp:254-255`,
  `timeline_.schedule_in(*cue.duration_override, ...)`). Refuerza que el out debe salir de ahí: sin
  eso, ni siquiera un `duration_of` indefinido salvaría el vamp. Y obliga a matizar "el core no se
  toca": la migración de esquema vive en `show_io.cpp:236`, que es donde ya viven las de su clase.
  Lo que se evita es lo importante — el core sigue sin conocer el concepto de vamp.
- Un solo campo, sin lógica condicional en el handle ni migración por toggle.
- Se deshace un atajo: hoy el out lo hace cumplir el reloj de `elapsed` del engine, no el media.
  Derivado del param, pasa a ser una propiedad del clip, que es lo que es. La nota de la sesión 25
  ("out derivado → `duration_ms`") era ese atajo, y este slice es el momento natural de revertirlo.

**Migración** (precedentes: `bus`→`sends` sesión 41, grid única→`ButtonSet` sesión 51): al cargar,
cue de audio o vídeo con `duration_ms` puesto y sin `media_out_ms` → mover el valor a
`media_out_ms`.

**Asunción explícita de la migración**: en una cue de media, `duration_ms` es indistinguible entre
"esto es el out" y "esto es un cap de duración puesto a mano". La migración asume lo primero,
porque es lo que escribe el campo del inspector desde la sesión 25.

## Modelo

Tres params nuevos en audio y vídeo, en **ms absolutos del archivo**, igual que `media_in_ms`:

| Param | Parte | Significado |
|-------|-------|-------------|
| `loop_start_ms` | B | Punto de retorno del bucle |
| `loop_end_ms` | B | Punto donde el bucle vuelve atrás |
| `media_out_ms` | A | Out-point del clip. Sustituye a `duration_ms` como sede del out (ver sección anterior); con `Loop` on es además el fin de la cola |

- Ausentes = comportamiento de hoy. Sin migración, sin tocar shows existentes.
- Defaults efectivos cuando faltan: `loop_start = media_in`, `loop_end = media_out`,
  `media_out = fin del archivo`.
- Restricción `in ≤ loop start ≤ loop end ≤ out`, aplicada al arrastrar en la UI.
- Región efectiva solo con `Loop` activo (`play_count == 0`). Con `Play count` finito los handles
  se ocultan y los valores se ignoran.
- **Saneado de valores inválidos** (`loop_end ≤ loop_start`, o cualquiera fuera de `[in, out]` o
  más allá del fin del archivo): se recortan al rango válido en el host al arrancar. No marcan la
  cue como broken — el precedente `startable_` (`audio_cue.cpp:27`) existe para evitar un
  restart-storm, riesgo que aquí no se da porque un salto a un punto sano nunca reentra en EOF.

`MediaSettings` (`host/include/spectra_host/obs_backend.h:23-30`) gana los tres campos; hoy solo
lleva `start_ms`, así que `MediaPlayback` no tiene forma de conocer ni el loop ni el out.

## Reproducción

Tercera ruta añadida a la tabla de la sesión 45 (`...loop-counted-in-point-design.md:39-44`):

| Caso | Mecanismo |
|------|-----------|
| Región efectiva (`Loop` on y `loop_end <` fin del archivo) | `looping=false`; `update()` sondea `media_time()` y salta a loop start al pasarlo |
| Resto | Rutas actuales sin cambio, incluido el loop nativo gapless |

**Región efectiva se define contra el fin del archivo, no contra el out.** Como `loop_end` cae por
defecto en `media_out`, poner un out antes del fin del archivo en una cue en loop ya basta para que
el bucle vuelva ahí, sin tocar los handles de loop. Es lo que cualquiera espera al ver el handle, y
hoy no ocurre: el loop vuelve en el fin del archivo ignorando el out.

- El salto va en **coordenadas de archivo**. `MediaPlayback::seek()` toma tiempo de reproducción y
  le suma el in-point, así que el salto no puede usar `seek()` tal cual.
- El sondeo va **después** de la guarda de `paused_` en `update()`, para que pausar congele el vamp.

### Progreso por pasada

`pass_ms_` es la ventana de una pasada, usada para el progreso fraccionario de un loop infinito
(`audio_cue.cpp:86-89`, `video_cue.cpp:105-111`), y hoy vale la ventana entera del archivo. Con
región deja de ser cierto y hay que recalcularlo:

- Primera pasada: `loop_end − media_in` (entra por el in-point).
- Pasadas siguientes: `loop_end − loop_start`.
- Tras el devamp: `media_out − loop_start`, la cola.

`played` se sigue calculando como `media_time − media_in` (`audio_cue.cpp:76`), que es tiempo de
archivo y no necesita cambio.

## Devamp

- `virtual void devamp() {}` en `CueInstance`, mismo patrón que `seek` (default no-op).
- Audio y vídeo lo implementan bajando a `MediaPlayback`: baja la bandera de vamp. Sin salto al
  llegar a loop end, la reproducción continúa sola hacia la cola.
- `Engine::devamp(cue_id)` localiza la instancia viva, espejando `pause(id)` / `resume(id)`.
- Dos vías de disparo:
  1. Acción `devamp` en la cue `control` (programada, encadenable con auto-follow). Una línea en
     `begin_control` junto a `stop`/`pause`/`resume`, más el valor en el enum del descriptor.
  2. Comando de bridge `devamp_cue` para el botón de Active Cues (manual, en directo).
- Sin hotkey global de OBS (decisión del usuario).
- **Devamp antes de la primera vuelta** (el playhead aún no ha llegado a loop end): la cue nunca
  loopea y suena de principio a fin hasta el out. Es la consecuencia natural de bajar la bandera,
  no un caso especial.
- Devamp sobre una cue que no vampea: no-op silencioso, como `seek` sobre un cue-type que no lo
  implementa.

### Cómo sabe la UI que una cue vampea (hueco del gap-check)

El botón de Active Cues debe verse solo mientras la cue vampea, y desaparecer tras el devamp. Eso
no se puede inferir de los params: `Loop` on + región dice que la cue *puede* vampear, no que siga
haciéndolo. Hace falta estado del host.

`CueInstance` expone `bool vamping() const` (default `false`, mismo patrón que `seek`/`devamp`), el
engine lo vuelca al snapshot en la entrada `live` de la cue, y la UI enseña el botón con ese flag.

## Dos decisiones de comportamiento

1. **El out-point corta la cola.** Hoy con `Loop` on la duración es indefinida y el out-point no se
   aplica. Como ya se sondea `media_time()`, cortar en el out es marginal, y es lo que se espera al
   ver el handle en la onda; sin esto, mover el handle de out no tendría efecto visible en una cue
   en loop. Con el out convertido en param, esto vale para toda cue en loop con out anterior al fin
   del archivo, no solo para las que tengan región de loop explícita. **Es un cambio de
   comportamiento en shows existentes** que tuvieran esa combinación: antes el out se ignoraba,
   ahora se respeta. Se acepta por ser la lectura correcta del handle.
2. **Un seek manual más allá del loop end equivale a un devamp.** Si no, arrastrar el playhead a la
   cola devuelve al bucle de un tirón y se lee como un bug.

## UI

- Dos handles más en la onda (seis con in / out / fade in / fade out), visibles solo con `Loop` on.
- Sombreado de la región de loop para leerla de un vistazo.
- Botón de devamp en la fila de Active Cues, visible solo mientras esa cue vampea.

## Verificación

- **Host, con `fake_obs_backend`**: el fake guarda `time` por source y `media_time()` lo devuelve
  (`host/tests/fake_obs_backend.h:21,78-80`), así que el sondeo se dirige a mano moviendo
  `rec(h)->time` y llamando `update()`. `media_ops` ya registra el orden pause/seek/resume, que es
  la aserción del salto. Casos: vuelta al pasar loop end; sin vuelta tras `devamp()`; corte en el
  out durante la cola; vamp congelado mientras `paused_`; saneado de región inválida; región
  ausente = rutas actuales intactas (regresión de la tabla de la sesión 45).
- **Core**: acción `devamp` en `begin_control` despachando a `Engine::devamp`, espejando los tests
  de `stop`/`pause`/`resume`.
- **Migración**: show con `duration_ms` y sin `media_out_ms` → el valor acaba en `media_out_ms` y
  la duración derivada no cambia; show ya migrado → idempotente; cue no-media con `duration_ms` →
  intacta.
- **UI**: sonda CDP offline contra `dev_server` (`tools/debug/probe_loop_devamp.py`), con el patrón
  de las sondas de onda ya existentes. `dev_server` necesita reflejar `devamp_cue` y el flag
  `vamping` en su snapshot; el `edit_cue` del dev_server ya muta, así que los arrastres de handles
  se verifican como en `probe_waveform`.
- Correr las sondas **en aislamiento**, no encadenadas con `&&`: hay precedente de fallo por
  contención del puerto 8765 (sesiones 55 y 57).

## Fuera de alcance

- Slices de N tramos.
- Crossfade de loop.
- Duración y progreso finitos tras el devamp: la cue se sigue reportando indefinida como cualquier
  loop hoy, y la barra de Active Cues sigue visual-only (sesión 52).
- Hotkey global de devamp.
- Fade-out al final natural de la cola: el engine rampa `fade_out` al parar, no al terminar solo.
  Comportamiento actual, no se toca aquí.

## Reparto

| Capa | Alcance |
|------|---------|
| core | `CueInstance::devamp` y `CueInstance::vamping`, `Engine::devamp`, acción en `begin_control` |
| host | `MediaPlayback` (sondeo, bandera, corte en out), `MediaSettings`, params de audio/vídeo, `effective_media_duration` derivando de `media_out`, migración `duration_ms`→`media_out_ms`, `pass_ms_`, cue-types, enum del descriptor de control, comando `devamp_cue` y flag `vamping` en el snapshot |
| UI | Handles y sombreado en la onda, out escrito a `media_out_ms`, botón en Active Cues |

No es UI pura como los tres slices anteriores del grupo A+B: hay recompilación de dll y deploy.
