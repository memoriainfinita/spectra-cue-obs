---
created: 2026-07-06
plan: 3a
supersedes: none
---

# Plan 3a — Bridge + UI de ejecución (diseño)

Extiende `docs/diseno.md` §2 (bridge), §4 (UI), §5 (robustez), §6 (testing). Decisiones
tomadas en el brainstorming de sesión 11 (cuatro respuestas del usuario + diseño aprobado
por secciones).

## Descomposición del plan 3 (decisión del usuario)

Tres slices verticales, cada uno con su ciclo spec→plan→ejecución→smoke-test:

- **3a (este spec):** bridge real (token, comandos, eventos, snapshot) + shell de UI con
  transporte y cue list en vivo — ver y disparar.
- **3b:** edición — inspector por descriptores, alta/baja/orden de cues, undo/redo,
  open/save/new de show, indicador de modificado.
- **3c:** editor timeline + cart + relink de media.

## Alcance de 3a

- Bridge HTTP + SSE en el host, con token de sesión y sin CORS (diseño §2).
- UI servida por el bridge: transporte + cue list en vivo, teclado, resync.
- El arnés de smoke-test desaparece (servidor 42840, carga con wrap del playhead,
  `panel.html` de botones). Los hotkeys frontend GO/PANIC/PAUSE se quedan (feature real,
  diseño §7), pero re-cableados a comandos puros del engine: el toggle de pausa hoy usa un
  bool local del plugin (`plugin_main.cpp:48,68-74`) que desincroniza en cuanto la UI
  también pausa — el estado de pausa se deriva en el hilo del engine (o de los eventos
  `transport_paused/resumed`), nunca de estado del plugin. El GO hotkey deja de depender
  del wrap del arnés (tras open_show hay playhead en la primera cue; ver Protocolo).
- **Arranque en frío de verdad:** el plugin ya no auto-carga `test-show.spectra` (eso era
  arnés). OBS arranca sin show; la UI muestra estado vacío ("No show loaded" + Open). El
  show empaquetado se queda como fixture de tests y para el smoke-test, que lo abre por el
  diálogo. Coherente con "un show abre siempre en frío" (diseño §3).
- Fuera de alcance: toda edición y save (3b), timeline y cart (3c), control externo por
  puerto conocido (plan 4). `AppSettings` sigue con defaults hardcodeados
  (`plugin_main.cpp:139`): el bridge no necesita settings (puerto efímero) y su carga
  desde el config dir de OBS entra en 3b con la edición.

## Arquitectura del bridge

Dos capas en `host/`, mismo patrón que la costura `ObsBackend` (lógica testeable sin
framework, transporte fino):

- **Capa de protocolo (C++ puro, sin Qt/OBS, con tests automáticos):** parseo y enrutado
  de peticiones (`ruta+headers+body → comando validado`), verificación de token,
  serialización de eventos a frames SSE, composición del snapshot. Se testea contra un
  `Engine` real con reloj falso, como el resto del host.
- **Capa de transporte (Qt, fina, a smoke-test):** `QTcpServer` (patrón validado en PoC y
  arnés; Qt6Network ya enlazada en el target, `host/CMakeLists.txt:49,72`). Cuatro
  responsabilidades: servir los estáticos de la UI (`GET /`), recibir comandos
  (`POST /api/cmd`), responder el snapshot (`GET /api/snapshot`), mantener el stream SSE
  (`GET /api/events`). Sin lógica propia: parsea, delega en la capa de protocolo, escribe
  la respuesta. Los comandos se postean a la cola del `EngineThread` (una sola cola, sin
  carreras, diseño §5). El parseo HTTP bufferiza por socket hasta tener la petición
  completa (`readyRead` entrega fragmentos; el `readAll`+`startsWith` del arnés no vale
  para POST con body): headers hasta el doble CRLF, body hasta `Content-Length`, con el
  límite de tamaño de body ya citado en Seguridad.

### Cruce de hilos (reglas duras)

- **Peticiones con respuesta del engine** (snapshot, resultado de open_show):
  `EngineThread::post` es fire-and-forget (`engine_thread.h:22`), así que el transporte
  postea una lambda que compone el JSON **en el hilo del engine** y entrega el resultado
  de vuelta al hilo del servidor vía `QMetaObject::invokeMethod` (queued) para completar
  el socket HTTP que quedó abierto. Guardia de vida del socket (`QPointer`): si el cliente
  se fue mientras tanto, se descarta sin tocar memoria muerta.
- **SSE:** los listeners del `EventBus` corren en el hilo del engine y no deben bloquear
  (`events.h:61-64`); `QTcpSocket` no es thread-safe entre hilos. El listener del bridge
  re-postea cada evento al hilo del servidor (queued connection) y solo ahí se escribe al
  socket. Nunca se toca un socket desde el hilo del engine.
- **Clientes SSE concurrentes:** N clientes con broadcast a todos. Un reload del dock
  solapa la conexión vieja y la nueva (CEF no desmonta al instante); la vieja muere sola
  al detectarse la desconexión. Sin clientes, los eventos se descartan.

### Seguridad (cierra el hueco declarado en diseño §2)

- La UI se sirve desde el propio bridge → **mismo origen** que comandos y SSE. Ningún
  header CORS: una página ajena no puede leer respuestas ni pasar un preflight.
- **Token de sesión:** aleatorio por arranque (generador criptográfico), inyectado en el
  `index.html` servido. Los `POST` lo llevan en header `X-Spectra-Token`; el SSE por query
  param (`EventSource` no admite headers). Sin token válido → 403. Cubre el vector
  restante: POST sin preflight (formulario `text/plain`) desde una página local ajena.
- **Puerto efímero:** bind a puerto 0, el SO asigna. Sin colisiones y sin superficie fija;
  el dock CEF recibe la URL construida en runtime. El acceso externo con puerto estable y
  auth propia es del plan 4.
- Validación del header `Host` = `127.0.0.1[:puerto]` (anti DNS-rebinding, mismo
  endurecimiento que obs-websocket). Listen solo en `QHostAddress::LocalHost`.
- **Estáticos sin path traversal:** la ruta pedida se normaliza y se confina a la raíz
  servida (`ui/`); cualquier componente `..` o ruta que resuelva fuera → 404. MIME
  correcto por extensión (`.mjs`/`.js` → `text/javascript`: los módulos ES lo exigen,
  `.html`, `.css`, `.json`).

## Protocolo (superficie de 3a)

Decisión del usuario: el protocolo expone solo lo que la UI de 3a consume; la edición
entra en 3b con su UI. Todo JSON.

### Comandos — `POST /api/cmd`, body `{"cmd": "...", ...args}`

Respuesta: `{"ok": true}` o `{"ok": false, "error": "..."}`. **`ok: true` significa
aceptado y encolado, no ejecutado**: los resultados llegan solo como eventos (la UI nunca
asume éxito; single source of truth = core). Excepción: `open_show` responde tras conocer
el resultado de la carga (ver abajo). Mapeo directo a la API del `Engine`
(`engine.h:55-69`):

| Comando | Args | Engine | Consumidor en UI |
|---------|------|--------|------------------|
| `go` | — | `go()` | botón GO / espacio |
| `panic` | — | `panic()` | botón Panic / Escape |
| `pause` / `resume` | — | `pause_all()` / `resume_all()` | toggle pausa global |
| `select` | `cue_id` | `select(id)` | click en fila |
| `stop_cue` | `cue_id` | `stop(id)` | stop de cue concreta |
| `preview_cue` | `cue_id` | `preview(id)` | disparo fuera de secuencia |
| `open_show` | `path` opcional | `load_show` tras `spectra::load_show(path)` | abrir show |

`open_show`: sin `path`, el transporte abre `QFileDialog` nativo (validado en PoC ronda 2)
en el hilo de UI de Qt (`QMetaObject::invokeMethod` al main thread), nunca en el hilo del
engine. La respuesta HTTP se completa cuando se conoce el resultado de la carga (mecanismo
de cruce de hilos de arriba): archivo inválido → `{"ok": false, "error": ...}` visible en
la UI, no solo una línea de log. Diálogo cancelado → `{"ok": false, "error": "cancelled"}`.
Tras cargar con éxito, el handler coloca el playhead en la **primera cue de la lista
activa** (decisión del usuario, conducta QLab: abrir y GO dispara la primera; el show file
sigue sin guardar playhead, diseño §3).

Comando desconocido o args malformados → `{"ok": false}` + log; ninguna excepción sale de
la capa de protocolo (diseño §5).

### Eventos — `GET /api/events` (SSE)

Reemisión del `EventBus` del core: los 14 `EventType` de `events.h:14-29`, cada uno como
`data: {json}\n\n` con `id:` secuencial y campos `type`, `cue_id`, `list_id`, `message`,
`progress`, `position`, `time` (los que apliquen; `list_id` es imprescindible para aplicar
`playhead_moved` con playheads por lista, `events.h:54`, `engine.cpp:40,54`).
`cue_progress` con throttle ~10 Hz por cue (la UI no necesita más; el dock no se satura).

### Snapshot — `GET /api/snapshot` (con token)

Es una lectura y es el primer paso del ciclo de (re)conexión, así que va como GET propio,
fuera del envelope de comandos.

`EngineSnapshot` (`engine.h:34-40`) lleva solo estado vivo; la UI necesita también el
contenido. La capa de protocolo compone:

- `show`: el show serializado (mismo schema que el show file, reusa la serialización de
  `show_io`).
- `live`, `playheads`, `active_list_id`, `broken`, `transport_paused`: de `EngineSnapshot`.
- `durations`: mapa cue_id → ms efectivos vía `Engine::cue_duration` (`engine.h:88`), para
  la columna de duración (cierra el pendiente "duración mostrada" del checklist de audio).
  Coste: `cue_duration` acaba en `probe_duration` (`engine.cpp:306-312` →
  `duration_of` del cue-type), que crea una source ffmpeg de sondeo **síncrona en el hilo
  del engine** por archivo (`real_obs_backend.cpp`). Para que el snapshot no cree N sources
  por reconexión, `RealObsBackend` cachea `probe_duration` por ruta (mapa file → Ms; el
  `FakeObsBackend` ya es una `probe_table`). Sin invalidación en 3a: la media no cambia
  bajo un show cargado (relink es 3c).

Resync — orden obligatorio para no perder eventos: (1) conectar el `EventSource`,
(2) pedir el snapshot, (3) aplicar los eventos que hayan llegado desde (1). Un evento
anterior al snapshot puede re-aplicarse: los eventos son estados absolutos
(started/stopped/playhead en X), no incrementos, así que re-aplicarlos es idempotente.
`EventSource` reconecta solo; la UI repite el ciclo. `Last-Event-ID` se ignora: no hay
replay de eventos en el servidor, la reconexión resincroniza siempre por snapshot (los
`id:` secuenciales son informativos/debug).

## UI de 3a

Estáticos en `host/data/ui/` servidos por el bridge (raíz servida =
`obs_module_file("ui")`). Preact + htm vendorizados (dos archivos MIT, ~15 KB) en
`host/data/ui/vendor/` con sus licencias al lado — tienen que vivir bajo `data/` porque el
despliegue es copiar `data\` a `%ProgramData%` y `obs_module_file` solo resuelve dentro
del data dir (no hay install step en CMake); mismo espíritu que nlohmann/json y Catch2 en
el core; MIT es compatible con GPL-3.0. Sin
node ni build step: editar y recargar el dock. Módulos ES: funcionan porque la página va
por `http://127.0.0.1`, no por `file://` (Chromium bloquea módulos en `file://`).

- **Estado:** un único store = snapshot + eventos aplicados encima. Los componentes leen
  del store y postean comandos. Cero lógica de show en la UI (diseño §4); lo que se
  calcula, lo calcula el core y viaja por el bridge.
- **Cue list (vista principal):** tabla QLab — número, nombre, target, pre-wait, duración,
  post-wait, next action. Playhead visible ("standing by"), por fila: barra de progreso
  (`cue_progress`), badges armed/broken, groups plegables en árbol (solo lectura; su
  edición es 3b/3c).
- **Transporte (barra fija):** GO, Panic, pausa global, nombre del show cargado, botón
  Open, indicador de conexión (SSE caído → banner "reconnecting", se quita al
  resincronizar). El indicador de modificado llega en 3b.
- **Teclado (diseño §4):** espacio = GO, Escape = Panic, flechas = mover selección
  (postea `select`). Hardcodeado en 3a; asignable después.
- **i18n:** inglés base, todo string por `strings.json` (decisión sesión 3).
- La UI nunca asume éxito: pinta cuando llega el evento, no al postear el comando (single
  source of truth = core).

El dock CEF pasa a cargar `http://127.0.0.1:<puerto>/` en vez del `panel.html` por
`file://`.

## Robustez (diseño §5, aplicado a 3a)

- Dock muerto o recargado → el motor ni se entera; al volver, snapshot + eventos.
- Bridge sin cliente SSE → los eventos se descartan (no hay cola infinita); el snapshot
  reconstruye todo al conectar.
- El servidor no confía en el cliente: token, Host check, comandos validados, límite de
  tamaño de body.
- Orden de shutdown en `obs_module_unload`: cerrar el servidor **antes** de parar el
  `EngineThread` (el actual ya lo hace en ese orden) — con sockets held-open esperando
  snapshot/open_show y `invokeMethod` en cola, el orden inverso escribiría en Qt muerto.
  El guard `QPointer` cubre los sockets que mueran entre medias.

## Testing (diseño §6)

- **Automático (suite del host, sin Qt/OBS/CEF):** capa de protocolo — parseo y enrutado
  de cada comando (incluidos malformados y sin token → rechazo), frames SSE (formato, ids
  secuenciales, throttle de progreso), snapshot completo y estable contra un `Engine` real
  con reloj falso.
- **UI en navegador normal:** contra un servidor simulado con el mismo protocolo y datos
  de prueba; sin test automático de UI en 3a — la validación es el smoke-test.
- **Smoke-test (OBS real), checklist:** dock carga la UI servida (puerto efímero en log);
  arranque en frío con estado vacío; Open con diálogo nativo carga el show empaquetado →
  3 cues visibles con duraciones y playhead en la primera; GO/Panic/pausa desde botones y
  teclado; progreso en vivo por fila; matar/recargar el dock con el show sonando → el
  show sigue y la UI resincroniza (regla §5); `curl` sin token → 403 y `GET /../` → 404;
  segundo snapshot no re-sondea duraciones (cache, sin sources `spectra_probe` nuevas en
  log); cierre de OBS limpio.
