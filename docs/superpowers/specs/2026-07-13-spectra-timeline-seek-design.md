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
de la UI se recalcula solo tras el seek, por los caminos que ya existen:
- **Grupo timeline**: el `tick` emite `cue_progress` desde `elapsed/total` (`engine.cpp:35-47`);
  fijar `elapsed = position` basta.
- **Cue hoja**: el cue-type de media calcula prog+posición desde `media_time` en su `update` y
  lo emite por `on_progress` (`audio_cue.cpp:73-81`, `video_cue.cpp:95-103`, cableado en
  `engine.cpp:184-196`); tras reposicionar la fuente, el siguiente `update` emite la posición
  nueva.

**Posición fuera de rango**: `seek` la clampa a `[0, total]` (total = `cue_duration(cue_id)`).
Si la cue tiene duración indefinida (`total == nullopt`): sin escala, el seek es no-op (la UI
tampoco ofrece scrub sin duración finita).

**Múltiples instancias vivas** (retrigger apilado): `seek` reposiciona **todas** las instancias
vivas de `cue_id` a la misma posición.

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

### Estrategia y manejo de timers

Regla: **parar hijos que no encajan y (re)arrancar los que sí, relativo a T; seekear en sitio
las hojas vivas que siguen en ventana** (para no cortar el audio con un stop+recreate en un
seek pequeño).

Por cada hijo del grupo:

1. Si tiene instancia viva y queda **fuera** de ventana tras T (pasado o futuro): `stop_now`.
   Parar un hijo en pre-wait neutraliza su `begin` programado sin `cancel` explícito — el lambda
   hace `by_serial(serial)` y no-op si la instancia fue reapeada (`engine.cpp:150-152`).
2. Si tiene instancia viva hoja y sigue **en ventana**: no se recrea; `seek(T − off)`.
3. Si **no** tiene instancia viva y queda en/tras ventana:
   - `off > T` (futuro): arrancar el hijo con delay = `off − T` en vez de su `pre_wait`.
   - `off ≤ T < off+dur` (en ventana): arrancar ya (delay 0) y `seek(T − off)`.
   - pasado: no arrancar.

Mecanismo requerido: `start_instance` hoy usa `cue.pre_wait` (`engine.cpp:147`). La
reconciliación necesita arrancar un hijo con un delay distinto — una variante de
`start_instance` (o un parámetro `delay_override`) que programe el `begin` a ese delay. El
`serial` del grupo no cambia; solo se recrean/recolocan los timers de los hijos.

### Casos de hijo

- **Image en ventana**: se muestra (arranca si no estaba); `seek` no-op.
- **Loop / abierto**: si `off ≤ T`, suena; `seek(T − off)` cae en la primera vuelta (el loop
  desde in-point conserva su limitación conocida, ya en TODO; este slice no la toca).
- **Subgrupo anidado**: se trata como cualquier hijo por su ventana `[off, off+dur)`;
  arrancarlo/pararlo usa los caminos de instancia de grupo existentes. Su reconciliación
  interna no forma parte de v1: se posiciona al inicio de su ventana, no a un punto interno.

## Load to Time (offset transitorio)

Estado en el engine, fuera del modelo del show.

**Slot único, no mapa.** Solo se arma la cue del playhead (la UI únicamente pinta la pista de
armado sobre la fila del playhead parada). Basta con
`std::optional<std::pair<std::string, Ms>> armed_` (cue_id + offset). Coincide con QLab (una
sola cue en standby a la vez) y evita casos de borde de un mapa.

**Escribir**: `seek(cue_id, position)` sobre una cue **sin instancia viva** guarda
`armed_ = {cue_id, position}` en vez de reposicionar.

**Aplicar en el arranque** (GO o trigger de esa cue), leyendo `armed_` cuando el `cue_id`
coincide, y limpiándolo tras aplicarlo:

- **Cue hoja**: tras el `start()` de la instancia (que ya aplicó el in-point,
  `audio_cue.cpp:54`/`video_cue.cpp:48`), el engine llama `media->seek(offset)`. El `seek`
  reposiciona por encima del in-point (suma `start_ms_`), sin conflicto: el offset es
  tiempo de reproducción desde el inicio audible.
- **Grupo timeline**: `begin_group` arranca con `elapsed = offset` y reconcilia hijos a
  `T = offset` (mismo camino que un seek en vivo), en lugar de `elapsed = 0`.

**Limpiar** `armed_`:
- al arrancar la cue armada (aplicado arriba),
- al mover el playhead a otra cue (`select` o el GO que cambia `playhead_cue_id`,
  `engine.cpp:56,72`).

**Panic** no lo limpia (no mueve el playhead; el offset armado sobrevive para el siguiente
ensayo). No se serializa: `save_show` no lo toca.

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
- **Armado (Load to Time)**: la pista sobre una fila parada solo se pinta para la cue del
  playhead (slot único `armed_`). Otras filas paradas no muestran pista.
- **Fila que es hijo de un grupo timeline**: arrastrar su barra emite `seek_cue` sobre el
  hijo, que reposiciona **esa** fuente en aislado — no reconcilia el grupo. La coordinación
  con el padre es por la regla del timeline. Aceptado en v1 (el hijo suena desde el punto
  nuevo hasta que su timer de duración, programado al arrancar el grupo, lo pare).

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
  - Load to Time: seek sobre grupo parado arma `armed_`; el siguiente trigger arranca con
    `elapsed = offset`; el offset se limpia al arrancar. Un `select`/GO a otra cue lo limpia;
    un panic no.
  - Seek de cue hoja viva llama `seek` en su instancia con `T` (verificable con una instancia
    fake que registre la llamada); con varias instancias vivas, todas reciben `seek`.
  - Clamp: `position` fuera de `[0, total]` se recorta; con `total` indefinido, `seek` es no-op.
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
