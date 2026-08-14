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
  (línea 163). Es el paso común de todo disparo genuino: GO, directo/botón, y auto-follow/
  auto-continue (que también llaman a `trigger`).
- Al disparar una cue con `choke_group != 0`: escanear `live_`, recoger las instancias cuyo
  `snapshot.choke_group == cue.choke_group` y `snapshot.id != cue.id`, deducir sus ids distintos
  y parar cada id con `Engine::stop(id)` (que corta todas las instancias vivas de ese id).
- Incluye instancias en cualquier estado no `done` (pre_waiting, running, post_waiting): parar una
  víctima aún en pre-wait cancela el disparo pendiente.
- La cue nueva arranca inmediatamente; las víctimas se van en paralelo.
- No se dispara en la secuenciación interna de grupos (`begin_group`, playlist), ni en la
  reconciliación de `start_instance` por seek: esas llaman a `start_instance` directamente, no a
  `trigger_cue`. El choke es un efecto del disparo, no de la secuencia. Una hija disparada por un
  botón sí choka (pasa por `trigger_cue` con `parent_serial=0`).
- Nunca se choka a sí misma: la política de retrigger ya gestiona el mismo id (líneas 152-162);
  el choke solo mira *otras* cues.
- Membresía global al show; solo corta instancias vivas.

## Fade o corte: lo elige el usuario, sin campo nuevo

- Las víctimas se paran con `Engine::stop()` (`core/src/engine.cpp:598`), que ya honra el
  `fade_out` de cada cue: con `fade_out` puesto se van con fade; sin `fade_out`, corte seco.
- Pad one-shot (sin fade_out) = choke seco. Pad/drone con fade_out = release. Decisión por cue,
  con un campo que ya existe.
- **Asimetría con grupos (víctima que es grupo):** `stop()` sobre un grupo cae al `stop_now`, que
  recurre a los hijos con corte duro (`engine.cpp:592`), ignorando el `fade_out` de los hijos. Es
  el comportamiento ya existente de parar un grupo (un grupo no tiene media propia, no puede fundir).
  Chokar un grupo = corte seco de su subárbol. El fade por cue aplica cuando la víctima es una hoja
  reproducible.

## Casos límite aceptados (v1)

- **Chokar una hija secuenciada por un grupo vivo:** si una víctima es una instancia hija de un
  grupo vivo (`parent_serial != 0`, secuenciada por el grupo), su `stop_now` llama a `mark_done`
  → `child_done(parent)` (`engine.cpp:472`): el padre la ve como hija terminada. El uso real de
  pads no lo toca (un botón que dispara una cue crea una instancia independiente con
  `parent_serial=0`). Comportamiento aceptado, no bug.

## UI

- Campo numérico "Choke group" en el `BasicsTab` de `host/data/ui/inspector.js`, junto al campo
  `armed` (ambos se muestran para todos los tipos). Vacío/0 = ninguno.
- `input type=number` con `min=0`; el commit recorta a entero ≥ 0. Commit `{ choke_group: N }` por
  el patrón `commit(cue, …)` existente.

## Serialización

- Un solo cambio: `choke_group` opcional en `cue_to_json`/`cue_from_json` (`core/src/show_io.cpp`),
  default 0. Ese punto cubre a la vez:
  - persistencia en archivo (round-trip),
  - el snapshot del UI (el bridge serializa el árbol con `show_to_json`, `bridge_snapshot.cpp:47`),
    de donde el inspector lee el valor actual,
  - el commit del inspector (`edit_cue` reconstruye la cue con `cue_from_json`,
    `bridge_commands.cpp:177`).
- No hace falta tocar `bridge_snapshot.cpp` ni `bridge_commands.cpp`. Shows viejos cargan con 0.

## Fuera de v1 (YAGNI)

- Grupos de choke con nombre (basta un número).
- Fade de choke independiente del `fade_out` normal.
- Atajo "asignar todo el button set a un grupo".

## Verificación

- Core: disparar una cue con `choke_group` para las vivas del mismo grupo y no las de otro grupo
  ni las de grupo 0; no se choka a sí misma; la secuenciación interna de grupo no choka; la víctima
  con `fade_out` se va con fade y sin él corte seco; una víctima que es grupo corta seco su
  subárbol; una víctima en pre-wait se cancela.
- Serialización: round-trip de `choke_group`; carga de show sin el campo = 0.
- UI: nodo puro / sonda del inspector para el campo (presente en grupos y hojas) y su commit.
