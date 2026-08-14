---
created: 2026-08-03
revised: 2026-08-08 (sesión 90) — auditada la fase 6 contra el código en `7ac4402` (fases 1-5b ejecutadas), dos pasadas, 22 huecos; ver marcas [s90] y "Revisión 2026-08-08". Antes: 2026-08-07 (sesión 88) — fase 5 ejecutada, marcas [s88]; 2026-08-06 (sesión 87) — auditada la fase 5, marcas [s87]
status: diseño; fases 1-5b ejecutadas (s83-s89); queda la 6
responde-a: TODO "Sistema de plugins v1" (petición s34); punto 6 del plan de trabajo s62
origen: decisiones del usuario en la sesión 83 + `docs/superpowers/specs/2026-07-27-spectra-plugin-extensibility-design.md` (revisado s83) + código en `26da3a4`
alcance: nivel JS + capacidades del host. El nivel nativo (ABI) tiene spec propia, pendiente
---

# Sistema de plugins de spectra — nivel JS y capacidades del host

## Estado de ejecución

| Fase | Estado |
|---|---|
| 1 — Manifiesto, escaneo, `enabled_plugins`, rutas y comandos | **HECHA** s83 (`07a6fe7`…`f7d074e`), verificada en OBS real |
| 2 — Host de extensión del panel | **HECHA** s84 (`9910132`…`5282d1f`), smoke en vivo OK |
| 3 — Huecos de UI, pantalla de plugins, modo seguro | **HECHA** s85 (`3b08a34`…`d7e5e9f`), sonda 24/24 y smoke 15/15 con dos paneles |
| 4 — Registro de capacidades, `push_plugin_event`, capacidades existentes | **HECHA** s86 (`cab5cf7`…`17b3c52`), sonda 16/16 y smoke 21/21 |
| 5 — Capacidades nuevas (`udp`, `tcp`, `fs`, `process`) | **HECHA** s88 (`3e7b9b9`…`8b785a6`), sonda 19/19 y smoke en vivo 35/35 |
| 5b — `serial` | **HECHA** s89 (`c51b63c`…`ffa7dc6`), sonda 8/8 con 7 de 8 en negativo. **Sin smoke en vivo**: TODO propio |
| 6 — Ejes declarativos, plugin de referencia, documentación | Auditada s90 (ver revisión); en curso |

## Revisión 2026-08-08 (sesión 90): auditoría de la fase 6 contra el código de la fase 5b

Auditoría por escenarios de lo que este spec dice sobre los ejes declarativos, el plugin de
referencia y la documentación, contra el árbol en `7ac4402`. Dos pasadas: la primera sobre las
superficies, la segunda recorriendo el ciclo de vida de una declaración de punta a punta. Las
correcciones van marcadas en su sección con **[s90]**.

### Primera pasada: superficies

| # | Corrección | Sección afectada | Efecto |
|---|---|---|---|
| 1 | Una declaración la hace un panel y tiene que sobrevivirlo; el modelo (cliente, plugin, ref) no tiene ese eje | Propiedad de recursos | La capacidad `declare` honra **solo** el eje de plugin |
| 2 | Dos paneles con el mismo plugin declararían dos veces, y `dispatch_trigger` aplica cada binding que casa | Objeto de contexto | Indexadas por (plugin, id), última escritura gana |
| 3 | `declareDestination` no tiene caso de uso que sobreviva al examen | Objeto de contexto | Se retira; entra `declareFeedback` |
| 4 | La declaración se escribe en el hilo Qt y se lee en el del motor | Hilos | Validar en Qt, aplicar por `post` |
| 5 | Un trigger declarado no puede llamar al JS del plugin | Frontera panel/show | Límite escrito; catálogo de acciones existente |
| 6 | `FeedbackDriver::last_` se indexa por id de binding | Objeto de contexto | Espaciado `<plugin>:<id>` |
| 7 | El JS solo corre en el panel: no hay declaración hasta que se abre uno | Frontera panel/show | Límite escrito |
| 8 | `ctx.store` nunca se construyó; la fase 4 lo dejó en `ctx.capability('store')` | Objeto de contexto | Azúcar de dos líneas en la fase 6 |
| 9 | `documentation/plugin-api.md` no falta: desinforma | Documentación | Reescritura, no ampliación |
| 10 | El manual no menciona los plugins en ninguna de sus 10 páginas | Documentación | Página de operador |
| 11 | El plugin de referencia no tiene casa en el repo ni paso de instalación | Plugin de referencia | Ubicación y receta |

### Segunda pasada: el ciclo de vida de una declaración

| # | Corrección | Sección afectada | Efecto |
|---|---|---|---|
| 12 | `open_show` deja colgada una declaración cuya acción nombra un `cue_id` | Frontera panel/show | No se borran; límite escrito |
| 13 | `FeedbackBinding` no se puede reutilizar tal cual | Objeto de contexto | Struct propio del host; se reutiliza `FeedbackState` |
| 14 | Nada valida `TriggerSource.kind` ni `TriggerAction.kind`: la declaración mala queda muerta en silencio | Objeto de contexto | Validar y contestar `bad_args` |
| 15 | Sin tope de declaraciones, y se recorren todas por mensaje entrante en el hilo del motor | Objeto de contexto | Tope por plugin con `too_large` |
| 16 | `show_loaded` resetea `last_` y `reevaluate` solo recorre `show().feedback` | Objeto de contexto | Recorrer las dos colecciones |
| 17 | El modo seguro no apaga una declaración viva | Manifiesto y ciclo de vida | Lo que la apaga es desactivar el plugin |
| 18 | `declare` y la puerta de loopback | Puerta de loopback | **No** entra en la allow-list |
| 19 | El borrado al desactivar es asíncrono respecto al motor | Hilos | Ventana de un `post`; escrita |
| 20 | El plugin de referencia no puede ejemplificar el eje declarativo | Plugin de referencia | Se documenta, no se ejemplifica |
| 21 | `control-api.md` dice que el dispatch de `plugin_call` no está construido | Documentación | Falso desde s86 |
| 22 | `manual/03-interface.md` lista solo Network en el bloque Application | Documentación | Falta Plugins, que existe desde s85 |

**Decisiones del usuario en la sesión 90:**

| Decisión | Elegido |
|---|---|
| Eje declarativo | `declareTrigger` + `declareFeedback`. `declareDestination` se cae |
| Qué capacidades existen (pregunta aplazada a esta fase) | Se **declaran en el manifiesto**; el host valida al escanear. Sin enumeración en runtime |

**Lo que esta revisión no toca**, para que no se lea como un rediseño: la confianza total, la puerta
de loopback por capacidad, la propiedad por (cliente, plugin, ref) de los recursos nativos, el
`close` universal, el patrón de seam y la ruta de errores al Log siguen válidos tal cual.

## Revisión 2026-08-06 (sesión 87): auditoría de la fase 5 contra el código de la fase 4

Auditoría por escenarios de lo que este spec dice sobre las capacidades nuevas, contra el árbol en
`ae9a2eb`. Las correcciones van marcadas en su sección con **[s87]**.

| # | Corrección | Sección afectada | Efecto |
|---|---|---|---|
| 1 | `serial` no tiene módulo Qt en las deps ni ninguna otra base construible | Catálogo, Fases | Sale de la fase 5 a una fase 5b propia |
| 2 | El despacho de capacidades corre en el hilo Qt, no solo la entrega | Hilos | Regla síncrona/asíncrona por método |
| 3 | `dump()` sin `error_handler` en los tres bordes que salen del proceso | Sobre RPC | Arreglado en `a39e42b`, fuera de fase |
| 4 | `push_plugin_event` no pasa por el throttle que sí tienen los eventos del core | Sobre RPC | Política de tasa pendiente de decidir |
| 5 | "el socket UDP existe en OSC, falta exponerlo" es falso | Catálogo | `udp` es seam nuevo, no exposición |
| 6 | No hay vocabulario de errores ni regla para un recurso exclusivo con dos dueños | Capacidades | Sección nueva |
| 7 | Un plugin no puede saber si sus capacidades de máquina son alcanzables | Objeto de contexto | Superficie nueva; resuelta en s88 como `ctx.local` |
| 8 | Los topes de tamaño de la petición no cuadran con `fs` | Capacidades | Límites explícitos |
| 9 | La gracia de presencia mata lo que `process` lanzó al cerrar el panel | Propiedad de recursos | Consecuencia escrita; resuelta en s88 (matar + Job Object) |
| 10 | Los caminos reales de las capacidades nuevas caen fuera del target de tests | Verificación | Smoke con endpoint real por capacidad |

**Decisiones del usuario en la sesión 87**, tomadas sobre las tres correcciones que cambiaban el
tamaño de la fase:

| Decisión | Elegido |
|---|---|
| Alcance de la fase 5 | `serial` sale a fase propia; quedan `udp`, `tcp`, `fs`, `process` |
| Bloqueo | Asíncronas `tcp.connect`, `fs.read`, `fs.write`, `process.spawn`; síncronas `fs.list`, `udp.send`, `tcp.write`, `process.kill` |
| Payload binario | Array de enteros, como ya hace `midi` |

**Lo que esta revisión no toca**, y se hace constar para que no se lea como un rediseño: la puerta de
loopback, la propiedad por (cliente, plugin, ref), el `close` universal del registro, el patrón de
seam inyectado desde `plugin_main.cpp` y la ruta de errores al Log siguen válidos tal cual.

## Revisión 2026-08-04 (sesión 84): auditoría contra el código de la fase 1

Auditoría del spec contra el árbol en `db564ab`, hecha al planificar la fase 2. Las correcciones
van marcadas en su sección con **[s84]**.

| # | Corrección | Sección afectada | Efecto |
|---|---|---|---|
| 1 | El spec supone un único panel abierto; el bridge sirve a la LAN y mantiene N clientes SSE | Arquitectura, Propiedad de recursos | Recursos y eventos por (cliente, plugin), y evento `plugins_changed` |
| 2 | Los Action Buttons no pueden apuntar a un comando: `ButtonSlot` solo tiene `cue_ref`, y meterlo ahí contradice la regla de persistencia del propio spec | Superficie en la app | Se retira esa superficie de invocación |
| 3 | `plugin_event` por el store inundaría el Log y repintaría el panel por datagrama | Sobre RPC | El evento de capacidad no pasa por el store ni por el Log |
| 4 | El modo seguro tenía dos mecanismos para una sola cosa | Manifiesto y ciclo de vida | Queda solo el parámetro de URL, del panel |
| 5 | Desde la LAN el ciclo de vida está cerrado (y debe estarlo), pero la UI no lo refleja | Superficie en la app | Los controles se pintan deshabilitados fuera de la cabina |
| 6 | `entrypoint` no estaba validado como ruta: era un escape real | Manifiesto y ciclo de vida | Regla explícita, arreglada en la fase 2 |
| 7 | Citas de código envejecidas por la propia fase 1 | Varias | Actualizadas |

## Marco

- El objetivo es el sistema de extensibilidad completo y coherente, no un subconjunto ampliable
  después. Recortar exige argumento técnico; nunca esfuerzo ni alcance de usuario.
- La etiqueta "v1" del TODO de origen se abandona: las partes se ordenan por dependencia técnica.
- El sistema tiene **dos niveles**, ambos parte del producto (decisión del usuario, s83): el nivel JS
  con capacidades del host, especificado aquí, y el **nivel nativo** con ABI estable, que se diseña
  aparte por ser un problema de otra naturaleza (diseño de ABI en C++, no arquitectura de panel).

## Referencia: cómo lo hace Obsidian

Consultado en la documentación oficial durante la sesión 83, a petición del usuario.

- Todo es JavaScript. No hay nivel nativo ni ABI.
- Un plugin es `manifest.json` + `main.js` (+ `styles.css`) en `.obsidian/plugins/<id>/`.
- Ciclo de vida `onload()` / `onunload()`. Los helpers de registro (`addCommand`, `registerView`,
  `registerEvent`, `addSettingTab`, `registerInterval`) anotan lo registrado y lo revierten al
  descargar; el plugin no limpia lo que registró.
- Datos por plugin con `loadData()`/`saveData()` → `data.json` en la carpeta del propio plugin.
- Sin sandbox: privilegios de la app entera. El control es el modo restringido, que arranca sin
  plugins de comunidad.
- Su techo alto viene de Electron: un plugin puede `require` módulos de Node (`fs`, `child_process`,
  sockets) declarándose `isDesktopOnly`.

**La asimetría que decide este diseño**: el panel de spectra es CEF dentro de OBS, **sin Node**. Un
plugin JS solo alcanza el bridge y el DOM: no puede abrir un socket, lanzar un proceso ni leer un
fichero. Copiar el modelo tal cual daría un sistema más pobre que el de Obsidian. De ahí que el host
exponga **capacidades**: son el equivalente funcional de "Node bajo el JS" en esta arquitectura.

Consecuencia sobre el análisis de s71: el argumento de que un protocolo nuevo exige C++ por protocolo
era falso. Exige una **primitiva** (envío UDP crudo), no un cue-type por protocolo.

## Decisiones del usuario (sesión 83)

| Decisión | Elegido |
|---|---|
| Alcance del sistema | Los dos niveles. Este spec cubre el JS + capacidades |
| Modelo de plugin | JS con ciclo de vida estilo Obsidian, potenciado por capacidades del host |
| Control de capacidades | **Confianza total**: sin declaración ni consentimiento. El control es el modo seguro y el desactivar |
| Reparto de specs | Uno para JS + capacidades; otro para el nivel nativo |
| Capacidades | Las cuatro familias propuestas, más las cuatro recomendadas |
| Carga del JS en el panel | `import()` dinámico en el mismo realm |
| Invocación de capacidades | Un comando de bridge con sobre RPC |

## Arquitectura

Dos mitades, con la frontera en el bridge.

### Host (C++)

| Componente | Qué hace |
|---|---|
| `plugin_manifest.cpp` | Parsea y valida `manifest.json`. Puro, testeable sin OBS |
| `plugin_registry.cpp` | Escanea la carpeta de plugins al arrancar; guarda lo descubierto y el estado activado |
| `capability_registry.cpp` | Tabla nombre → capacidad. Cada capacidad es una clase con su despacho de métodos |
| Rutas del bridge | `GET /api/plugins`; `GET /plugins/<id>/<fichero>` |
| Comandos del bridge | `enable_plugin`, `disable_plugin`, `reload_plugin`, `plugin_call` |
| Eventos del bridge **[s84]** | `plugins_changed` (a todos los clientes, tras un comando de ciclo de vida); `plugin_event` (solo al cliente dueño del recurso) |

**La guarda de path traversal ya existía y se reutilizó** — **[s84]** ya no es una previsión: la
fase 1 la extrajo al helper `confine` (`bridge_routes.cpp:60`), que confina por ruta canónica y
además comprueba el separador, de modo que `…/ui2/x` no pasa por la raíz `…/ui`. Lo usan
`resolve_static` (`:77`) y `resolve_plugin_asset` (`:83`), que es servir los assets del plugin dando
otra raíz al mismo helper.

### [s84] Puede haber más de un panel abierto a la vez

Hueco de fondo: el spec entero está escrito como si hubiera un panel. Desde s69 el bridge sirve a
toda la LAN y mantiene **una lista de clientes SSE** (`sse_clients_`, `bridge_server.h:98`), así que
el dock de OBS y una tablet pueden estar abiertos simultáneamente. Consecuencias, las tres reales:

- Cada panel importa y activa su **propia instancia JS** del mismo plugin. Eso está bien: son
  realms distintos y ninguno ve al otro.
- **Los recursos nativos, no.** Etiquetarlos solo con el id del plugin haría que cerrar desde un
  panel cerrara el socket que el otro está usando. Se etiquetan con **(id de cliente, id de
  plugin)**: el panel genera su id al arrancar y lo manda en cada `plugin_call`; la desconexión de
  su stream SSE cierra lo suyo, que es además la única señal fiable de que un panel se ha ido.
- **Los eventos de capacidad se entregan solo a su cliente.** `push_plugin_event` escribe en el
  cliente que abrió el recurso, no en todos: difundir el flujo UDP de un plugin a paneles que no lo
  activaron sería tráfico ajeno y una fuga de datos entre operadores.

Y el estado activado sigue siendo **de la máquina**, no del cliente: `enable_plugin` cambia
`enabled_plugins` para todos. Para que el otro panel no se quede corriendo un plugin ya desactivado,
el host emite `plugins_changed` por SSE tras cada comando de ciclo de vida; cada panel refresca la
lista y activa o desactiva su instancia. Sin ese evento, "desactivado" sería mentira en cualquier
panel que no fuera el que pulsó.

### Entrada de eventos de capacidad: canal propio, no el EventBus

Lo entrante de una capacidad (datagrama UDP, byte serie, SysEx) sale por el **stream SSE existente**,
pero **no puede pasar por el `EventBus` del core**. Dos razones, ambas verificadas en el código:

- `BridgeServer` se suscribe al bus y el bus **dispara en el hilo del motor**
  (`host/src/bridge_server.cpp:91-93`, que cita `events.h:61-64`). Un plugin recibiendo un flujo UDP
  metería su tráfico en el hilo que sostiene el show.
- `sse_frame` toma un `spectra::Event` (`host/src/bridge_events.cpp:8`): meter ahí eventos de plugin
  obligaría a ampliar el vocabulario del core con algo que el core no genera ni entiende.

Solución: `BridgeServer` expone un `push_plugin_event(json)` que **marshala al hilo Qt por el mismo
salto que ya existe** y escribe una trama SSE compartiendo el contador de ids, sin tocar el core. El
tipo `Event` sigue siendo exclusivamente del core.

### Panel (JS)

| Componente | Qué hace | Tipo |
|---|---|---|
| `plugin_manifest.mjs` | Valida la forma del manifiesto y la compatibilidad de `api` | puro |
| `plugin_registry.mjs` | Libro de registro de contribuciones: alta, baja, espaciado de nombres, consulta por hueco | puro |
| `plugin_host.js` | Importa dinámicamente, llama `activate`/`deactivate`, construye el contexto, envuelve toda llamada | impuro |
| `plugin_api.js` | El objeto de contexto que recibe el plugin | impuro |

### Huecos de UI

Los tres puntos de inserción son hoy arrays fijos y pasan a componerse de *lo fijo + lo registrado*:

- pestañas del sidebar (`host/data/ui/sidebar.js:236-242`),
- pestañas del panel inferior (`resolveBottomTab`, `host/data/ui/layout.mjs:77`),
- secciones del diálogo de configuración (`SETTINGS_SECTIONS`, `host/data/ui/settings_nav.mjs:10-18`).

`resolveBottomTab` cambia de firma: hoy decide con tres booleanos y tendrá que recibir la lista de
pestañas disponibles.

### Espaciado de nombres

Toda contribución se registra como `<idPlugin>:<idContribución>`. La colisión de ids entre plugins
que el análisis de s71 dejaba pendiente de resolver deja de poder ocurrir.

## Manifiesto y ciclo de vida

**Carpeta**: `plugins/<id>/` bajo el directorio de configuración del módulo, donde ya viven
`settings.json` (`obs_module_config_path`, `host/src/plugin_main.cpp:123`) y `logs/` (`:191`).
**[s84]** La carpeta la crea la fase 1 al cargar (`:144`).

```json
{
  "id": "artnet-out",
  "name": "Art-Net output",
  "version": "1.0.0",
  "author": "…",
  "description": "…",
  "entrypoint": "main.mjs",
  "api": 1,
  "min_spectra": "0.1.0",
  "capabilities": ["udp", "store"]
}
```

**[s90] `capabilities` responde la pregunta que este spec aplazó a la fase 6**, y la responde por el
lado de declarar en vez del de consultar. El plugin nombra lo que usa; el host lo valida al escanear
contra `CapabilityRegistry::names()` —que existe y sigue sin exponerse a un plugin— y un nombre
desconocido da `loadable: false` con el motivo, exactamente como ya hacen `api` y `min_spectra`.
Campo opcional: un plugin que no toque capacidades lo omite.

**No es un sistema de permisos, y la diferencia no es retórica.** No limita nada: quien declare
`["store"]` y llame a `udp` recibe su respuesta igual, porque el despacho no lo consulta. Lo que hace
es convertir *"esta versión de spectra no tiene lo que necesito"* en un renglón en la pantalla de
plugins al instalarlo, en vez de en un `unknown_capability` a mitad de un directo. Es compatibilidad,
que es el trabajo que los otros dos campos del manifiesto ya hacen.

Y deja intacta la razón por la que no hay enumeración en runtime: **un plugin sigue sin poder
preguntar qué existe**. Una lista consultable invita a ramificar sobre ella y crece entre versiones;
un campo del manifiesto se escribe una vez, es legible por quien instala y lo verifica la máquina.

`api` es la versión del contrato de plugin; `min_spectra`, la versión mínima de la app, comparada
contra `PLUGIN_VERSION` (generado desde `host/CMakeLists.txt:3`, hoy `0.1.0`). Mismo criterio de
migraciones hacia adelante que el show file. Un `api` no soportado **no se carga y se dice por qué**.

**[s84] `entrypoint` es una ruta y hay que validarla como tal.** No estaba dicho, y la fase 1 lo
dejó pasar: aceptaba cualquier cadena y el escaneo solo comprobaba que el fichero existiera, de modo
que `"entrypoint": "../../settings.json"` daba un plugin `loadable: true`. El panel construiría
entonces `/plugins/<id>/../../settings.json`, y **el navegador normaliza la ruta antes de enviarla**,
así que la guarda de confinamiento del servidor nunca llegaría a ver el `..`. Regla: ruta relativa
dentro de la carpeta del plugin, barras hacia delante, sin segmentos `..`, sin barra inicial y sin
letra de unidad. Se valida en el manifiesto, que es donde nace. Arreglado en la fase 2, task 1.

**[s84] La validez del manifiesto es del host y solo del host.** El panel no la vuelve a comprobar:
`/api/plugins` llega con el veredicto en `loadable` y el motivo en `error`. Lo que el panel valida es
la forma de la entrada con la que va a construir una URL. Dos sitios comprobando la misma regla son
dos sitios que arreglar.

**Entrypoint: módulo ES**, no bundle CommonJS. Obsidian usa CommonJS por su cadena de build; el panel
de spectra ya es ESM entero y el CEF lo soporta, así que un plugin puede ser un solo `.mjs` escrito a
mano, **sin cadena de build**. Es lo que hace el sistema editable: abrir el fichero, cambiarlo, recargar.

```js
export function activate(ctx) { … }
export function deactivate() { … }   // opcional
```

**Preact y htm se importan de `/vendor/`, nunca se traen aparte.** El panel los carga de
`/vendor/preact.mjs` y `/vendor/htm.mjs` (`host/data/ui/app.js:2-3`). Un plugin que empaquete su
propia copia acabaría con **dos instancias de Preact**, y los hooks fallan de formas que no apuntan a
la causa. Va en la documentación de plugins y en el plugin de referencia, que importa de `/vendor/`
justo para dar el ejemplo.

**Ciclo de vida.** `activate(ctx)` al habilitar, `deactivate()` al deshabilitar. Todo lo registrado por
`ctx` queda anotado y el host lo revierte solo: vistas desmontadas, comandos fuera, suscripciones
canceladas, recursos nativos cerrados. `deactivate` es para lo que el plugin haya montado por su
cuenta.

**Recarga en caliente.** `reload_plugin` desactiva, relee el manifiesto y reimporta con cache-busting
en la URL. Sin ella, iterar sobre un plugin obliga a reiniciar OBS. El CEF además cachea: `http_response`
no manda cabeceras de caché (trampa registrada en s33).

**Modo seguro.** Arranque sin plugins, para cuando uno impida abrir la app. **[s84] Solo parámetro
en la URL del panel; se retira la marca en `settings.json`.** Eran dos mecanismos para una cosa, y
uno de ellos sobraba: todo el JS de plugin corre en el panel, así que sin panel no hay plugin y el
host no tiene nada que evitar al escanear. Con la marca persistida quedaba además una pregunta sin
respuesta —quién la limpia si el panel muere antes de poder quitarla— que con el parámetro de URL no
existe, porque no sobrevive a la recarga.

**[s90] El modo seguro no apaga una declaración viva, y no debe intentarlo.** Es un parámetro de URL
de un panel: arrancar uno en modo seguro no reinicia OBS ni toca el host, así que una declaración que
un panel anterior dejó puesta sigue en la tabla y su trigger sigue disparando. No se arregla haciendo
que el modo seguro vacíe la tabla, porque la tabla es de la máquina y otro panel puede estar contando
con ella. Se arregla porque ya está arreglado: **el interruptor de la pantalla de plugins funciona en
modo seguro** —`activateNow` se niega a activar, pero desactivar sigue disponible
(`plugin_host.js:38-41`)— y desactivar sí borra las declaraciones. El modo seguro te devuelve un panel
con el que apagar al culpable; apagarlo es lo que lo apaga.

## Persistencia

- **Lista de activados**: campo nuevo y tipado en `AppSettings` (`enabled_plugins`, array de ids). Es
  de la instalación, no de la obra. **[s84] Hecho en la fase 1** (`app_settings.h`), con round-trip y
  degradado a vacío si el valor está mal formado.
- **Datos de cada plugin**: `data.json` dentro de su carpeta, escrito por la capacidad `store`.

Esto **elimina** el problema detectado al auditar el spec de s71: `app_settings_from_json`/`to_json`
(`host/src/app_settings.cpp:21-44`) son una whitelist que descarta claves desconocidas, y el fichero se
reescribe entero al cambiar el puerto. Con los datos del plugin en su propia carpeta no hay claves
desconocidas que preservar. Desinstalar es borrar la carpeta.

Descarta la alternativa de guardar en el show: los destinos, triggers y feedback sí van al show
(`core/include/spectra/show.h:161-165`), pero qué plugins tienes activados es de la máquina, y un show
no debe activar software al abrirse.

## Objeto de contexto

```js
// Contribuciones (todo con reversión automática)
ctx.addCommand({ id, label, run })
ctx.addView({ id, label, slot, render })        // slot: 'sidebar' | 'bottom' | 'settings'
ctx.onEvent(handler)
ctx.registerInterval(id) / ctx.registerDomEvent(...)

// Show
ctx.command(cmd, args)      // vocabulario de documentation/control-api.md
ctx.show()                  // instantánea actual

// Capacidades
const udp = ctx.capability('udp')

// Datos y UI
ctx.store.get() / ctx.store.set(obj)
ctx.notice(message, severity)      // toast con severidad (s80)
ctx.ui                             // icon(), Dropdown, Modal, cadenas

// Declarativo: se lo queda el host
ctx.declareTrigger({ id, source, action })
ctx.declareFeedback({ id, state, output })
```

**[s90] `ctx.store` nunca se construyó.** El boceto de arriba lo lleva desde s83, pero la fase 4
entregó el almacén como capacidad y `plugin_api.js` no expone la propiedad: hoy se llega por
`ctx.capability('store')`. Son dos líneas de azúcar sobre la capacidad, y se añaden en la fase 6
porque la documentación va a describir una de las dos formas y tener dos es tener dos que mantener.

**[s90] `declareDestination` se retira, y no por alcance.** Tres razones, las tres del código:
`sync_osc` / `sync_http` / `sync_midi` (`bridge_commands.cpp:91-101`) **reasignan** el mapa del sender
desde el show en cada comando que toca destinos, así que uno declarado se borra solo en el siguiente
comando; una cue del show que referenciara un destino declarado metería en la obra una dependencia
del software instalado, que es lo que este mismo spec rechaza para los Action Buttons y para los
bindings declarados; y la fase 4 ya resolvió el problema real por otro lado, añadiendo
`MidiSender::send_raw(port_name, …)` con el argumento escrito en el propio header — *"a plugin's MIDI
is its own: routing it through a named destination would make the plugin depend on show configuration
it did not write"*. Lo que quedaba sin cubrir no era el destino sino **el otro lado del par**, que el
texto de este spec ya nombraba sin darle superficie: el feedback.

**[s90] `declareFeedback` no puede reutilizar `FeedbackBinding` tal cual.** `FeedbackOutput.destination`
es un id de `MidiDestination` que `MidiSender::send` resuelve contra el mapa sincronizado del show
(`show.h:106-113`), y el feedback declarado direcciona **por nombre de puerto**, vía `send_raw`, por la
misma razón del párrafo anterior. Extender el struct del core arrastraría `show_io` y `format_version`
por un dato que nunca se persiste. Va un struct propio del host que reutiliza `FeedbackState` —que sí
es datos puros y sirve igual— y lleva el puerto por nombre en el lado de salida.

**[s90] Las declaraciones se indexan por (plugin, id), y la última escritura gana.** No se acumulan.
Es la única forma de que dos paneles con el mismo plugin activo no produzcan un doble disparo:
`dispatch_trigger` aplica **cada** binding que casa con la fuente (`trigger_dispatch.cpp:57-65`), así
que dos declaraciones idénticas son dos GO. Con el índice, el segundo panel que activa reescribe lo
que el primero puso y el resultado es el mismo con uno, con dos o con cinco paneles abiertos.
Consecuencia deliberada: el `id` lo pone el plugin y es obligatorio. Y se espacia como toda
contribución, `<idPlugin>:<id>`, porque `FeedbackDriver::last_` está indexado por id de binding
(`feedback.h`) y un plugin que eligiera el id de un binding del show le robaría la entrada de caché.

**[s90] La declaración se valida al declarar, no al disparar.** Hoy nada comprueba el vocabulario:
`trigger_from_body` (`bridge_commands.cpp:103`) acepta cualquier cadena, `source_matches` simplemente
no casa nunca y `action_to_command` devuelve un objeto vacío que `dispatch_trigger` descarta por
`cmd.empty()`. Para un binding que el operador acaba de crear en la UI eso se ve; para uno declarado
por código, con el panel cerrado, es una declaración muerta que nadie va a notar hasta el directo.
`declareTrigger` comprueba `source.kind` contra `midi_note` / `midi_cc` / `midi_pc` / `osc` y
`action.kind` contra `transport` / `cue` / `action_button` / `command`, y contesta `bad_args`
nombrando el campo.

**[s90] Y hay un tope por plugin.** `dispatch_trigger` recorre la lista entera por cada mensaje
entrante, en el hilo del motor, que es el que sostiene el show: un plugin que declare dentro de un
bucle no se castiga a sí mismo, castiga al espectáculo. Tope por plugin, error `too_large`, mismo
criterio que los techos de la fase 5.

**[s90] `reevaluate` tiene que recorrer las dos colecciones.** `FeedbackDriver::reevaluate`
(`feedback.cpp:69`) camina `engine.show().feedback` y nada más, y `show_loaded` le limpia la caché
(`reset`). Si las declaradas quedan fuera del recorrido, un LED encendido por una declaración se
queda pegado al cargar otra obra, que es justo el caso que el `reset` existe para cubrir.

**[s87] Falta que un plugin pueda saber si está en la cabina.** `fs`, `process` y `serial` son
solo-loopback, así que en un panel abierto desde la LAN cada llamada responde 403 `"local only"`
(`bridge_server.cpp:237-243`). El contexto no expone nada equivalente al `IS_LOCAL` que la UI sí tiene
(`app.js:76`), de modo que **el mismo plugin funciona o no según dónde se abrió el panel y la única
forma de averiguarlo es fallar**. No es la pregunta que la fase 6 tiene aplazada —qué capacidades
existen—, sino otra: cuáles son alcanzables desde aquí.

**[s88] Resuelto: `ctx.local`, un booleano** (`plugin_api.js`), alimentado desde el `IS_LOCAL` que el
panel ya calcula de `location.hostname` (`app.js`). Booleano y no la lista de nombres alcanzables, a
propósito: exponer el catálogo por la puerta de atrás decidiría por accidente lo que la fase 6 tiene
que decidir con el manifiesto delante. Verificado en vivo con dos paneles: `true` en el dock, `false`
en el de LAN.

### Frontera panel/show

Un plugin **puede** escuchar UDP por capacidad y disparar cues, pero eso corre en el panel: si el
operador lo cierra, ese trigger deja de funcionar mientras el show sigue sonando. Es lo que prohíbe la
invariante de `diseno.md` §5.

No se resuelve prohibiendo, sino haciendo la diferencia visible en el nombre de la llamada:

- `ctx.capability(...)` → **panel-lifetime**. Autoría, monitorización, UI, preparación.
- `ctx.declare...(...)` → **host-side, sobrevive al cierre del panel**. Obligatorio para cualquier cosa
  que deba funcionar en directo. Reutiliza `TriggerBinding` y `FeedbackBinding` (s73/s74).

Regla para la documentación: *si tiene que funcionar con el panel cerrado, va declarado*.

**[s90] Tres límites que la regla no dice y hay que decir, porque los tres muerden en directo.**

**Uno: una declaración no existe hasta que un panel se abre una vez.** Todo el JS de plugin corre en
el panel, así que un plugin activado en una instalación de OBS recién arrancada, con nadie que haya
abierto el dock, **no ha declarado nada**. El trigger sobrevive al cierre del panel, no a no haberlo
abierto nunca. Es consecuencia directa de que el nivel JS viva donde vive, no un defecto de esta
fase, y quien monte una cabina desatendida tiene que saberlo: abrir el dock una vez forma parte del
arranque. Lo resolvería el nivel nativo, que tiene spec propia.

**Dos: un trigger declarado no puede llamar al JS del plugin.** Su catálogo de acciones es el que
`action_to_command` ya entiende (`transport`, `cue`, `action_button`, `command`) y ninguna de las
cuatro entra en el panel. Es lo que *significa* sobrevivir al panel: si la acción necesitara el JS,
cerrar el dock la apagaría, que es el problema que la declaración viene a resolver. Un plugin que
quiera reaccionar con lógica propia usa `ctx.onEvent`, y eso es panel-lifetime y está bien que lo sea.

**Tres: cargar otra obra deja colgada la declaración que nombraba una cue.** Una acción de tipo `cue`
lleva un `cue_id`, y los ids son de la obra; `open_show` la reemplaza y el id deja de existir. La
declaración **no se borra**: borrarla la haría irrecuperable, porque quien la repone es el `activate`
de un panel y puede que no vuelva a abrirse ninguno en toda la sesión. Queda apuntando a nada y el
comando falla sin ruido, igual que un `TriggerBinding` del show cuya cue se borró. El plugin se entera
por `show_loaded` **si hay un panel abierto**; si no lo hay, no se entera. Un plugin que ate sus
declaraciones a cues concretas debe rehacerlas al oír `show_loaded`.

**Dónde vive lo declarado.** Un `TriggerBinding` o un `FeedbackBinding` normales se guardan en el show
(`show.h:161-165`). Los declarados por un plugin **no**: los mantiene el host en memoria, etiquetados
con el id del plugin, y se rehacen en cada `activate`. Razones: el plugin es la fuente de verdad de su
propia declaración, y escribirlos al show haría que abrir la obra en una máquina sin ese plugin
arrastrara bindings huérfanos que nadie sabría de dónde salieron. Consecuencia asumida: un plugin que
quiera que su mapeo sobreviva a la desactivación lo guarda en su `store` y lo vuelve a declarar al
activarse. Se aplica la misma propiedad por id que a los recursos nativos: desactivar retira sus
declaraciones.

## Capacidades

### Sobre RPC

```
plugin_call { plugin, capability, method, args }  →  { ok, result } | { ok: false, error }
```

Lo síncrono responde en la llamada. Lo asíncrono (HTTP, conexión TCP, proceso lanzado) devuelve un
manejador y entrega después por SSE como `plugin_event { plugin, capability, handle, … }`.

**[s84] `plugin_event` no pasa por el store ni por el Log.** El host de extensión lo intercepta en el
stream y lo entrega directo a los manejadores del plugin que abrió el recurso. Si siguiera el camino
normal de un evento, `logEntry` (`host/data/ui/log_buffer.mjs:13`) registraría cada uno —solo
`cue_progress` y `bus_level` están filtrados— y `appendLog` hace `notify()`, o sea repintado del
panel. Un `udp.listen` a 100 datagramas por segundo daría 100 repintados por segundo y vaciaría el
buffer de 200 entradas en dos segundos, tapando justo lo que el operador estaba leyendo. Es el mismo
problema que ya obligó a filtrar `cue_progress` en s80. En el Log entra únicamente `plugin_error`.

**[s87] Los bytes viajan como array de enteros, nunca como string.** Es lo que ya hace `midi`
(`midi_capability.cpp:58`), y dos codificaciones en el mismo canal se pagan en cada capacidad nueva.
Afecta a lo entrante de `serial`, a la salida estándar de `process` y a `fs.read`.

**[s87] Y por debajo hay una red, que no es lo mismo que un transporte.** `dump()` de nlohmann viene
en `error_handler_t::strict` y lanza `type_error 316` ante UTF-8 inválido; los tres bordes que salen
del proceso —eventos del core, `push_plugin_event` y la respuesta de `plugin_call`— corren en el hilo
Qt dentro de un lambda encolado, donde un throw sin capturar es `std::terminate`. No era una previsión
de la fase 5: se probó con un test que **pasó como `REQUIRE_THROWS` contra el código anterior**, y el
camino más fácil de alcanzar no era ninguna capacidad nueva sino un `cue_error` con un nombre de
fichero en la codificación local. Arreglado fuera de fase en `a39e42b`: `dump_for_wire`
(`bridge_events.h`) sustituye en vez de lanzar, y los tres sitios pasan por él. Un payload que sea
realmente binario **sigue teniendo que decirlo en su forma**, que es la regla del párrafo anterior.

**[s87] La tasa de `plugin_event` no está gobernada, y el problema no es solo el Log.** La corrección
[s84] nº3 lo sacó del store y del Log, que era necesario y no suficiente: `deliver_event` pasa por
`throttle_` (`bridge_server.cpp:502`) y `push_plugin_event` no (`:532`), de modo que cada evento es un
invoke encolado más un `write` y un `flush` en el hilo Qt (`:544-552`), y si el cliente es una tablet
por wifi el buffer del `QTcpSocket` crece sin tope. Con los casos que este mismo spec usa de ejemplo
—Art-Net, timecode MTC— las tasas no son humanas. La política se decidió con el plan de la fase 5 delante.

**[s88] Resuelto: cola acotada por (cliente, ref) drenada en un tick de 20 ms** (`plugin_event_queue.h`,
`BridgeServer::flush_plugin_events`). Un invoke encolado por ráfaga, y **una escritura y un flush por
cliente y tick** en vez de por evento. Coalescer se descartó: dos datagramas no son dos versiones del
mismo estado. El descarte es último recurso, no mecanismo — sólo cuando un ref acumula más de 256
eventos sin escribir —, cae el más viejo y **se le dice al plugin cuántos perdió**.

Ese aviso es un `plugin_event` corriente con `payload.dropped`, **no un tipo nuevo**, y la razón es
concreta: `onEvent` (`app.js:975`) enruta al host de plugins exactamente un tipo y hace `appendLog`
con todo lo demás, así que un tipo nuevo habría inundado el Log con un repintado por evento — el fallo
que esta cola existe para evitar, entrando por la puerta de atrás. Medido en vivo: 500 datagramas de
golpe, 256 entregados y 244 descartados y reportados, con el panel contestando durante la ráfaga.

Razón de elegir el sobre frente a un comando por operación: `host/src/bridge_commands.cpp` es una
cadena de **[s84]** 64 `if (cmd == ...)` en 815 líneas. Con el sobre, añadir una capacidad no la
toca, y cada capacidad se testea suelta sin bridge ni OBS, como ya ocurre con `http_request` y
`osc_message`.

### Hilos

Ninguna capacidad bloquea el hilo del motor ni el de la GUI. HTTP ya tiene el patrón resuelto (s75:
QNAM en hilo GUI, `send()` marshala motor→GUI). UDP, TCP y serie llevan hilo de E/S propio y entregan
por el bus de eventos.

**[s87] Eso estaba escrito pensando en la entrega, y el que bloquea es el camino de ida.**
`CapabilityRegistry::dispatch` se llama en `bridge_server.cpp:258`, dentro del manejo de la petición
HTTP, o sea en el hilo Qt. Las cuatro capacidades de la fase 4 lo cumplen por construcción —`store`
escribe un fichero pequeño, `midi` y `obs` marshalan, `http` es asíncrona—, pero `tcp.connect`
(resolución de nombre más handshake), `fs.read` de un fichero grande, `serial.open` y `process.spawn`
son bloqueantes por naturaleza: congelan la interfaz de OBS entera mientras duran.

Regla, decidida en s87: **una capacidad responde en la llamada solo si está acotada en tiempo y en
memoria sin tocar red ni disco grande.** El resto devuelve manejador y contesta por evento, que es el
mecanismo que ya existe.

| Síncronas | Asíncronas |
|---|---|
| `fs.list`, `udp.send`, `tcp.write`, `process.kill` | `tcp.connect`, `fs.read`, `fs.write`, `process.spawn` |

Es más trabajo dentro de la fase, y es la diferencia entre un plugin mal escrito y OBS congelado en
directo.

**[s90] Las declaraciones cruzan el otro hilo, el del motor.** `plugin_call` se despacha en el hilo
Qt (`bridge_server.cpp:258`), y quien lee las declaraciones es `dispatch_trigger`, que corre en el
hilo del motor porque el manejador de `RealTriggerInput` postea allí (`plugin_main.cpp:357-364`), y
`FeedbackDriver::reevaluate`, que también. Se resuelve como el resto del proyecto y no con un mutex
sobre el hilo del show: **validar en el hilo Qt, que es puro y ya contesta `bad_args`, y aplicar por
`post` al motor**, donde la tabla queda de un solo hilo. `BridgeContext` (`bridge_commands.h:39`) se
construye a mano en `plugin_main.cpp:359` y gana el puntero a la tabla, como ya lleva `osc`, `midi` y
`http`.

Consecuencia asumida y pequeña: **desactivar un plugin no borra sus declaraciones en el mismo
instante**. `caps_.release("", id)` corre en el hilo Qt y el borrado viaja como un `post` más, así que
hay una ventana de un salto de cola en la que el plugin está apagado y un mensaje entrante todavía
dispara lo que declaró. Es la misma ventana que ya tiene cualquier comando del bridge y no se paga con
un lock en el hilo del espectáculo.

### Propiedad de recursos

Todo lo que un plugin abre queda etiquetado con su id **[s84] y con el id del cliente que lo pidió**:
sockets, puertos serie, procesos, escuchas. Se cierra todo al desactivarlo y también **al cerrarse el
stream SSE de ese cliente**, que es la señal de que ese panel se ha ido. Es el espejo nativo del
registro auto-revertible; sin él, "desactivado" es mentira, y sin la mitad del cliente, cerrar un
panel dejaría sockets abiertos para siempre y desactivar desde uno se llevaría por delante lo que
otro está usando.

**[s90] Una declaración es lo contrario de un recurso, y el contrato ya sabe distinguirlas.** Un
socket muere con el panel que lo abrió; una declaración existe precisamente para sobrevivirlo. No hace
falta un mecanismo nuevo: `Capability::release(client, plugin)` ya lleva escrito en su comentario que
una cadena vacía en un eje significa *todos los valores de ese eje*, y los dos únicos sitios que lo
llaman usan ejes opuestos — `caps_.release(cid, "")` cuando expira la presencia de un panel
(`bridge_server.cpp:97`) y `caps_.release("", id)` al desactivar o recargar un plugin (`:293`). La
capacidad `declare` **ignora el eje de cliente y honra el de plugin**: un panel que se va no se lleva
nada, desactivar el plugin se lo lleva todo. Es el mismo contrato leído al revés, no una excepción a él.

**[s87] Para `process`, esa regla mata lo lanzado al cerrar el panel.** La presencia se mide por
tiempo con 15 s de gracia (`ClientPresence`, s86), así que cerrar el dock termina los procesos hijos
del plugin. Es coherente con la frontera panel/show —lo que deba sobrevivir se declara—, pero cerrar
un socket y matar un proceso no son la misma clase de acto y el spec no lo decía. **[s88] Resuelto, y la decisión es matar.** Un hijo muere con su dueño como cualquier otro recurso:
es coherente con la frontera panel/show, y un proceso que nadie puede ver, direccionar ni parar es peor
que uno que termina con el panel que lo lanzó. `reload_plugin` ya cierra recursos de todos los clientes
(`caps_.release("", id)`), así que se lleva el hijo por el mismo camino.

Lo que el dueño no puede cubrir —que el host muera sin descargar— lo cubre un **Job Object de Windows**
que mata a sus miembros al cerrarse el último manejador (`real_child_process.cpp`). Límite conocido y
escrito en el propio header: el hijo se adopta desde el manejador de `started`, así que un proceso que
engendre nietos y salga dentro de esa ventana los deja fuera del job.

Verificado en vivo: `cmd /c pause` lanzado, su pid vivo, y muerto tras desactivar el plugin. El camino
de la gracia de presencia comparte el mismo `release` pero **no se ejercita por separado**.

### [s87] Errores y exclusividad

Hoy los errores de capacidad son cadenas sueltas: `kErrBadArgs` y `kErrUnknownMethod`
(`capability_registry.h:36-39`), más `"no_midi"` y `"write_failed"` inventadas en su sitio. Sirvió
para cuatro capacidades cuyo único fallo real era una llamada mal formada. Las nuevas comparten modos
de fallo que un plugin necesita distinguir para reaccionar: recurso ocupado, no existe, permiso
denegado, agotado el tiempo. Un vocabulario común se decide una vez, aquí, o lo inventa cada
capacidad.

Y falta la regla de fondo que lo provoca: **un puerto serie o un puerto UDP bound son exclusivos del
sistema operativo, y el modelo (cliente, plugin, ref) permite dos dueños de lo que solo tiene uno.**
Dos paneles con el mismo plugin activo, o dos plugins distintos, piden lo mismo y el segundo falla.
**[s88] Resuelto.** El vocabulario común vive en `capability_registry.h`: `busy`, `not_found`, `denied`,
`timeout`, `too_large`, `closed`, junto a los cuatro que ya había. Y la exclusividad: **un bind unicast
es exclusivo y el segundo recibe `busy`; uno que nombra un grupo multicast se comparte**, porque varios
receptores en un puerto es como se consume sACN y negarlo habría roto el caso por el que multicast entró
en el catálogo.

### [s87] Límites de tamaño

El buffer de petición corta en 1 MB (`bridge_http.h:23`) y el exceso responde **400 más desconexión**
(`bridge_server.cpp:139-143`), no un error de capacidad: un `fs.write` mediano se ve desde el panel
como una llamada rota, sin decir por qué. En sentido contrario no hay tope ninguno, así que `fs.read`
cargaría el fichero entero en memoria, lo escaparía a JSON y lo escribiría, todo en el hilo Qt. **[s88] Resuelto, y el camino legible no era donde parecía.** `fs.read` corta en 4 MB con `too_large` y
**entrega por trozos de 64 KB** con número de secuencia y un `eof` final: un byte cuesta hasta cuatro
caracteres como entero JSON, así que un evento por fichero sería una trama cuatro veces el fichero
escrita y flusheada de una vez.

El tope de subida se convirtió en `413 too_large` en vez de `400 bad request`, **y el smoke en vivo
demostró que eso no basta**: el buffer salta en cuanto el cuerpo pasa del límite, o sea a mitad de la
subida, y el servidor escribe 413 y cierra mientras el navegador aún envía — `fetch` reporta conexión
rota y no llega a leer el estado. El error con nombre lo da ahora el panel, que mide el cuerpo
serializado antes de empezar a enviar (`plugin_api.js`); el 413 queda para cualquier cliente que sí
termine de enviar. Consecuencia a la vista: **`fs.write` topa cerca de 250 KB de bytes reales**.

### Alcance de `fs` y `process`

**Sin restricción de carpeta.** Acotarlas sería un sistema de permisos, descartado con la decisión de
confianza total. Un plugin lee, escribe y ejecuta lo que quiera, igual que en Obsidian. `store` es
comodidad para el caso común, no una barrera.

### Puerta de loopback: quién puede pedirlo, no qué puede hacer el plugin

Hueco encontrado en el gap-check, y es de consecuencias. Desde s69 **el panel se sirve a toda la LAN**,
y por eso ya existe una puerta: `command_needs_loopback` (**[s84]** `host/src/bridge_routes.cpp:119`,
que desde la fase 1 ya incluye los tres comandos de ciclo de vida; la puerta por capacidad es
`plugin_capability_needs_loopback`, `:127`, escrita como allow-list para que falle cerrada) rechaza
desde fuera de la máquina `open_show`, `save_show`, `pick_file`, `import_media`, `set_network_port` y
`set_osc_input_port`, por ser de cabina. Sin tocar esa lista, **cualquiera en la LAN podría invocar
`plugin_call` con `process.spawn` o `fs.write` en la máquina del show**.

Se aplica el criterio que ya existe, no uno nuevo:

- `enable_plugin`, `disable_plugin`, `reload_plugin` → **solo loopback**. Cambiar qué software corre en
  la máquina de cabina no se hace desde una tablet.
- `plugin_call` → **loopback cuando la capacidad toca la máquina** (`fs`, `process`, `serial`). Las de
  red y show (`udp`, `tcp`, `http`, `midi`, `obs`, `store`) siguen disponibles desde la LAN, igual que
  el resto del control remoto.

Esto **no contradice la confianza total**: no limita lo que un plugin puede hacer, limita desde dónde
se le puede pedir. Es la misma distinción que la app ya hace para abrir e importar ficheros.

**[s90] `declare` no entra en la allow-list**, y la tentación de meterlo es real: una declaración
cambia lo que la máquina de cabina hace cuando llega un MIDI, y encima sobrevive al panel que la hizo,
lo que la acerca a `enable_plugin` más que a `udp.send`. Decide el criterio ya aplicado en el resto de
la app: **editar los triggers del show ya se permite desde la LAN**, porque `command_needs_loopback`
(`bridge_routes.cpp:119-124`) no nombra ninguno de esos comandos. Un panel remoto puede hoy crear un
`TriggerBinding` que ate una nota a GO, que es exactamente el poder que se estaría negando. Añadirlo
solo para el camino del plugin sería incoherente sin ganar nada. Y por debajo hay una condición que no
se cumple sola: el plugin corre porque alguien **en la cabina** lo activó, cosa que sí es solo-loopback.

**[s87] La lista ya está escrita y la fase 5 no la toca.** `plugin_capability_needs_loopback`
(`bridge_routes.cpp:127-133`) nombra `udp` y `tcp` desde la fase 4, o sea desde antes de que esas
capacidades existan, y `fs`, `process` y `serial` caen fuera por ser allow-list. La decisión de
seguridad está tomada; lo que falta es afirmarla a conciencia: **cualquiera en la LAN con el token
puede hacer que la máquina de cabina emita UDP arbitrario a direcciones arbitrarias**, el rig de luces
incluido. Es el mismo trato que ya tiene `http`, cuya capacidad acepta una URL cualquiera
(`http_capability.cpp:16-20`), y se acepta por la misma razón: es control remoto, que es lo que el
panel de LAN es.

### Catálogo

| Capacidad | Métodos | Estado en el host |
|---|---|---|
| `obs` | escena, source, mute, filtro, transición, grabación, hotkey | existe (`real_obs_backend`) |
| `midi` | send, listen (SysEx incluido), ports | existe (`real_midi_sender`, `real_trigger_input`) |
| `http` | request con cualquier verbo | existe (`real_http_sender`) |
| `udp` | send, listen, broadcast, **join/leave**, `iface` | **hecho s88**: seam propio, como el s87 anticipó |
| `tcp` | connect, write, close | **hecho s88** |
| `serial` | list, open, write, close | nuevo; **[s87]** sin base construible, va a la fase 5b |
| `fs` | read, write, list | **hecho s88**; read por trozos de 64 KB |
| `process` | spawn, write, kill | **hecho s88**; hijos en un Job Object |
| `store` | get, set | **hecho s86**; **[s87]** con `ifstream`/`ofstream` propios, no sobre la capacidad `fs` |

**[s87] "El socket existe en OSC, falta exponerlo" era falso, y en las dos mitades.** Para enviar,
`OscSender::send` resuelve un `dest_id` contra los destinos del show (`osc_sender.h`) y un plugin no
tiene ninguno: es exactamente el problema que a `http` le obligó a añadir `send_raw` al seam en la
fase 4. Para recibir es peor: `RealOscSender` crea un `QUdpSocket` **en la pila por cada envío y sin
bind** (comentado en `real_osc_sender.h`, porque el hilo del motor no tiene bucle de eventos Qt), así
que no puede escuchar nada. `udp.listen` es un socket bound con `readyRead`, o sea el patrón de
`RealTriggerInput`, no el de `OscSender`. `udp` cuesta como `tcp`, no como una exposición.

**[s87] Dos preguntas abiertas del catálogo, ambas del caso de uso que este spec invoca.** Por qué
interfaz sale un broadcast en una máquina con NIC de iluminación separada, que es cómo está montada
una cabina; y que **multicast no está en la lista**, siendo como funciona sACN/E1.31. **[s88] Resueltas las dos, y las dos entran**: `iface` opcional en `send` y `listen` (una dirección
local a la que bindear, que es como un operador de cabina conoce su NIC de iluminación), y `join`/`leave`
de grupo multicast. Sin ellas el ejemplo que justifica la capacidad no funciona en la máquina real.

**[s87] `serial` sale a una fase 5b propia.** Las otras cuatro comparten patrón con lo ya construido:
seam inyectado desde `plugin_main.cpp`, mismo `Capability` base, misma propiedad por (cliente, plugin,
ref). `serial` no comparte nada, porque **no hay con qué construirlo**: las obs-deps de Qt6 no traen
Qt6SerialPort (`poc/.deps/obs-deps-qt6-2025-07-11-x64/lib/cmake/`) y el plugin enlaza solo
`Widgets Core Gui Network` (`host/CMakeLists.txt:110,176`). Queda Win32 crudo sobre `\\.\COM…` con
overlapped I/O y hilo propio, o meter una dependencia nueva en las deps, que es tocar la base sobre la
que compila todo el plugin. Mezclarlo haría que una fase de cuatro capacidades rutinarias heredara el
riesgo de la quinta.

Justificación de las añadidas sobre las cuatro pedidas:

- `obs`: ya construida, hoy solo alcanzable disparando una cue. Abrirla permite automatizar OBS desde
  la lógica del plugin.
- `serial`: compañero natural del TCP en control de espectáculo (proyectores, dongles DMX, motores).
  Sin ella ese parque queda fuera y no hay ruta alternativa desde JS.
- `store`: evita que cada plugin invente formato y ruta.

**`media` se cae del catálogo, y con ella su justificación.** Yo había escrito que solo el host tiene
el fichero decodificado; es falso. El panel ya pide los bytes por `/api/media` y **decodifica con
WebAudio en el propio navegador** (`host/data/ui/waveform_data.js:29-38`: `fetch` →
`decodeAudioData` → `computePeaks`). Un plugin tiene acceso a las muestras hoy, sin capacidad nueva,
y `fs.read` cubre lo que quiera abrir por su cuenta. Añadirla sería el segundo camino para lo mismo
que esta misma spec prohíbe. El precomputado de peaks sigue siendo un TODO propio del proyecto, no
una capacidad de plugin.

Ejemplo de que el conjunto cierra: **timecode MTC**, hoy en el backlog como feature pendiente
(`investigacion-hallazgos-3.md` §E/F), es construible por un plugin sobre `midi` crudo sin tocar el core.

### No se exponen

- **Ejecución con precisión de motor** (temporizadores, ticks): rompería la invariante de §5. Lo que
  deba ocurrir en el disparo se declara y lo ejecuta el host.
- **Nada que ya cubra un comando del bridge** (cues, buses, listas, niveles): dos caminos para lo mismo
  y dos sitios que arreglar.

## Superficie en la app

**Pantalla de plugins**: sección nueva del diálogo de configuración, bloque `application`, junto a
Network. Lista con nombre, versión, autor, descripción, interruptor, botón de recarga y acceso a los
ajustes de cada plugin. Los que fallan al cargar aparecen igualmente, marcados y **con el motivo**.

**[s84] Desde fuera de la cabina, los controles se pintan deshabilitados.** `enable_plugin`,
`disable_plugin` y `reload_plugin` son solo-loopback, y deben serlo. Pero un interruptor que responde
403 sin explicación es peor que un interruptor apagado: se aplica el patrón que ya usa el puerto de
red, `IS_LOCAL` (`host/data/ui/app.js:48`), con el mismo texto de "solo desde la cabina". La lista sí
se muestra desde la LAN.

**[s84] Invocación de comandos: los Action Buttons quedan fuera.** La versión anterior de este spec
los daba como la superficie de invocación "que ya existe". Auditado contra el código, no existe: un
`ButtonSlot` (`core/include/spectra/show.h:129-136`) solo tiene `cue_ref` y una cue desligada
opcional; **no hay destino de tipo comando**. Añadirlo no es cablear una UI, es cambiar el esquema
del show file, y con él `show_io`, `format_version` y el panel.

Y sobre todo, **contradiría la regla de persistencia de este mismo spec**: un botón guardado en el
show apuntando a `<plugin>:<comando>` mete en la obra una dependencia del software instalado en la
máquina, que es exactamente lo que se rechazó dos secciones más arriba para los bindings declarados
("un show no debe activar software al abrirse", ni arrastrar referencias huérfanas que nadie sabe de
dónde salieron). El argumento vale igual aquí.

Queda entonces: un comando se invoca **desde la vista del propio plugin y desde su sección de
ajustes**, que son suyas y desaparecen con él. Y lo que deba dispararse desde una superficie física o
sobrevivir al cierre del panel va por `ctx.declareTrigger`, que es host-side y ya es la vía diseñada
para eso. **Sigue sin haber paleta de comandos**, por la razón original. Si algún día un caso real
pide el botón, se paga entonces el cambio de esquema con los ojos abiertos.

## Errores

Toda llamada a código de plugin va envuelta.

- Entra en el **Log** con severidad `error` y el id del plugin delante (infraestructura de s80).
- Si fue durante `render`, la vista de ese plugin se sustituye por un aviso y el resto del panel sigue
  vivo. Hoy un throw en render desmonta la raíz por el error boundary; eso no puede pasar por culpa de
  un tercero.
- **El plugin no se desactiva solo.** Un plugin que se apaga en mitad de un show sin que nadie lo pida
  es peor que un widget roto: el operador pierde algo que estaba usando en el peor momento. Se informa
  y decide quien está delante.

## Plugin de referencia

Incluido en el repo, real y pequeño, como documentación ejecutable: **monitor de disparos** — vista en
el sidebar con las cues lanzadas en la sesión, un comando para vaciarla y un ajuste de cuántas
recordar. Ejercita vista, comando, evento y almacén **sin necesitar hardware**, así que su verificación
no depende de tener un cacharro conectado.

**[s90] Dónde vive y cómo se instala.** La raíz de escaneo es `plugins/` bajo el directorio de
configuración del módulo, no el repo, así que "incluido en el repo" no lo pone en marcha por sí solo.
Va en `examples/shot-log/` en la raíz del repo, tracked, y su instalación es copiar la carpeta —que es
la misma receta que cualquier plugin y por eso sirve de ejemplo también de eso. No se activa solo:
`enabled_plugins` no lo nombra hasta que alguien pulse el interruptor.

**[s90] No lleva tests de node.** `plugin_api.js` no es importable fuera del navegador (s88), así que
un plugin que reciba `ctx` tampoco lo es. Lo que sí puede tener test es su lógica pura si se separa en
un `.mjs` sin `ctx` —el recorte de la lista a N entradas—, y el resto lo cubre la sonda. Vale la pena
separarlo: es además el patrón que la documentación debería recomendar.

**[s90] Y no ejemplifica el eje declarativo, a propósito.** Una declaración solo ejecuta acciones de
show, así que el ejemplo posible sería *"esta nota MIDI dispara GO"*, que es literalmente lo que la
pantalla de Triggers ya hace con dos clics y sin plugin: enseñaría la sintaxis y ninguna razón. El
ejemplo que sí tendría sentido —una superficie de control con LED— necesita hardware, y este plugin
existe justamente para no necesitarlo. El eje declarativo se documenta con su regla (*si tiene que
funcionar con el panel cerrado, va declarado*) y sus tres límites, y se verifica en el smoke, que sí
tiene MIDI real por loopMIDI desde s75.

## Verificación

**Módulos puros (node, sin dependencias)**: manifiesto sin campos obligatorios, `api` incompatible, dos
plugins registrando el mismo id de contribución (que el espaciado debe hacer imposible), y que
**desactivar deja el libro de registro idéntico al estado previo a activar** — comparación de
estructuras, no de efectos.

**Tests de C++ (sin OBS ni Qt)**: parseo y validación del manifiesto; escaneo con casos sucios
(manifiesto ilegible, carpeta sin entrypoint, id duplicado entre carpetas); despacho del registro de
capacidades; **el helper de confinamiento aplicado a la raíz nueva** de assets de plugin, incluido el
caso hermano (`plugins2/…` no pasa por `plugins/`), que es justo lo que la comprobación del separador
de `bridge_routes.cpp:61-62` evita; **la puerta de loopback**, afirmando que `enable_plugin` y un
`plugin_call` a `process` se rechazan desde una dirección que no es local y que uno a `udp` no; y
round-trip de `enabled_plugins` en `AppSettings`.

**Sonda CDP offline contra `dev_server`**: activar y desactivar un plugin de prueba, afirmando que su
pestaña aparece y desaparece y que sus registros se van. **Requiere extender `dev_server`**, que hoy
solo muta el snapshot para `set_button`/`set_button_grid` y está enlatado para el resto: sin extenderlo,
un bug de refresco de los comandos de plugin no se vería offline.

**Smoke en vivo en el CEF de OBS**, con `obs_netlisten.py` capturando excepciones a nivel de protocolo
y recargando con `ignoreCache: true`.

**Comprobación en negativo**: cada sonda nueva se debe ver fallar contra el código anterior,
retrocediendo **solo el código** (`git checkout <sha> -- host/data/ui`). Nunca `git stash` a secas, que
se lleva la sonda junto al arreglo y pasa por vacío (trampa de s81).

**[s90] Y en esta fase el producto está en dos sitios, así que hay que retroceder los dos.** La 5b
enseñó que offline el sustituto del host es `host/tools/dev_server.py`; aquí el cambio es mitad panel
(`plugin_api.js`, en `host/data/ui`) y mitad host, de modo que retroceder solo la UI dejaría el
`dev_server` nuevo aceptando declaraciones y la comprobación pasaría por el lado equivocado.
`host/tools/fixtures/` **no** se retrocede: es instrumento de la sonda, no producto (s81).

**[s90] `dev_server.py:95` lleva allow-list de nombres de capacidad** — hoy nueve — y sin `declare`
dentro contesta `unknown_capability` a todo, con lo que la sonda mediría su propio allow-list en vez
del panel.

**Específica de este trabajo**: afirmar que desactivar un plugin **cierra sus recursos nativos** — el
puerto UDP que abrió queda libre y el proceso que lanzó ha muerto. Es la mitad del sistema que ninguna
sonda de UI toca.

**[s87] Y una sonda offline en verde no dice nada de esa mitad.** Es la lección que la fase 4 pagó al
cierre: los `real_*` que tocó no entran en el target de tests ni los alcanza el `dev_server`, que usa
los fakes, y hubo que verificarlos aparte. Con las capacidades nuevas el punto ciego es mayor, porque
lo que hay que probar **es** el socket, el fichero y el proceso. Dos consecuencias para el plan de la
fase 5: `dev_server.py:95` finge hoy cuatro capacidades y tiene que fingir las nuevas para que la
sonda de panel siga valiendo; y hace falta **un smoke en vivo con endpoint real por capacidad**, del
tipo del de loopMIDI en s86 — un receptor UDP, un servidor TCP local, un fichero en disco y un proceso
que termine solo.

**[s84] Con dos paneles abiertos a la vez**, que es el escenario que el spec no contemplaba: abrir el
dock y una segunda ventana contra la URL de LAN, y afirmar que desactivar desde uno **no cierra el
socket del otro**, que el otro panel se entera (`plugins_changed`) y desactiva su instancia, y que
cerrar un panel libera lo suyo y solo lo suyo. Ninguna de las tres se ve con un panel abierto.

## Fases

Planes escritos just-in-time, uno por fase, como en el slice de UX.

| Fase | Contenido |
|---|---|
| 1 | Manifiesto, escaneo, `enabled_plugins`, rutas y comandos del bridge |
| 2 | Host de extensión del panel: registro, contexto, activate/deactivate, recarga |
| 3 | Los tres huecos de UI + pantalla de plugins + modo seguro |
| 4 | Registro de capacidades, canal `push_plugin_event` y las que ya existen (`obs`, `midi`, `http`, `store`) |
| 5 | Capacidades nuevas (`udp`, `tcp`, `fs`, `process`) — **HECHA s88** |
| 5b | `serial` **[s87]**, separada por no compartir base con las otras cuatro — **HECHA s89** |
| 6 | Ejes declarativos (`declareTrigger`, `declareFeedback`) + `capabilities` en el manifiesto + `ctx.store` + plugin de referencia + documentación **[s90]** |

**[s84] Dónde caen las correcciones de esta revisión:** el evento `plugins_changed` y su consumo en
el panel son de la **fase 3**, que es la que construye la pantalla desde donde se activa; el
etiquetado de recursos y eventos por (cliente, plugin) es de la **fase 4**, que introduce el registro
de capacidades y `push_plugin_event`, y ahí es donde tiene que nacer ya con el id de cliente, no
añadirse después. La validación de `entrypoint` se adelantó a la **fase 2** por ser un defecto vivo.

## Pendiente fuera de este spec

- **Nivel nativo (ABI)**: spec propia. Contrato en interfaz estilo C o virtual puro, versionada, sin
  tipos de la `std` cruzando la frontera de DLL. Sin hot-disable: desactivar exige reinicio.
- **Documentación de plugins**: **[s90] ya no es lo que decía este renglón.** `documentation/plugin-api.md`
  se escribió en la fase 2 (`5282d1f`) y no se ha tocado desde entonces, así que el problema no es que
  falte sino que **desinforma**: su tabla "Not available yet" da por no construidas las capacidades, el
  almacén, la pantalla de plugins y el modo seguro, que son las fases 3, 4 y 5. La fase 6 la reescribe
  entera, no la amplía. Dos sitios más envejecidos por la misma razón, y los dos se corrigen aquí:
  `control-api.md:241` afirma que el dispatch de `plugin_call` "is not implemented yet" (falso desde
  s86) y no nombra los campos `client` ni `ref`; y `manual/03-interface.md:104` lista **Network** como
  única sección del bloque Application, cuando la de Plugins existe desde s85. El manual, además, no
  menciona los plugins en ninguna de sus diez páginas: le falta la página del operador —instalar,
  activar, modo seguro— frente a `plugin-api.md`, que es la de quien escribe uno.
