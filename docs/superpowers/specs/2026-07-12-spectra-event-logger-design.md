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

Componente nuevo en el host, `EventLogger`. Se suscribe al message bus (`g_bus`) igual que el
suscriptor de telemetría actual. No toca el core ni el engine. Resuelve `cue_id` → número/nombre
vía el registry/sesión disponible en el host.

Sustituye el bloque de telemetría inline de `plugin_main.cpp:140-148`. La telemetría a `obs_log`
se conserva reducida: solo `cue_error`/`cue_broken` siguen como breadcrumb en el log de OBS; el
detalle completo va al archivo propio.

## Format: JSONL

Una línea por evento, un objeto JSON por línea. Campos base:

| Campo | Significado |
|-------|-------------|
| `t`    | epoch ms (marca absoluta) |
| `rel`  | ms desde el último `show_loaded` (0 al cargar; reinicia por show) |
| `ev`   | nombre del evento (`event_type_name`) |
| `cue`  | número de cue resuelto por el registry (ausente si no aplica) |
| `name` | nombre de la cue (ausente si no aplica) |
| `msg`  | el `message` del evento cuando lo trae (errores, broken) |

Ejemplo:

```json
{"t":1720800123456,"rel":4820,"ev":"cue_started","cue":"3","name":"Intro music"}
```

Eventos filtrados (spam por tick, como ya hace la telemetría actual): `cue_progress`, `bus_level`.
El resto de `EventType` se loguean.

## File lifecycle

- Un archivo por sesión de OBS: `spectra-YYYYMMDD-HHMMSS.log`, creado al arrancar el plugin.
- Ubicación: subcarpeta `logs\` dentro de la carpeta de config del plugin (misma raíz que
  `settings.json`).
- `show_loaded` marca cada show dentro del archivo y reinicia `rel`.
- Cierre ordenado en unload (flush + cierre), integrado en el orden crítico del unload de
  `plugin_main`.
- Sin retención automática en v1.

## Consumption

- Desarrollo: lectura directa del archivo (Read/Grep), sin CDP.
- En vivo / IA: el bridge ya emite estos eventos por SSE; el archivo es el registro persistente.
- Autores de plugins: formato estable y parseable.

## Errors and robustness

- Si el archivo no se puede abrir o escribir, el logger degrada a no-op silencioso (una sola
  advertencia a `obs_log`). El log nunca puede tumbar el show (regla `diseno.md` §5: "el show
  nunca se detiene por un error").
- Escritura append + flush por línea, para que un crash no pierda las últimas líneas.

## Testing

Suite de host, sin OBS:
- Inyectar eventos por el bus y verificar las líneas JSONL escritas a un path temporal.
- Filtrado de spam (`cue_progress`, `bus_level`).
- Enriquecimiento `cue_id` → número/nombre.
- Reinicio de `rel` en `show_loaded`.
- Degradado a no-op ante path inválido.
