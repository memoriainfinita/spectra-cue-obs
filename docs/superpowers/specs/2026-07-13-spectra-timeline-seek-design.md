# Timeline seek / scrubbing — design

- Fecha: 2026-07-13
- Estado: diseño validado en brainstorming (sesión 42)
- TODO de origen: "Timeline seek (scrubbing)" (diferido sesión 23)

## Objetivo

Reposicionar la reproducción de una cue o un grupo timeline mientras suena (scrub en
vivo), y armar una posición de arranque en una cue/grupo parado para que el siguiente GO
empiece desde ahí (Load to Time, para ensayo).

## Modelo QLab (investigado en esta sesión)

QLab resuelve esto con dos mecanismos distintos:

- **Scrub en vivo**: sobre una cue activa, el borde de avance de la barra de progreso se
  arrastra a izquierda/derecha para mover la posición mientras suena.
- **Load to Time**: sobre la cue en standby, un control carga la secuencia a un tiempo; el
  siguiente GO arranca desde ahí. Uso declarado: ensayo ("carga a 0:30 y arranca ahí").

Fuentes: qlab.app/docs/v5 (workspace, group-cues), qlab.app/docs/v4 (tools-menu).

## Decisiones (brainstorming)

1. Alcance: **A + B**, ejecutando **B (Load to Time) primero** como base y A (scrub en vivo)
   encima. B es más seguro: al hacer GO nada suena aún, no hay seek de fuentes vivas.
2. Sin panel nuevo. El cuelist ya pinta progreso inline por fila (`app.js:367`), así que la
   propia barra de fila es la vista de "qué suena". Se hace arrastrable. Cubre cue suelta y
   grupo por igual.
3. Seek **al soltar**, no continuo: un `pause→seek→resume` por gesto sobre `ffmpeg_source`
   (evita repetir el gate del EOF por frame). La barra sigue al cursor durante el arrastre;
   la fuente se reposiciona solo al soltar.
4. Load to Time **transitorio**: estado de "cargado a" en el engine, no propiedad de la cue,
   no se guarda en el show, sin migración. Se resetea al arrancar la cue o al mover el
   playhead a otra cue.
5. UI: **solo arrastrar** (sin campo numérico ni negativos-desde-el-final en v1).
6. GO tras armar: **solo armar el offset**; el GO crea la instancia y la seekea al offset
   antes de sonar. Sin estado de instancia "cargada/pausada".

## Primitivo del core: `Engine::seek`

```cpp
void Engine::seek(const std::string& cue_id, Ms position);
```

- Localiza la(s) instancia(s) vivas de `cue_id`.
- **Cue hoja viva** (audio/vídeo): `instance->seek(position)` reposiciona la fuente.
- **Grupo timeline vivo**: reconcilia hijos (abajo) y fija `elapsed = position`,
  `last_now = timeline_.now()`.
- **Cue/grupo parado** (sin instancia viva): arma el offset transitorio (abajo). No
  reposiciona nada.

El seek nunca es comando de undo: es transporte, como GO/pause (`engine.h:79`). El progreso
de la UI se deriva como hoy — `elapsed/total` para grupos (`engine.cpp:35-47`),
`media_time/duration` para hojas — así que la barra se recalcula sola tras el seek.

## Seek de una cue hoja: el gate

`CueInstance` gana un método con default no-op (image/control no lo implementan):

```cpp
virtual void seek(Ms position) {}   // cue_type.h, junto a update()
```

`MediaPlayback::seek(Ms)` reusa el gate del in-point (`media_playback.h:60`):

```cpp
void seek(Ms t) {
    if (!handle_) return;
    bool was_paused = paused_;
    obs_.pause_backing(handle_);
    obs_.seek_media(handle_, t + start_ms_);
    if (!was_paused) obs_.resume_backing(handle_);
}
```

- `t` = tiempo dentro de la ventana reproducible (0 = primer frame audible). Se suma
  `start_ms_` (media in-point) para caer en el punto real del archivo, coherente con
  `apply_in_point`.
- Respeta el estado de pausa: si la instancia estaba pausada, no la reanuda.
- Un solo `pause→seek→resume` por gesto.
- **Image**: `seek` no-op (sin tiempo de media; en un grupo solo se muestra/oculta según la
  ventana). **Control**: no-op.

## Reconciliación de un grupo al seekear a T

Para cada hijo, con `off = pre_wait` (offset en la regla) y `dur = duración efectiva`
(`null` = abierta: loop/image sin fin):

| Situación | Estado deseado | Acción |
|---|---|---|
| Ya terminó: `off+dur ≤ T` | parado | si vivo, `stop_now`; si no, nada |
| Aún no empieza: `off > T` | pre-wait | (re)programar arranque en `off − T` desde ahora |
| En ventana: `off ≤ T < off+dur`, o `dur` abierta con `off ≤ T` | sonando, posicionado | si no vivo, arrancarlo; luego `seek(T − off)` |

Después: `elapsed = T`, `last_now = timeline_.now()`.

- **Image en ventana**: se muestra (arranca si no estaba); `seek` no-op.
- **Loop / abierto**: si `off ≤ T`, suena; `seek(T − off)` cae en la primera vuelta (el loop
  desde in-point conserva su limitación conocida, ya en TODO; este slice no la toca).
- Los timers pendientes del grupo (pre-waits de hijos) se recolocan: el `serial` del grupo no
  cambia, solo se reprograman sus `schedule_in` al nuevo T.
- Subgrupos anidados dentro del timeline: un hijo grupo se trata como cualquier hijo por su
  ventana `[off, off+dur)`; arrancarlo/pararlo usa los caminos de instancia de grupo ya
  existentes. Su reconciliación interna no forma parte de v1 (se posiciona al inicio de su
  ventana, no a un punto interno).

## Load to Time (offset transitorio)

Estado en el engine, fuera del modelo del show:

- Un mapa `cue_id → Ms` de offsets armados en el engine (transitorio).
- `seek` sobre una cue parada escribe el offset; `begin()` del arranque normal (GO o trigger)
  lo lee y, tras crear la instancia hoja, llama `seek(offset)` antes de la primera reproducción
  audible; para un grupo, arranca con `elapsed = offset` y reconcilia hijos a T = offset.
- Se limpia el offset de `cue_id` cuando esa cue arranca, y cuando el playhead se mueve a otra
  cue (`select`/GO que cambia el playhead).
- No se serializa. `save_show` no lo toca.

## Comando de bridge

Nuevo comando siguiendo el patrón de `bridge_commands.cpp:74-93`:

```cpp
if (cmd == "seek_cue") {
    std::string id = need_cue();
    if (id.empty()) return {false, "missing cue_id"};
    engine.seek(id, spectra::Ms{body.value("position_ms", 0)});
    return {true, {}};
}
```

- Payload: `{cue_id, position_ms}`.
- `position_ms` es tiempo (ms) desde el inicio reproducible de la cue/grupo.

## UI

Dos affordances, ambos emiten `seek_cue` al soltar y reusan el mismo primitivo.

### Barra de fila (`app.js`, cualquier cue o grupo)

- Hoy la barra `.progress` solo se pinta con `live.progress > 0` (`app.js:367`). Se añade una
  pista de scrub interactiva:
  - **Cue/grupo vivo**: arrastrar la barra mueve un playhead visual; al soltar, `seek_cue` con
    `position_ms = ratio × duración`.
  - **Cue/grupo del playhead pero parado**: se muestra la pista aunque `progress = 0`; arrastrar
    arma el offset (mismo `seek_cue`, el engine lo interpreta como Load to Time por no haber
    instancia). Un indicador muestra el tiempo/posición destino.
- Sin duración finita (`duration == null`): sin scrub (no hay escala). Coherente con el
  playhead del timeline, que solo aparece con `total != null` (`timeline.js:170-171`).

### Regla del timeline (`timeline.js`, grupo enfocado)

- Clic/arrastre en `.tl-ruler` (o en el canvas) mueve el playhead; al soltar, `seek_cue` sobre
  el grupo con `position_ms = pxToMs(x)`. Reusa `timeline_geom.mjs` (`pxToMs`).
- Con el grupo **vivo**: scrub en vivo. Con el grupo **parado**: arma Load to Time.
- El playhead visual durante el arrastre se dibuja con la línea `.tl-playhead` ya existente
  (`timeline.js:184-185`), movida por el cursor hasta soltar.

## Testing

- **Core** (`test_transport.cpp` o nuevo `test_seek.cpp`, con `FakeCueType`/`SimulatedClock`):
  - Seek de grupo a T con hijos en las tres situaciones (pasado parado, futuro reprogramado a
    `off−T`, presente arrancado y seekeado a `T−off`).
  - `elapsed` queda en T; el progreso emitido tras un tick refleja T/total.
  - Load to Time: seek sobre grupo parado arma offset; el siguiente trigger arranca con
    `elapsed = offset`; el offset se limpia al arrancar y al mover el playhead.
  - Seek de cue hoja viva llama `seek` en su instancia con `T` (verificable con una instancia
    fake que registre la llamada).
- **Host** (`fake_obs_backend.h`): `MediaPlayback::seek` emite `pause_backing` + `seek_media`
  (con `start_ms_` sumado) + `resume_backing` en orden; respeta `was_paused` (sin resume si
  estaba pausada).
- **Bridge** (`bridge_commands` test): `seek_cue` con `cue_id`/`position_ms` llama
  `Engine::seek`; falta de `cue_id` devuelve error.
- **UI**: sonda CDP offline contra `dev_server` — arrastrar la barra de fila y la regla emite
  `seek_cue` con el `position_ms` esperado al soltar (no durante el arrastre). El `dev_server`
  debe reflejar `seek_cue` (hoy no lo conoce).

## Fuera de alcance (v1)

- Campo numérico de Load to Time y valores negativos-desde-el-final (refinamiento aislado; el
  primitivo `seek` ya acepta un ms exacto).
- Scrub continuo (seek por frame durante el arrastre).
- Pre-carga fiel a QLab (instancia "cargada/pausada sin sonar").
- Reconciliación interna de subgrupos anidados a un punto interno.
- Loop desde el in-point (limitación conocida, TODO propio).
