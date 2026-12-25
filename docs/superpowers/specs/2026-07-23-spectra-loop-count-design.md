# Cuenta finita de la región de loop

Punto 3 del plan (sesión 62). Originalmente "slices de audio" (N tramos con cuenta propia);
**reducido por decisión del usuario** a lo único con valor real para el caso de directo: repetir la
región de loop un número finito de veces y salir sola (auto-devamp). Aparcados N tramos, skip (0) y
múltiples regiones (ver "Fuera de alcance").

## Objetivo

Que la región de loop de la s59 pueda repetirse un número finito de veces y, al terminar, continuar
sola hacia la cola hasta el out. Hoy la región solo vampea infinito hasta un devamp manual.

## Precedente

Es un caso particular del modelo de slices de QLab (`qlab.app/docs/v5`, recogido en
`docs/archive/investigacion-hallazgos-2.md:30`): allí cada tramo tiene su cuenta de reproducciones y una
región de loop simple es un clip de 3 tramos `1× / ∞ / 1×`. Aquí se generaliza solo la cuenta del
tramo de loop (de "∞ siempre" a "N o ∞"), sin abrir el clip a N tramos.

## Modelo

Un campo nuevo, `loop_count`, en audio y vídeo:

| Valor | Significado |
|-------|-------------|
| 0 (default / ausente) | Infinito. Comportamiento de hoy: vampea hasta devamp manual |
| N ≥ 1 | La región se reproduce N veces; al completar la N-ésima, auto-devamp (cae a la cola hasta el out) |

- Solo efectivo con `Loop` on (`play_count == 0`) y **región efectiva** (`loop_end > loop_start`
  explícitos, mismo criterio que `audio_cue.cpp:158`). Con loop off o sin región, `loop_count` se
  ignora.
- No colisiona con `play_count`: `play_count` es repetición del clip entero y solo aplica con loop
  off; `loop_count` es repetición de la región y solo aplica con loop on. Nunca conviven.
- Como `loop_count` exige región, nunca coincide con el loop nativo gapless (`s.looping`, que exige
  `!loop_start && !loop_end`, `audio_cue.cpp:38`).
- "N veces" cuenta las pasadas oídas por la región: la primera llegada a `loop_end` (entrando por el
  in-point o `loop_start`) es la pasada 1.

## Host — `MediaPlayback`: conteo y auto-devamp

Estado nuevo:
- `int loop_count_{0}` (0 = infinito), sembrado en `setup_region` (`media_playback.h:175`) desde
  `MediaSettings`.
- `int region_reps_{0}`: pasadas de región completadas (cruces de `loop_end`).
- `Ms region_consumed_{0}`: tiempo de archivo acumulado por las vueltas ya cerradas, para el
  progreso monótono (ver sección de progreso). Solo se bumpea en las vueltas que sí saltan atrás.

Per-instancia: los tres nacen a 0 en cada trigger (instancia nueva por disparo). Sin reset en vivo.

**Camino principal — sondeo de posición** (`media_playback.h:134`), donde hoy hace
`seek_file(loop_start_)`:

```cpp
if (vamping_ && *t >= loop_end_) {
    if (loop_count_ != 0 && region_reps_ + 1 >= loop_count_) {
        ++region_reps_;
        vamping_ = false;               // auto-devamp: cae a la cola hasta el out
    } else {
        ++region_reps_;
        region_consumed_ += loop_end_ - loop_start_;
        seek_file(loop_start_);
    }
}
```

- Al bajar `vamping_`, la cola y el corte en el out ya funcionan (`media_playback.h:136` para el out;
  `devamped_end` en el camino de `media_ended`, `media_playback.h:122`). No se toca el verbo `devamp`
  del core ni `MediaPlayback::devamp()`.
- Nota: en la última vuelta NO se bumpea `region_consumed_` ni se salta; se entra en la cola. Esto
  hace que el acumulado a fin de cola sea `(loop_count−1) × (loop_end−loop_start)`, cuadrando con la
  duración (ver progreso y duración).

**Camino EOF — `media_ended`** (`update()` cabecera, `media_playback.h:117`): cuando `loop_end`
coincide con el fin del archivo (región sin cola), el loop lo dirige este camino, no el sondeo. Para
que `loop_count` se honre igual, la rama que hoy reinicia (`media_restart` + `apply_in_point`) cuenta
también:

```cpp
// dentro del else de reinicio, cuando play_count_ == 0 && has_region_ && vamping_:
if (loop_count_ != 0 && ++region_reps_ >= loop_count_) {
    done_ = true;               // sin cola que reproducir: la región llega al fin del archivo
    if (on_finished_) on_finished_();
    // no reinicia
} else {
    region_consumed_ += loop_end_ - loop_start_;  // best-effort: el reinicio EOF va al in-point
    obs_.media_restart(handle_);
    apply_in_point();
}
```

**Limitación documentada del caso EOF** (`loop_end` en el fin del archivo): el reinicio EOF va al
in-point, no a `loop_start` (comportamiento heredado de la s59), así que en ese caso la región
replay incluye el intro cada vuelta y el progreso es best-effort. El caso soportado con precisión es
la región con cola (`loop_end < out ≤ fin del archivo`), dirigida por el sondeo de posición.

**Devamp manual** antes de agotar la cuenta: baja `vamping_` igual (`media_playback.h:93`) y la cola
suena; `region_reps_` deja de importar. Un **seek manual** más allá de `loop_end` sigue siendo devamp
implícito (`media_playback.h:84`), sin cambio; no reajusta `region_reps_` (el seek es override del
operador).

## Host — auto-devamp y `cue_devamped`

El devamp manual/programado emite `cue_devamped` vía `Engine::devamp` (log + UI). El auto-devamp
ocurre dentro de `MediaPlayback::update` en el hilo del engine y **no** emite `cue_devamped`.

**Decisión: no emitir evento en el auto-devamp.** El evento marca el *verbo* devamp (acción del
operador o programada); agotar una cuenta finita es una terminación natural del loop, no una acción.
El cambio de estado es observable: `vamping()` pasa a `false` y el flag `vamping` del snapshot
(`LiveInfo`) se apaga en el siguiente snapshot, con lo que el botón de devamp de Active Cues
desaparece igual que tras un devamp manual. Se documenta para que no sea un hueco accidental.

## Host — duración finita (opción A, decisión del usuario)

Con `loop_count` finito la cue es determinista y debe reportar duración real, para que la barra de
Active Cues avance y el **auto-follow encadene** tras el último loop. Hoy toda cue en loop reporta
`nullopt`.

`effective_media_duration` (`media_playback.cpp:8`) devuelve `nullopt` en cuanto `play_count == 0`;
la duración de región finita no cabe en su firma. Se añade un helper de host que la calcula y lo usan
**los dos** sitios que hoy computan duración: `duration_of` (`audio_cue.cpp:142`) y `create_instance`
(`audio_cue.cpp:152`, que fija `duration_`, la que alimenta la barra y el `duration()` de la
instancia). Espejo en vídeo.

Fórmula (tiempo de archivo, luego / `rate`), con `base` = `probe_duration(file)`, `out` = `media_out`
o `base`:

```
total_archivo = (out − media_in) + (loop_count − 1) × (loop_end − loop_start)
duración      = total_archivo / rate
```

Es la ventana normal (`out − media_in`) más `(N−1)` pasadas extra de la región. Aplica solo cuando
`play_count == 0`, `loop_count ≥ 1` y región efectiva (`loop_start && loop_end && loop_end >
loop_start`); en cualquier otro caso la duración se comporta como hoy (infinito con loop sin cuenta,
ventana normal sin loop).

## Host — progreso

La instancia expone el progreso vía `on_progress` (`audio_cue.cpp:79-98`). Hoy hay dos ramas: total
finito (per-pass con `plays_done()`) y loop infinito (fracción per-pass con `pass_ms_`). El loop
finito de región es un tercer caso: `duration_` ahora es finito pero `play_count == 0`, así que la
rama de total finito lo tomaría con `n=1` y `played = pos − media_in` oscilando entre `loop_start` y
`loop_end` → la barra saltaría atrás cada vuelta.

Se añade una rama para `play_count == 0` con `duration_` finito, que usa el acumulador:

```cpp
Ms played = (*pos − params_.media_in) + mp_.region_consumed();
double prog = std::min(1.0, played.count() / static_cast<double>(duration_->count()));
```

`MediaPlayback` expone `Ms region_consumed() const { return region_consumed_; }`. `played` así es
monótono: durante la vuelta k vale `(pos − media_in) + (k−1)·(loop_end − loop_start)`, y en la cola
tras el auto-devamp llega a `duración` en el out. Mismo cambio en `video_cue.cpp` (bloque de progreso
~línea 105).

## Modelo de datos y serialización

- `MediaSettings` (`obs_backend.h`) gana `int loop_count{0}`.
- `AudioParams` / `VideoParams` ganan `int loop_count{0}`; se leen en `audio_params.cpp` / el
  equivalente de vídeo con `j.value("loop_count", 0)`.
- Serialización: clave `loop_count` en los params de la cue. Ausente = 0 = infinito.
- **Sin migración.** Ausencia del campo = comportamiento de hoy. Shows viejos intactos.

## UI

- Campo numérico "Loop count" en el descriptor de audio y de vídeo, `{{"min", 0}, {"show_when",
  {{"loop", true}}}}` (espejo de "Play count", que es `min 1` y `show_when {loop:false}`,
  `audio_cue.cpp:123`). `0` = infinito.
- Default 0 en `default_params` no hace falta (ausente = 0); el field muestra 0 y el usuario sube.
- Los handles de región sobre la onda ya existen (s59); no se añaden handles nuevos.
- `dev_server` refleja `loop_count` en el snapshot y en `edit_cue` para la sonda CDP.

## Verificación

- **Host (`fake_obs_backend`)**: mover `rec(h)->time` y llamar `update()`.
  - Región con cola y `loop_count = 3`: dos `seek` a `loop_start` (vueltas 1 y 2, con bump de
    `region_consumed_`), en la tercera llegada a `loop_end` no hay `seek`, `vamping_` off, y la cola
    corta en el out.
  - `loop_count = 1`: sin `seek` de vuelta, cae directo a la cola.
  - `loop_count = 0` / ausente: vampea indefinido como hoy (regresión de la s59).
  - Devamp manual antes de agotar la cuenta: baja `vamping_`, cola suena, sin más saltos.
  - Camino EOF (`loop_end` = fin del archivo) con `loop_count = 2`: dos pasadas vía `media_ended`,
    la segunda termina la cue (sin cola), `region_reps_ == 2`.
- **Duración**: helper con `loop_count = 3` = `((out − media_in) + 2×(loop_end − loop_start)) / rate`;
  con `loop_count = 0` = `nullopt`; sin región efectiva = ventana normal. Verificar que `duration_of`
  y `create_instance` coinciden.
- **Progreso**: con `loop_count = 3`, `region_consumed()` avanza en escalones de `loop_end −
  loop_start` y `played` es monótono creciente por vuelta; en la cola llega a `duration_`.
- **UI**: sonda CDP offline contra `dev_server` (`tools/debug/probe_loop_count.py`), patrón de las
  sondas de onda: "Loop count" visible con loop on y oculto con loop off, `edit_cue` con `loop_count`.
  Correr en aislamiento, no encadenada con `&&` (contención del puerto 8765, s55/s57).

## Fuera de alcance

- N tramos con cuenta independiente (los slices completos de QLab). Aparcado.
- Skip de tramo (`0` = saltar con tinte oscurecido). Aparcado.
- Varias regiones de loop en el mismo clip. Aparcado.
- Marcadores de slice sobre la onda (tecla M) y números editables por tramo. Aparcado.
- Evento `cue_devamped` en el auto-devamp (decisión: no se emite; ver sección).
- Progreso exacto en el caso degenerado `loop_end` = fin del archivo (best-effort; ver limitación).
- Hotkey global.

## Reparto

| Capa | Alcance |
|------|---------|
| core | Ninguno. El verbo `devamp` y el flag `vamping` ya existen (s59) |
| host | `loop_count_` + `region_reps_` + `region_consumed_` en `MediaPlayback`, auto-devamp en el sondeo de posición y en el camino EOF, `region_consumed()`; `loop_count` en `MediaSettings` / `AudioParams` / `VideoParams` y su parseo; helper de duración finita usado por `duration_of` y `create_instance` de audio y vídeo; rama de progreso finito de región en `audio_cue` y `video_cue` |
| UI | Campo "Loop count" (`show_when loop:true`) en los descriptores de audio y vídeo; `dev_server` refleja `loop_count` |

Recompilación de dll y deploy (host + descriptores). No es UI pura.
