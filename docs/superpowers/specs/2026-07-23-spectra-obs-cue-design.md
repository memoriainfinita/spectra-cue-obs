---
created: 2026-07-23
status: design
topic: OBS cue — cue-type que controla objetos de OBS
origen: brainstorming sesión 62 (punto 1 del plan replanteado)
---

# OBS cue — diseño

## Origen y replanteo del alcance

- Punto 1 del plan (sesión 62) empezó como tres cue-types de source: Camera / Text / Mic.
- Descartados **Camera** y **Text**: OBS los hace nativos y mejor (conmutación de escenas y
  sources es su trabajo). Recrear el source = duplicar OBS = slop. Decisión: se montan en OBS y
  spectra los muestra/oculta.
- **Mic** aparcado: su único valor distinto era enrutar entrada viva a los buses de spectra (OBS no
  lo hace); naturaleza de source vivo, no de control. Fuera de este spec; se retoma solo ante
  necesidad real.
- Reemplazo: **una cue-type nueva que controla objetos de OBS** en vez de recrearlos. Spectra es
  plugin nativo → llama a la frontend API de libobs **directamente**, sin obs-websocket ni protocolo.
- Línea de diseño acordada: **OBS posee la composición (escenas, sources, cámaras, filtros); spectra
  las secuencia y dispara.**

## Identidad y ciclo de vida

- Cue-type nueva, id `obs`. Metadata-only, **instantánea**.
- En GO ejecuta su acción y termina al momento: dispara `on_finished` de inmediato (auto-follow y
  auto-continue funcionan). `duration()` = 0.
- Sin estado persistente propio: sin pause/resume/seek/fade/devamp.
- Gemela de la cue `control`, pero el target es un **objeto de OBS**, no otra cue de spectra.

## Acciones (v1)

Enum de acción + campos condicionales por `show_when` (mismo mecanismo que la cue `control`).
Verbos explícitos, no un toggle booleano (se lee claro en la cuelist; el icono lo refleja).

| Acción | Target |
|---|---|
| Cambiar escena de programa | escena |
| Mostrar source | escena (o "(escena actual)") + source de esa escena |
| Ocultar source | escena (o "(escena actual)") + source de esa escena |
| Mute source | source de audio |
| Unmute source | source de audio |
| Activar filtro | source + filtro de ese source |
| Desactivar filtro | source + filtro de ese source |
| Transición (modo estudio) | escena a preview + disparar |
| Grabación start | — |
| Grabación stop | — |
| Streaming start | — |
| Streaming stop | — |
| Disparar hotkey (escotilla) | hotkey (el inspector muestra el nombre legible; se guarda el id de registro del hotkey) |

Criterio: modelar explícitas las acciones comunes (buena UX con desplegables) y una acción genérica
"escotilla" (disparar hotkey por nombre) para la cola larga sin modelarla — OBS y sus plugins
exponen casi todo como hotkey.

Target de mostrar/ocultar = (escena, source) porque un source puede estar en varias escenas; opción
"(escena actual)" para no fijar la escena.

## Diferido (segunda ola, fuera de este spec)

- Editar transform de un source (mover/escalar una PiP en vivo) — necesita más diseño (absoluto vs
  relativo).
- Set de volumen a un nivel / con rampa.
- Set de la transición activa y su duración.
- Refrescar browser source, virtual cam explícita, replay buffer, screenshot.

## Infraestructura nueva: enumeración

El grueso del trabajo. Hoy el seam `ObsBackend` solo crea sources (media/imagen); no consulta ni
controla el entorno de OBS.

- **Seam `ObsBackend`** gana:
  - Consultas: listar escenas, listar sources de una escena (scene items), listar sources de audio,
    listar filtros de un source, listar hotkeys.
  - Setters: set escena de programa, set visibilidad de un scene item, set mute de un source, set
    enabled de un filtro, disparar transición a una preview, grabación start/stop, streaming
    start/stop, disparar hotkey por id.
  - El fake backend los implementa con listas enlatadas + registro de llamadas para los tests.
- **Bridge**: query nueva `obs_environment` que devuelve escenas/sources/filtros/hotkeys **actuales**.
  No va en el snapshot: es dato de **edición**, cambia por su cuenta y puede ser grande. El inspector
  la pide al seleccionar/editar una OBS cue.
- **Inspector**: desplegable de acción + desplegables de target condicionales, poblados desde
  `obs_environment`, con **`dropdown.js`** (no `<select>` nativo — regla sesión 33: el select nativo
  corrompe el commit de Preact en el CEF).

## Validación y estado broken

- `validate()` resuelve los nombres del target contra el OBS actual (escena/source/filtro existen).
  Falta → cue **broken** (mismo patrón que un archivo de media ausente), registrado en el EventLogger.
- Acciones sin target (grabación/streaming) siempre válidas.
- Si el target desaparece entre edición y GO: warning al log y **no-op**, sin tumbar el show.

## Testing

- **Core**: registro del cue-type, descriptor, `validate` contra un entorno OBS fake.
- **Host**: cada acción llama al método correcto del backend con el target correcto (el fake graba
  llamadas); broken cuando falta el target.
- **Node/UI + sonda CDP offline**: campos condicionales correctos por acción, desplegables poblados
  desde la query, `dropdown.js` (no select nativo). Se extiende `dev_server` con la query
  `obs_environment` y el eco de la acción a `/api/lastpost`.
