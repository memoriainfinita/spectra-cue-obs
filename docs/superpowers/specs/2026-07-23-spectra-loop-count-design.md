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
`docs/investigacion-hallazgos-2.md:30`): allí cada tramo tiene su cuenta de reproducciones y una
región de loop simple es un clip de 3 tramos `1× / ∞ / 1×`. Aquí se generaliza solo la cuenta del
tramo de loop (de "∞ siempre" a "N o ∞"), sin abrir el clip a N tramos.

## Modelo

Un campo nuevo, `loop_count`, en audio y vídeo:

| Valor | Significado |
|-------|-------------|
| ausente / 0 | Infinito. Comportamiento de hoy: vampea hasta devamp manual |
| N ≥ 1 | La región se reproduce N veces; al completar la N-ésima, auto-devamp (cae a la cola hasta el out) |

- Solo efectivo con `Loop` on (`play_count == 0`) y región efectiva (`loop_end > loop_start`). Con
  loop off o sin región, `loop_count` se ignora.
- No colisiona con `play_count`: `play_count` es repetición del clip entero y solo aplica con loop
  off; `loop_count` es repetición de la región y solo aplica con loop on. Nunca conviven.
- "N veces" cuenta las pasadas oídas por la región: la primera llegada a `loop_end` (entrando por el
  in-point o `loop_start`) es la pasada 1.

## Host — `MediaPlayback`

Estado nuevo: `int loop_count_` (0 = infinito) y `int region_reps_{0}`.

El sondeo de posición en `update()` (`media_playback.h:134`) cambia de:

```cpp
if (vamping_ && *t >= loop_end_) {
    seek_file(loop_start_);
}
```

a:

```cpp
if (vamping_ && *t >= loop_end_) {
    if (loop_count_ != 0 && ++region_reps_ >= loop_count_)
        vamping_ = false;          // auto-devamp: cae a la cola hasta el out
    else
        seek_file(loop_start_);
}
```

- Al bajar `vamping_`, la cola y el corte en el out ya funcionan (`media_playback.h:136` para el out;
  `devamped_end` en el camino de `media_ended`, `media_playback.h:122`). No se toca el verbo `devamp`
  del core ni `MediaPlayback::devamp()`.
- Un devamp manual antes de agotar `loop_count` sigue funcionando: baja `vamping_` igual y la cola
  suena; `region_reps_` deja de importar.
- Un seek manual más allá de `loop_end` sigue siendo devamp implícito (`media_playback.h:84`), sin
  cambio.

`loop_count_` se siembra en `setup_region` (`media_playback.h:175`) desde `MediaSettings`.

## Host — duración finita (opción A, decisión del usuario)

Con `loop_count` finito la cue es determinista y debe reportar duración real, para que la barra de
Active Cues avance y el **auto-follow encadene** tras el último loop. Hoy toda cue en loop reporta
`nullopt` (indefinida).

`effective_media_duration` (`media_playback.cpp:8`) devuelve `nullopt` en cuanto `play_count == 0`.
La duración de región finita **no** entra ahí: se compone en el `duration_of` del cue-type
(`audio_cue.cpp:152`, espejo en `video_cue.cpp`), donde ya se conocen los params de región.

Fórmula (tiempo de archivo, luego / `rate`), con `out` = `media_out` o fin del archivo:

```
total_archivo = (out − media_in) + (loop_count − 1) × (loop_end − loop_start)
duración      = total_archivo / rate
```

Es la ventana normal (`out − media_in`) más `(N−1)` pasadas extra de la región. Aplica solo cuando
`play_count == 0`, `loop_count ≥ 1` y hay región efectiva; en cualquier otro caso, `duration_of` se
comporta como hoy (infinito con loop, ventana normal sin loop).

## Modelo de datos y serialización

- `MediaSettings` (`obs_backend.h`) gana `int loop_count{0}`.
- `AudioParams` / `VideoParams` ganan `loop_count`; se leen en `audio_params.cpp` / el equivalente de
  vídeo con `j.value("loop_count", 0)`.
- Serialización: clave `loop_count` en los params de la cue. Ausente = 0 = infinito.
- **Sin migración.** Ausencia del campo = comportamiento de hoy. Shows viejos intactos.

## UI

- Campo numérico "Loop count" en el descriptor de audio y de vídeo, `show_when {loop: true}` (espejo
  de "Play count", que es `show_when {loop: false}`, `audio_cue.cpp:123`). Vacío = infinito.
- `min` 0; 0 o vacío se serializa como infinito.
- Los handles de región sobre la onda ya existen (s59); no se añaden handles nuevos.
- `dev_server` refleja `loop_count` en el snapshot para la sonda CDP.

## Progreso por pasada

`pass_ms_` (`audio_cue.cpp:158`, `video_cue.cpp`) hoy vale la ventana de la región para el loop
infinito. Con `loop_count` finito la cue tiene duración total finita (sección anterior), así que el
progreso puede ser el fraccionario global normal; `pass_ms_` por-pasada se mantiene solo para el caso
infinito (`loop_count == 0`). No requiere cambio adicional más allá de que `duration_of` deje de ser
`nullopt`.

## Verificación

- **Host (`fake_obs_backend`)**: mover `rec(h)->time` y llamar `update()`.
  - Región con `loop_count = 3`: tres pasadas por `loop_end` (tres `seek` a `loop_start` en las dos
    primeras, ninguno en la tercera), luego `vamping_` off y corte en el out.
  - `loop_count = 1`: una pasada, sin `seek` de vuelta, cae directo a la cola.
  - `loop_count = 0` / ausente: vampea indefinido como hoy (regresión de la s59).
  - Devamp manual antes de agotar la cuenta: baja `vamping_`, cola suena, sin más saltos.
- **Duración**: `duration_of` con `loop_count = 3` = `(out − media_in) + 2×(loop_end − loop_start)`
  ajustado por rate; con `loop_count = 0` = `nullopt`; sin región = ventana normal.
- **UI**: sonda CDP offline contra `dev_server` (`tools/debug/probe_loop_count.py`), patrón de las
  sondas de onda: "Loop count" visible con loop on y oculto con loop off, `edit_cue` con `loop_count`.
  Correr en aislamiento, no encadenada con `&&` (contención del puerto 8765, s55/s57).

## Fuera de alcance

- N tramos con cuenta independiente (los slices completos de QLab). Aparcado.
- Skip de tramo (`0` = saltar con tinte oscurecido). Aparcado.
- Varias regiones de loop en el mismo clip. Aparcado.
- Marcadores de slice sobre la onda (tecla M) y números editables por tramo. Aparcado.
- Hotkey global.

## Reparto

| Capa | Alcance |
|------|---------|
| core | Ninguno. El verbo `devamp` y el flag `vamping` ya existen (s59) |
| host | `loop_count_` + `region_reps_` en `MediaPlayback` y auto-devamp en `update()`; `loop_count` en `MediaSettings` / `AudioParams` / `VideoParams` y su parseo; duración finita en `duration_of` de audio/vídeo |
| UI | Campo "Loop count" (`show_when loop:true`) en los descriptores de audio y vídeo; `dev_server` refleja `loop_count` |

Recompilación de dll y deploy (host + descriptores). No es UI pura.
