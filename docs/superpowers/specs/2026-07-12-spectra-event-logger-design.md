---
created: 2026-07-12
status: approved
---

# Spectra Event Logger — Design

## Purpose

Canal observable de lo que la app hace por dentro. Tres consumidores declarados por el usuario:
desarrollo (debug propio y asistido por IA), autores de cue-types de terceros, y una IA que opere
la app y necesite ver su efecto.

Divergencia con `docs/diseno.md` §5: el diseño pedía el log como herramienta de reconstrucción
post-mortem de una función fallida. El usuario lo prioriza como canal de observabilidad. Esta v1
sirve ambos usos (el formato reconstruible cae de gratis), pero el foco declarado es observabilidad.

## Scope

V1: loguear los eventos que el engine YA emite, enriquecidos con número y nombre de cue y los
campos relevantes de cada evento. Sin cambios en el core.

Fuera de scope en v1:
- Emitir eventos nuevos desde el core (waits, decisión de next-action, ticks de fade, comandos del
  bridge). Ampliación futura si se echa en falta.
- Retención/rotación por antigüedad o tamaño.
- Endpoint HTTP propio para el log (el bridge ya emite los eventos por SSE).
- Toggle de activación o niveles de verbosidad.

## Architecture

Componente nuevo en el host, `EventLogger`, en C++ estándar (sin Qt), para poder probarlo en la
suite de host sin OBS ni Qt. Se suscribe al message bus (`g_bus`) igual que el suscriptor de
telemetría actual. No toca el core ni el engine.

Sustituye el bloque de telemetría inline de `plugin_main.cpp:140-148`. La telemetría a `obs_log`
se conserva reducida: solo `cue_error`/`cue_broken` siguen como breadcrumb en el log de OBS; el
detalle completo va al archivo propio.

Colaboradores (inyectados en el constructor):
- `EventBus&` — al que se suscribe.
- El path del archivo de log.
- Un `Poster` opcional `std::function<void(std::function<void(const spectra::Show&)>)>` que ejecuta
  su lambda con el `Show&` en el hilo del engine. En producción se cablea a
  `g_engine->post([fn](Engine& e){ fn(e.show()); })`, el mismo patrón que usa `BusManager`
  (`plugin_main.cpp:131`, `bus_manager.cpp:27`), porque `EngineThread` no expone el `Engine`
  (todo acceso va por `post()`). En tests es opcional (`{}`).

Resolución `cue_id` → número/nombre: el logger NO lee el show en cada evento. Mantiene un índice
`unordered_map<id, CueRef>` que reconstruye vía el `Poster` al recibir `show_loaded`/`show_edited`.
Cada evento resuelve leyendo ese índice. `CueRef` = `{bool found; std::string number; std::string name;}`.
En tests, `refresh_index(show)` se llama directamente para poblar el índice sin engine.

## Threading

Restricción dura (`engine_thread.h:15-16`): "EventBus listeners fire on this thread — subscribers
must hand off to their own thread and never block." La escritura a disco NO puede correr en el hilo
del engine (reloj ~5 ms de tiempo real).

Reparto:
- **En el callback del bus (hilo del engine)**: filtrar spam; en `show_loaded`/`show_edited`
  disparar el refresco del índice vía el `Poster` (corre en el hilo del engine, rápido); resolver
  `cue_id` leyendo el índice cacheado; capturar `t` (epoch ms) y calcular `rel`; formatear la línea
  JSONL completa (string). Todo barato, sin I/O.
- **Hand-off**: empujar el string ya formateado a una cola protegida por mutex + condition_variable
  y notificar. No bloquea.
- **Hilo escritor propio del `EventLogger`**: espera en la cola, escribe cada línea al archivo con
  flush. Aquí vive todo el I/O.

Estructuras y sus dueños de hilo:
- `index_` (id→CueRef) y `t0_`: solo los toca el hilo del engine (listener y refresco del poster,
  ambos en ese hilo) → sin mutex.
- Cola de líneas: única estructura compartida (hilo del engine → hilo escritor) → mutex + cv.

Cierre: el destructor se desuscribe del bus PRIMERO, luego señaliza fin al hilo escritor, hace
join, vacía la cola y cierra el archivo.

## Format: JSONL

Una línea por evento, un objeto JSON por línea. Campos base:

| Campo | Significado |
|-------|-------------|
| `t`    | epoch ms (marca absoluta) |
| `rel`  | ms desde el último `show_loaded` (ver regla de `rel`) |
| `ev`   | nombre del evento (`event_type_name`) |
| `cue`  | número de cue resuelto por el resolver (ausente si no aplica) |
| `name` | nombre de la cue (ausente si no aplica) |
| `msg`  | el `message` del evento cuando lo trae (errores, broken) |

Ejemplo:

```json
{"t":1720800123456,"rel":4820,"ev":"cue_started","cue":"3","name":"Intro music"}
```

Regla de `rel`: el logger guarda un `t0`. Al arrancar, `t0` = timestamp de creación del logger.
Cada `show_loaded` reasigna `t0` = timestamp de ese evento. `rel` = `t - t0`. Así los eventos
previos al primer `show_loaded` quedan referidos al arranque de la sesión.

Eventos filtrados (spam por tick, como ya hace la telemetría actual): `cue_progress`, `bus_level`.
El resto de `EventType` se loguean.

## File lifecycle

- Un archivo por sesión de OBS: `spectra-YYYYMMDD-HHMMSS.log`, creado al arrancar el plugin.
- Ubicación: `obs_module_config_path("logs")` (misma raíz de config que `settings.json`;
  `plugin_main.cpp:100`). Crear la subcarpeta con `std::filesystem::create_directories` antes de
  abrir, igual que se hace hoy para el dir de `settings.json` (`plugin_main.cpp:105`).
- `show_loaded` reinicia `t0` (ver regla de `rel`) y queda registrado como línea, delimitando el
  show dentro del archivo.
- Cierre ordenado siguiendo el contrato del `BridgeServer`: `shutdown()` (desuscribir del bus)
  ANTES de `g_engine.reset()`, y destrucción (join del escritor + cerrar archivo) DESPUÉS del join
  del engine — un evento in-flight (`events.h:71-72`) puede llegar tras el unsubscribe, y el logger
  debe seguir vivo para encolarlo.
- Sin retención automática en v1.

## Consumption

- Desarrollo: lectura directa del archivo (Read/Grep), sin CDP.
- En vivo / IA: el bridge ya emite estos eventos por SSE; el archivo es el registro persistente.
- Autores de plugins: formato estable y parseable.

- El `EventLogger` es C++ puro (sin OBS): no llama `obs_log` desde dentro. El reporte a `obs_log`
  (archivo abierto / deshabilitado) lo hace `plugin_main` mirando `active()` tras construirlo.
- Si el archivo no se puede abrir al arrancar, el logger degrada a no-op: no se suscribe al bus y
  no arranca el hilo escritor. `active()` devuelve `false` y `plugin_main` lo avisa a `obs_log`.
- `on_event` corre en el hilo del engine dentro de `emit()`: va envuelto en `try/catch(...)` y el
  `dump()` usa `error_handler_t::replace`, de modo que UTF-8 inválido en un nombre/mensaje se
  sustituye en vez de lanzar. Ninguna excepción escapa al motor (regla `diseno.md` §5).
- Un fallo de escritura en el hilo escritor no propaga excepción (el `ofstream` degrada a fail
  state sin lanzar); el escritor sigue drenando la cola sin afectar al resto.
- Escritura con flush por lote, para que un crash no pierda las últimas líneas.

## Testing

Suite de host, sin OBS ni Qt (el `EventLogger` es C++ puro):
- Inyectar eventos por un `EventBus` real y verificar las líneas JSONL escritas a un path temporal
  (tras drenar la cola / destruir el logger para forzar el flush+join).
- Filtrado de spam (`cue_progress`, `bus_level`).
- Enriquecimiento `cue_id` → número/nombre: llamar `refresh_index(show)` con un show de prueba y
  verificar que un evento con ese `cue_id` sale con `cue`/`name`.
- Regla de `rel`: eventos antes y después de un `show_loaded`.
- Degradado a no-op ante path inválido.
