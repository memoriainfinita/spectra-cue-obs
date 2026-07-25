---
created: 2026-07-25
status: diseño
responde-a: plan de trabajo sesión 62, punto 5 (keypoints de automatización) — parte de volumen
origen: diseno.md §"Editor de clip de audio" (keypoints diferido) + decisiones del usuario en la sesión 66 + exploración del código (MediaPlayback, FadeRamp, audio_params)
---

# Envelope de volumen — diseño

## Objetivo

Automatización de volumen a lo largo del clip mediante un envelope de puntos editado
sobre la onda, estilo Reaper. Una cue = un envelope de volumen. No añade cue-type ni
toca el modelo de geometría.

## Alcance

Dentro:
- Envelope de volumen por cue de audio y de vídeo (ambos comparten `AudioParams` y el editor de onda).
- Puntos `{pos, level}` en tiempo de archivo (ms absolutos), interpolación lineal.
- Editor sobre la onda: modo dedicado "Volume", añadir/mover/borrar puntos.
- Convivencia con los fades in/out ya existentes (composición multiplicativa).

Fuera (ampliaciones limpias para después):
- Pan / estéreo automatizado.
- Rate (varispeed) ligado a envelope.
- Curva por segmento (hoy solo lineal).
- Boost por encima del master (hoy solo atenuación 0..unity).
- Live-apply del envelope a una instancia en reproducción (hoy toma efecto en el próximo disparo).

## Decisiones del usuario (sesión 66)

- Solo volumen en este slice.
- Debe convivir con los fades in/out ya implementados.
- Composición **multiplicativa** (modelo Reaper): `gain = master · fade(t) · envelope(pos)`.
  Los tres factores son independientes y se aplican en cascada.
- Envelope en **tiempo de archivo** (ms absolutos). Con loop, la automación se repite sola
  en cada vuelta (la posición vuelve a loop_start y el envelope con ella).
- Rango **atenuación** 0..unity: el envelope va de silencio (0) al master de la cue (1×).
  El master es el techo; el envelope solo modela caídas y recuperaciones.
- Segmentos **lineales**; cada punto guarda solo `{pos_ms, level}`.
- Edición en **modo dedicado** (toggle "Volume"), no siempre-editable.
- Implementación por la **Vía 1**: evaluación y composición en `MediaPlayback::update()`.

## Modelo y persistencia

- `EnvPoint{ spectra::Ms pos; double level; }` en `AudioParams`.
- Campo `std::vector<EnvPoint> volume_envelope` en `AudioParams`.
- Persiste en `cue.params.volume_envelope` como `[[pos_ms, level], ...]`.
- Ausente o vacío = sin envelope = línea plana a 1.0 (unity = master). Sin migración.
- Parseo en `audio_params.cpp` (orden de puntos por `pos` ascendente, garantizado al parsear).
- Se propaga a `MediaSettings` junto a in/out/loop, y de ahí a `MediaPlayback`.

## Evaluación y composición (host, Vía 1)

- Módulo puro nuevo `envelope.{h,cpp}` (host):
  `double envelope_gain(const std::vector<EnvPoint>& pts, spectra::Ms pos)`.
  - Sin puntos → 1.0.
  - `pos` antes del primer punto → valor del primer punto.
  - `pos` después del último punto → valor del último punto.
  - Entre dos puntos → interpolación lineal.
  - Resultado clamp a [0,1].
- `FadeRamp` pasa a devolver un **factor normalizado 0..1** en vez del gain absoluto que
  escribe hoy (fade-in 0→1, fade-out 1→0). Este es el único refactor de lo existente.
- `MediaPlayback` compone y escribe el gain cada tick por el camino actual
  (`set_source_master` en modo bus, `set_volume` si no):
  `gain = master · fade_factor(t) · envelope_gain(pts, media_time)`.
  - `master`: el `volume` de la cue (estático, ya presente).
  - `fade_factor(t)`: del `FadeRamp` normalizado.
  - `envelope_gain`: evaluado en `update()` con el `media_time` que ya se sondea allí.
- Como el envelope está en tiempo de archivo, el salto del loop (que reposiciona `media_time`)
  hace que el envelope se repita por vuelta sin lógica extra.
- Cadencia: el tick del engine, el mismo por el que ya rampan los fades. Sin ruta por-muestra.

## Editor (UI, sobre la onda)

- Módulo puro `volume_envelope.mjs`: hit-test de puntos, añadir/mover/borrar, clamp a la
  ventana visible y a [0,1], proyección ms↔px reusando la del waveform (patrón de
  `corner_pin_editor.mjs`).
- Toggle "Volume" en la cabecera de la onda.
  - Modo on: doble clic en zona vacía = añadir punto; arrastrar punto = mover; doble clic
    sobre punto = borrar. Los handles de in/out/loop/fade se atenúan.
  - Modo off: el envelope se dibuja tenue de fondo; mandan los handles de siempre.
- Render en `waveform.js`: línea del envelope + puntos, respetando zoom/scroll. Eje vertical:
  arriba = 1.0, abajo = 0.
- El arrastre redibuja en local sin postear; commit por `edit_cue` al soltar.
- Toma efecto en el próximo disparo de la cue (sin live-apply a instancia viva en este slice).

## Bridge y dev_server

- Sin comando de bridge nuevo: las ediciones van por el `edit_cue` existente con el param
  `volume_envelope`.
- `dev_server`: reflejar `volume_envelope` en el `edit_cue` enlatado para que la sonda lo
  verifique por `/api/lastpost`.

## Verificación

- Core/host (Catch2):
  - `envelope_gain`: vacío → 1.0; un punto → constante; antes/después del rango → extremos;
    interpolación exacta en el punto medio; clamp de valores fuera de [0,1].
  - Composición en `MediaPlayback` con `FakeObsBackend`: el gain escrito = `master · fade · env`
    a una `media_time` dada (caso sin fade, caso con fade activo, caso sin puntos).
  - `FadeRamp` normalizado: los tests de fade existentes siguen pasando tras el refactor
    (verde comportamiento equivalente al componer con master).
- UI (tests node de `volume_envelope.mjs`): add/move/delete, hit-test, clamp a [0,1] y a la
  ventana visible, proyección ms↔px.
- Sonda CDP offline `tools/debug/probe_volume_envelope.py`: el toggle Volume aparece; doble
  clic añade un punto → `edit_cue` con `volume_envelope`; arrastre mueve; doble clic borra;
  sin excepciones.
