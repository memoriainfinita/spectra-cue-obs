# Choke groups — design

Fecha: 2026-07-23. Punto 2 del plan de trabajo (sesión 62). Idea del usuario (2026-07-22): modo
de exclusividad estilo drum pads / mute groups de sampler para Action Buttons usados como pads.

## Objetivo

Disparar una cue corta las otras cues vivas que pertenezcan a su mismo conjunto de exclusividad
("choke group"). Uso principal: Action Buttons como pads de percusión.

## Modelo elegido

Choke a nivel de cue, por número (estilo mute-group de sampler). Descartadas en brainstorming:
group mode nuevo (sobrecarga un eje que va de secuenciar hijas, y no cubre cues detached de botón)
y flag de button set (atado a esa superficie). El número por cue subsume ambos casos y funciona en
cualquier superficie.

## Modelo de datos

- Campo nuevo en `Cue` (`core/include/spectra/cue.h`): `int choke_group{0}`.
- `0` = no pertenece a ningún grupo de choke. `1..N` = número de grupo.
- Sin registro de nombres, sin campo de fade propio.

## Comportamiento (engine)

- Hook en `Engine::trigger_cue` (`core/src/engine.cpp:151`), justo antes de `start_instance`
  (línea 163). Es el paso común de todo disparo genuino: GO y directo/botón.
- Al disparar una cue con `choke_group != 0`: buscar las instancias vivas de *otras* cues cuyo
  snapshot tenga el mismo `choke_group` y pararlas vía `Engine::stop()`.
- La cue nueva arranca inmediatamente; las víctimas se van en paralelo.
- No se dispara en la secuenciación interna de grupos (`begin_group`, playlist), ni en la
  reconciliación de `start_instance` por seek: el choke es un efecto del disparo, no de la
  secuencia. Una hija disparada por un botón sí choka (pasa por `trigger_cue`).
- Nunca se choka a sí misma: la política de retrigger ya gestiona el mismo id (líneas 152-162);
  el choke solo mira *otras* cues.
- Membresía global al show; solo corta instancias vivas.

## Fade o corte: lo elige el usuario, sin campo nuevo

- Las víctimas se paran con `Engine::stop()` (`core/src/engine.cpp:598`), que ya honra el
  `fade_out` de cada cue: con `fade_out` puesto se van con fade; sin `fade_out`, corte seco.
- Pad one-shot (sin fade_out) = choke seco. Pad/drone con fade_out = release. Decisión por cue,
  con un campo que ya existe.

## UI

- Campo numérico "Choke group" en el inspector (`host/data/ui/inspector.js`), vacío/0 = ninguno.
- Se muestra para todos los tipos de cue, incluidos grupos (decisión del usuario: todo lo que
  pueda tener instancia viva).
- Commit por `edit_cue`, mismo patrón que los demás campos opcionales.

## Serialización

- `choke_group` opcional en `core/src/show_io.cpp` (default 0). Shows viejos cargan con 0.

## Fuera de v1 (YAGNI)

- Grupos de choke con nombre (basta un número).
- Fade de choke independiente del `fade_out` normal.
- Atajo "asignar todo el button set a un grupo".

## Verificación

- Core: tests de que disparar una cue con `choke_group` para las vivas del mismo grupo y no las de
  otro grupo ni las de grupo 0; que no se choka a sí misma; que la secuenciación interna de grupo
  no choka; que la víctima con `fade_out` se va con fade y sin él corte seco.
- Serialización: round-trip de `choke_group`; carga de show sin el campo = 0.
- UI: nodo puro / sonda del inspector para el campo y su commit.
