---
created: 2026-07-23
status: design
topic: OBS cue — cue-type que controla objetos de OBS
origen: brainstorming sesión 62 (punto 1 del plan replanteado) + gap-check contra el código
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

- Cue-type nueva, id `obs`. Instantánea.
- **No es interceptada por el engine.** La cue `control` sí lo es (`control_cue.cpp:44` devuelve
  `nullptr`; el engine la special-casea porque actúa sobre otras cues de spectra). La OBS cue actúa
  sobre OBS, y **el engine no debe saber de OBS**: por eso es un cue-type normal con un `CueInstance`
  real. En `start()` invoca la acción del backend y dispara `on_finished` al momento; `duration()` = 0.
  Sin `pause`/`resume`/`seek`/`fade`/`devamp`/`update`.
- `create_instance` solo construye la instancia. Es `start()` quien marshalla la acción al hilo de UI
  (ver **Hilos**) y dispara `on_finished` de inmediato tras encolar (efecto colateral casi
  instantáneo; no se espera a la tarea de UI), así auto-follow/auto-continue encadenan sin latencia.

## Acciones (v1)

Enum de acción + campos condicionales por `show_when` (mismo mecanismo que la cue `control`).
Verbos explícitos, no un toggle booleano (se lee claro en la cuelist; el icono lo refleja).

| Acción | `action` | Target (params) |
|---|---|---|
| Cambiar escena de programa | `set_scene` | `scene` |
| Mostrar source | `show_source` | `scene` (o "(escena actual)") + `source` |
| Ocultar source | `hide_source` | `scene` (o "(escena actual)") + `source` |
| Mute source | `mute` | `source` (de audio) |
| Unmute source | `unmute` | `source` (de audio) |
| Activar filtro | `enable_filter` | `source` + `filter` |
| Desactivar filtro | `disable_filter` | `source` + `filter` |
| Transición (modo estudio) | `transition` | `scene` a preview |
| Grabación start | `rec_start` | — |
| Grabación stop | `rec_stop` | — |
| Streaming start | `stream_start` | — |
| Streaming stop | `stream_stop` | — |
| Disparar hotkey (escotilla) | `trigger_hotkey` | `hotkey` = nombre de registro estable (UI muestra el nombre legible) |

Criterio: modelar explícitas las acciones comunes (buena UX con desplegables) y una acción genérica
"escotilla" (disparar hotkey) para la cola larga sin modelarla — OBS y sus plugins exponen casi todo
como hotkey.

Semántica de casos límite:
- **`show_source`/`hide_source`** targetean (escena, source) porque un source puede estar en varias
  escenas. `scene` = "(escena actual)" se resuelve **en tiempo de disparo** (la escena de programa al
  hacer GO), no en edición.
- **`transition`** requiere **modo estudio activo**; si no lo está → no-op + warning al log. Usa la
  transición activa (fijar la transición activa está diferido).
- **Grabación/streaming** son **idempotentes**: start con la salida ya activa → no-op; stop con la
  salida inactiva → no-op.
- **Identidad del scene item**: se resuelve por nombre de source a la **primera coincidencia** en la
  escena, buscando dentro de grupos recursivamente. Se guarda (nombre de escena, nombre de source),
  no el id de scene item (no estable entre recargas). Limitación aceptada: un source repetido en la
  misma escena → actúa sobre la primera instancia.
- **`trigger_hotkey`**: se guarda el **nombre de registro estable** (`obs_hotkey_get_name`), no el
  `obs_hotkey_id` (handle de sesión, no sobrevive a la recarga). Se resuelve nombre→id **en disparo**;
  primera coincidencia si hay nombres duplicados (algunos hotkeys son parametrizados).

## Modelo de datos

- Todo vive en los **params** de la cue (JSON): `action` (obligatorio) + las claves de target que la
  acción use (`scene`, `source`, `filter`, `hotkey_id`). `cue.target` **no se usa** (a diferencia de
  la control cue, que lo usa para la cue objetivo).
- `default_params()`: `action` = `set_scene`, sin `scene` (el usuario la elige en el inspector).

## Campos del inspector: kinds dinámicos y dependientes

El descriptor C++ es estático y sus enums son fijos (`control_cue.cpp:12`). Los valores de
escena/source/filtro/hotkey son **dinámicos** (vienen de OBS vivo) y algunos **dependientes** (la
lista de sources depende de la escena elegida; los filtros del source elegido). Infraestructura nueva
de inspector:

- **Kinds nuevos** de `PropertySpec`: `obs_scene`, `obs_source`, `obs_filter`, `obs_hotkey`. El
  inspector los reconoce y puebla sus opciones desde `obs_environment` (no desde `extra.values`).
- **Dependencia** declarada en `extra`: `obs_source` lleva `{"depends_on": "scene"}` (filtra los
  sources por la escena elegida en el campo `scene`); `obs_filter` lleva `{"depends_on": "source"}`.
  El inspector reevalúa las opciones del campo dependiente cuando cambia el campo del que depende, y
  también **al cargar** la cue (puebla el hijo desde el valor **guardado** del padre, no solo al
  cambiarlo).
- **Valor obsoleto**: si al cambiar el padre el valor guardado del hijo ya no existe entre las
  opciones, se **conserva** (no se autolimpia — un cambio transitorio de OBS no debe borrar el target
  del usuario) y se muestra como **ausente** vía el chequeo blando de existencia (ver Validación).
- Render con **`dropdown.js`** (no `<select>` nativo — regla sesión 33: el select nativo corrompe el
  commit de Preact en el CEF).

## Infraestructura de enumeración

Hoy el seam `ObsBackend` solo crea sources (media/imagen); no consulta ni controla el entorno de OBS.

- **Seam `ObsBackend`** gana:
  - Consultas: listar escenas, listar sources de una escena (recursivo por grupos), listar sources de
    audio (= sources con el flag `OBS_SOURCE_AUDIO`), listar filtros de un source, listar hotkeys
    (nombre legible vía `obs_hotkey_get_description`, más el nombre de registro estable que se guarda).
  - Setters: set escena de programa, set visibilidad de un scene item, set mute de un source, set
    enabled de un filtro, disparar transición, grabación start/stop, streaming start/stop, disparar
    hotkey por nombre de registro.
  - El fake backend los implementa con listas enlatadas + registro de llamadas para los tests.
- **Filtrado de objetos internos de spectra**: la enumeración **excluye** los wrappers privados de
  spectra (escenas privadas + sources de media/imagen en canales altos) **y los buses de spectra**
  (sources de audio en canales altos): que una OBS cue no pueda mutear redundantemente un bus de
  spectra. El usuario nunca ve ni targetea la fontanería interna.
- **Bridge**: ruta **GET** `obs_environment` que devuelve escenas/sources/filtros/hotkeys **actuales**
  como JSON — mismo patrón que la ruta del snapshot y `/api/media` (el bridge ya sirve GET→JSON, no
  hace falta mecanismo nuevo). No va en el snapshot: es dato de **edición**, cambia por su cuenta y
  puede ser grande. El inspector la pide al seleccionar/editar una OBS cue, más un **botón de
  refresco** en el inspector (OBS cambia mientras el inspector está abierto → un fetch único queda
  obsoleto).

## Hilos

- **Consultas** (construir `obs_environment`): se ejecutan en el hilo del bridge con
  `obs_frontend_get_scenes` / `obs_enum_sources` etc., que son ref-counted y seguros desde cualquier
  hilo.
- **Setters** (las acciones): la frontend API (`obs_frontend_set_current_scene`, recording/streaming
  start/stop, transición) debe correr en el **hilo de UI**. Hoy no hay ningún `obs_queue_task` en el
  código y las cues disparan en el hilo del engine. La acción se marshalla con
  `obs_queue_task(OBS_TASK_UI, …)`. El fake backend ejecuta la acción en línea (sin marshalling).
- **Vida de la tarea encolada (corrección).** La OBS cue es instantánea: `start()` encola la tarea de
  UI, dispara `on_finished` (seguro: el engine lo envuelve en `marshal_`, `engine.cpp:210`, así que se
  postea, no re-entra) y la instancia **se destruye** enseguida. La tarea de UI corre **después**,
  cuando la instancia ya no existe → debe capturar **solo** los strings de target resueltos + el
  puntero al backend (singleton de vida larga), **nunca** la instancia ni sus callbacks. Corolario:
  `cb.on_error` es inservible para la acción asíncrona (la instancia ya no está); los errores de la
  acción van al **EventLogger** directamente.

## Validación y estado

- `validate()` (contrato core, llamado en carga y arm) es **estructural**: comprueba que los params
  obligatorios de la acción elegida estén presentes (`set_scene` necesita `scene`; `enable_filter`
  necesita `source`+`filter`; grabación/streaming no necesitan nada). No enumera OBS → seguro en el
  hilo de carga aunque OBS no esté del todo listo al arrancar (hueco de readiness evitado).
- La **existencia** del objeto nombrado (que la escena/source/filtro exista en OBS) es **blanda**, no
  rompe la carga del show (los objetos de OBS cambian legítimamente): se comprueba contra
  `obs_environment` **en edición** (el inspector marca el target ausente) y **en disparo** (si el
  target no está → no-op + warning al EventLogger). Diferencia deliberada con las cues de media, cuyo
  archivo ausente sí marca broken duro.

## Icono y alta en la paleta

- `cue_icons.mjs` (s55) mapea icono por cue-type. La OBS cue gana un icono base (Lucide inline,
  `stroke=currentColor`). `iconForCue` conmuta por `action` donde es barato (mostrar/ocultar/mute/
  escena/grabación/…), con fallback al icono base.
- Alta en la **paleta arrastrable** del toolbar (s55): un icono más para añadir la OBS cue por click
  o arrastre a la posición soltada.
- **Columna Target** de la cuelist: resumen según la acción (p.ej. "Main" para `set_scene`,
  "Cam1 @ EscenaA" para `show_source`, "—" para grabación/streaming).

## Diferido (segunda ola, fuera de este spec)

- Editar transform de un source (mover/escalar una PiP en vivo) — necesita más diseño (absoluto vs
  relativo).
- Set de volumen a un nivel / con rampa.
- Set de la transición activa y su duración.
- Refrescar browser source, virtual cam explícita, replay buffer, screenshot.

## Testing

- **Core**: registro del cue-type, descriptor con los kinds nuevos, `validate` estructural por acción
  (params obligatorios presentes/ausentes).
- **Host**: cada acción llama al método correcto del backend con el target correcto (el fake graba
  llamadas); idempotencia de grabación/streaming; resolución de scene item por primera coincidencia
  (incluida dentro de grupo); transición no-op sin modo estudio.
- **Node/UI**: kinds `obs_*` poblados desde un `obs_environment` fake; dependencia escena→source y
  source→filtro (cambiar el campo padre reevalúa el hijo); campos condicionales por acción;
  `dropdown.js` (no select nativo); icono por acción; alta en la paleta.
- **Sonda CDP offline**: se extiende `dev_server` con la ruta GET `obs_environment` (entorno enlatado)
  y el eco de la acción + target a `/api/lastpost`.
- **Persistencia (a verificar, no asumir)**: comprobar que los params de la OBS cue serializan
  genéricos en `show_io` sin cambio (un cue-type nuevo no debería tocar el guardado); si no lo hacen,
  el plan lo recoge.
