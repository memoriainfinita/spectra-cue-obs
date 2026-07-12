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
- Un resolver `std::function<CueRef(const std::string& cue_id)>` que devuelve número y nombre de
  la cue (`CueRef` vacío si no existe). En producción captura el engine y lee `engine.show()`; en
  tests se mockea trivialmente. Ver Threading para por qué la resolución es segura.
- El path del archivo de log.

## Threading

Restricción dura (`engine_thread.h:15-16`): "EventBus listeners fire on this thread — subscribers
must hand off to their own thread and never block." La escritura a disco NO puede correr en el hilo
del engine (reloj ~5 ms de tiempo real).

Reparto:
- **En el callback del bus (hilo del engine)**: filtrar spam, resolver `cue_id` → número/nombre
  (lectura del show segura: mismo patrón que `BusManager`, que corre en el hilo del engine),
  capturar `t` (epoch ms) y calcular `rel`, formatear la línea JSONL completa (string). Todo O(n)
  barato, sin I/O.
- **Hand-off**: empujar el string ya formateado a una cola protegida por mutex + condition_variable
  y notificar. No bloquea.
- **Hilo escritor propio del `EventLogger`**: espera en la cola, escribe cada línea al archivo con
  flush. Aquí vive todo el I/O.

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
- Cierre ordenado en el unload de `plugin_main`, dentro del orden crítico (desuscribir del bus
  antes de destruir el bus/engine).
- Sin retención automática en v1.

## Consumption

- Desarrollo: lectura directa del archivo (Read/Grep), sin CDP.
- En vivo / IA: el bridge ya emite estos eventos por SSE; el archivo es el registro persistente.
- Autores de plugins: formato estable y parseable.

## Errors and robustness

- Si el archivo no se puede abrir al arrancar, el logger degrada a no-op (una sola advertencia a
  `obs_log`): la suscripción al bus no se realiza, o el callback retorna sin encolar. El log nunca
  puede tumbar el show (regla `diseno.md` §5: "el show nunca se detiene por un error").
- Un fallo de escritura en el hilo escritor no propaga excepción al engine ni al hilo Qt: se
  registra una vez y el escritor sigue drenando la cola (o para, sin afectar al resto).
- Escritura con flush por línea, para que un crash no pierda las últimas líneas.

## Testing

Suite de host, sin OBS ni Qt (el `EventLogger` es C++ puro):
- Inyectar eventos por un `EventBus` real y verificar las líneas JSONL escritas a un path temporal
  (tras drenar la cola / destruir el logger para forzar el flush+join).
- Filtrado de spam (`cue_progress`, `bus_level`).
- Enriquecimiento `cue_id` → número/nombre vía un resolver mockeado.
- Regla de `rel`: eventos antes y después de un `show_loaded`.
- Degradado a no-op ante path inválido.
