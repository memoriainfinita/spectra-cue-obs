---
title: Capacidad `serial` para plugins (fase 5b del sistema de plugins)
date: 2026-08-08
session: 89
status: diseño ejecutado s89; smoke en vivo pendiente
parent: 2026-08-03-spectra-plugin-system-design.md
---

# Capacidad `serial` — fase 5b

Fase separada de la 5 en la auditoría de s87 (spec padre, corrección 1) por no compartir base
construible con `udp`, `tcp`, `fs` y `process`.

## Revisión: `write` sale del hilo de Qt (s125)

El hueco 3 se cerró acotando la escritura, no sacándola del hilo. La cota no bastó: medido en s102 y
remedido en s103, una petición lanzada dentro de una escritura de 2011 ms tardó 1810 ms. La cota real
no son 2 s, son `kWriteConstMs` (2000) + `kWritePerByteMs` (1) por byte sobre el techo de 64 KB, o sea
hasta ~67 s.

Cambia, y lo de abajo hay que leerlo con esto delante:

- `write` deja de ser síncrona. Contesta **en el `ref`**, con `{written}` o `{error}`, que es la regla
  que `fs` ya sigue para lo no acotado (`fs_capability.h`). Lo que sigue siendo síncrono es el
  rechazo: `bad_args`, `too_large`, `not_found` y `closed` se deciden sin tocar el cable. La tabla de
  Superficie de abajo dice "síncrono con plazo acotado"; ya no.
- El hueco 13 sigue en pie y decide el sitio: **ni el pool global**. `RealSerialPort` pasa a tener un
  hilo escritor propio además del lector, con cola, para que el orden de entrega sea el orden en el
  cable.
- Una escritura no puede sobrevivir a su puerto: el destructor cancela el IO y hace join de los dos
  hilos, y lo que quede en cola se descarta sin contestar, porque quien contestaría se va con él.

Sin coste de migración: **ningún plugin llamaba a `serial.write`** (única mención,
`examples/shot-log/README.md:26`).

## Revisión: huecos encontrados antes de ejecutar (s89)

| # | Hueco | Dónde se arregla |
|---|---|---|
| 1 | `list` en la capacidad rompe el target de tests, que no enlaza Win32 | Superficie |
| 2 | `open` asíncrono no puede devolver lo que dice el driver; `busy` prometido en el retorno | Superficie |
| 3 | `write` síncrono se cuelga bajo control de flujo y congela la UI de OBS | Lado real |
| 4 | `path` sin validar alcanza todo el espacio `\\.\`, discos crudos incluidos | Superficie |
| 5 | `write` entre `open` y su evento, sin definir | Superficie |
| 6 | Reabrir un `ref` vivo, sin definir (latente en `tcp`) | Superficie |
| 7 | `WriteFile` parcial | Lado real |
| 8 | Hilo lector posteando mientras se destruye el objeto | Lado real |
| 9 | Si cerrar produce evento `closed`, sin decir | Propiedad |
| 10 | Un `data` descartado es un agujero en un flujo, no un mensaje perdido | Tasa de eventos |
| 11 | `dev_server` tiene allow-list propia; sin `serial` la sonda no mide nada | Verificación |
| 12 | Parámetros de puerto sin conjuntos válidos | Superficie |

Segunda pasada, por escenarios:

| # | Hueco | Dónde se arregla |
|---|---|---|
| 13 | El hilo lector al `QThreadPool` global secuestraría hilos que `fs` necesita | Lado real |
| 14 | Sin política de timeouts de lectura, un evento por byte a 115200 | Lado real |
| 15 | `write` grande contra baudio lento vence siempre, con bytes ya emitidos | Superficie |
| 16 | Cableado y listas de fuentes de CMake, ausentes del spec | Cableado |
| 17 | `close` lo intercepta el registry; implementarlo sería código muerto | Superficie |
| 18 | Lectura y escritura sobre el mismo `HANDLE` desde dos hilos | Lado real |
| 19 | Desconexión física en marcha: qué queda en la tabla | Propiedad |
| 20 | `list` sin nombre de SetupAPI | Superficie |
| 21 | `real_serial_port.cpp` sin cobertura, sin decirlo con nombre | Verificación |
| 22 | Documentación de usuario: de la fase 6, no de esta | Verificación |
| 23 | `reload_plugin` con un puerto abierto, sin decir | Propiedad |

## Por qué es una fase propia

- Las obs-deps de Qt6 no traen Qt6SerialPort: el listado de
  `poc/.deps/obs-deps-qt6-2025-07-11-x64/lib/cmake/` no lo incluye (verificado s89).
- El plugin enlaza `Qt6 REQUIRED COMPONENTS Widgets Core Gui Network` (`host/CMakeLists.txt`, bloque
  `BUILD_SPECTRA_PLUGIN`).
- Todo lo demás de la capacidad sí comparte patrón con lo construido en s88.

## Base de implementación: Win32 crudo

Decisión del usuario s89, sobre tres opciones presentadas:

| Opción | Veredicto |
|---|---|
| Win32 crudo sobre `\\.\COMn` | **elegida** |
| Añadir Qt6SerialPort a las obs-deps | descartada: cambia la base sobre la que compila todo el plugin, y hoy no se puede verificar el resultado |
| Sin capa nativa, salir por `process` | descartada: depende de una herramienta externa, no da flujo de entrada continuo, y es un segundo camino para lo mismo |

Consecuencia asumida: `real_serial_port.cpp` es el mayor volumen de C++ nuevo que esta fase no podrá
ejercitar (ver Verificación). Queda aislado detrás del seam y solo existe en el target del plugin.

## Superficie

| Método | Forma | Args | Devuelve |
|---|---|---|---|
| `list` | síncrono, **por el seam** | — | `[{path, name}]` |
| `open` | asíncrono, con `ref` | `path` (obligatorio), `baud` (9600), `data_bits` (8), `parity` (`none`), `stop_bits` (1), `flow` (`none`) | ok; el resultado llega por evento |
| `write` | síncrono **con plazo acotado** | `ref`, `data` (array de enteros) | ok |
| `close` | verbo universal del registry (`close_ref`) | `ref` | ok |

`open` es asíncrono por la decisión de s87 (spec padre): nada que toque un driver corre síncrono en el
hilo Qt. `list` contesta en el acto, como `fs.list`.

Eventos emitidos: `open`, `data` (`{data: [...]}`), `closed` (`{error}`, vacío si el cierre fue limpio).
Son los de `tcp` salvo el primero: `connected` no describe abrir un puerto serie.

**[hueco 1] `list` sale por el seam, no de la capacidad.** `SerialCapability` compila dentro de
`spectra-host-tests`, que no enlaza Win32 ni Qt (`host/CMakeLists.txt`, fuentes de ese target), así que
leer el registro desde la capacidad rompería la suite entera en el primer build. La enumeración es
`SerialPortFactory::list()`; la implementación real lee `HKLM\HARDWARE\DEVICEMAP\SERIALCOMM` y el nombre
descriptivo de SetupAPI, ambos del SDK de Windows ya presente.

**[hueco 2] Qué contesta la llamada y qué contesta el evento.** `CreateFile` no tiene forma asíncrona:
la apertura ocurre en el hilo lector, así que el retorno de `open` no puede transportar lo que diga el
driver. Reparto:

- Retorno síncrono de `open`: `bad_args` (validación), `busy` (la tabla ya tiene ese `path` abierto).
- Evento `closed` con `error`: lo que responda el sistema, traducido al vocabulario compartido —
  `busy` (`ERROR_ACCESS_DENIED`), `not_found` (`ERROR_FILE_NOT_FOUND`), `denied` para el resto.

**[hueco 4] `path` se valida contra `COM<n>`** (sin distinguir mayúsculas). El espacio de nombres
`\\.\` no contiene solo puertos serie: `\\.\PhysicalDrive0` está ahí al lado. La confianza total en los
plugins es sobre lo que un plugin quiere hacer, no sobre lo que un error tipográfico alcanza a tocar
por una capacidad que se llama `serial`. Cualquier otra cosa es `bad_args`.

**[hueco 12] Conjuntos válidos**, todo lo demás `bad_args`: `baud` entero positivo; `data_bits` 5-8;
`parity` `none`/`even`/`odd`; `stop_bits` 1 o 2; `flow` `none`/`hardware`/`software`.

**[hueco 5] `write` entre `open` y su evento** devuelve `closed`: el `ref` existe y el puerto todavía no
es utilizable. El plugin espera el evento `open` antes de escribir.

**[hueco 15] Techo de escritura y qué significa vencer.** Máximo **64 KB por `write`**; por encima,
`too_large`. Aun dentro del techo, 64 KB a 9600 baudios son unos 66 segundos, así que el `timeout` del
hueco 3 es un final normal y no una rareza: cuando llega, **una parte de los bytes ya salió al
aparato**. El plugin no puede seguir escribiendo como si nada; lo correcto es cerrar y resincronizar.
No se extiende `CapabilityResult` para transportar cuántos bytes salieron: ese struct lo comparten las
nueve capacidades y el cambio no compensa por este caso.

**[hueco 17] `close` no se implementa en la capacidad.** `CapabilityRegistry::dispatch` lo intercepta y
llama a `close_ref` antes de que corra código de la capacidad (`capability_registry.cpp:29`), así que un
`if (c.method == "close")` en `SerialCapability::call` sería código muerto.

**[hueco 20] `name` nunca vuelve vacío**: si SetupAPI no da nombre descriptivo para un puerto, `name`
toma el valor de `path`.

**[hueco 6] Un `ref` ya abierto no se puede reabrir**: `bad_args`. `TcpCapability::do_connect` sí deja
pasar el duplicado y `do_write` acaba encontrando el primero de los dos; es un fallo latente allí que
no se copia aquí.

Fuera del alcance, por YAGNI:

- Partir la entrada por líneas o delimitador: el host no conoce el protocolo; lo hace el plugin en JS.
- Control manual de DTR/RTS y envío de break.
- Hotplug de puertos: `list` se pide cuando hace falta.

## Propiedad y exclusividad

Calcado de `TcpCapability` (`host/src/tcp_capability.cpp`, `host/include/spectra_host/tcp_capability.h`):

- Tabla de puertos abiertos por `(client, plugin, ref)` bajo mutex.
- `release(client, plugin)` cierra lo que corresponda al irse un panel o desactivarse el plugin, con la
  semántica de eje vacío = todos los valores que define `Capability::release`.
- `close_ref(client, plugin, ref)` para un puerto por handle.
- El handler del puerto captura `client`/`plugin`/`ref` por valor y comprueba que el registro siga vivo
  antes de emitir, como hace `TcpCapability::do_connect`.

Dos dueños del mismo COM se resuelven en dos capas: comprobación previa en la tabla **sobre todos los
dueños, no solo el que llama** (dos plugins distintos son el caso normal), como hace `UdpCapability`
con el bind, y el `ERROR_ACCESS_DENIED` de Windows debajo. Las dos dicen `busy` (`kErrBusy`,
`capability_registry.h:45`); la primera en el retorno y la segunda por evento, según el hueco 2.

**[hueco 23] `reload_plugin` cierra los puertos** por el mismo `caps_.release("", id)` con el que s88
decidió que un proceso hijo muere con su dueño (spec padre). No hay trabajo nuevo; faltaba decirlo.

**[hueco 19] Si el aparato desaparece en marcha** —un adaptador USB desenchufado— `ReadFile` falla y
sale `closed` con motivo, pero **la entrada sigue en la tabla** hasta que el plugin cierre. Un `write`
posterior devuelve `closed`, no `not_found`: el `ref` existe, lo que ya no está es el puerto. Es la
distinción que el vocabulario compartido hace entre las dos palabras, y el comportamiento de `tcp`.

**[hueco 9] Cerrar no produce evento.** Tras `close_ref` o `release` el registro ya no está en la tabla
y la comprobación de vivo del handler descarta lo que llegue, así que un plugin que cierra no recibe
`closed`. Es el comportamiento de `tcp`; estaba implícito y ahora está dicho.

## Seguridad

Sin cambios, y **ni siquiera hay que escribir el test**: `plugin_capability_needs_loopback`
(`bridge_routes.cpp:127-133`) es allow-list, `serial` no está en ella, y `test_bridge_routes.cpp:152`
ya afirma `REQUIRE(plugin_capability_needs_loopback("serial"))` desde la fase 4 —escrito antes de que la
capacidad existiera, junto a `fs` y `process` (verificado s89 al escribir el plan). La capacidad nace
solo-cabina y con la afirmación puesta.

## Lado real

`host/src/real_serial_port.h` / `.cpp`, solo dentro de `BUILD_SPECTRA_PLUGIN`:

- `CreateFile` con `FILE_FLAG_OVERLAPPED` sobre `\\.\COMn`.
- `SetCommState` desde un DCB construido con los parámetros de `open`; `SetCommTimeouts`.
- Hilo lector propio con `ReadFile` overlapped y un evento de cancelación; trozos de hasta 4 KB por
  evento emitido.
- Los eventos se marshalan al hilo Qt con `QMetaObject::invokeMethod`, para que el sink corra donde ya
  corre el resto del despacho de capacidades (`bridge_server.cpp:258`, citado en el spec padre).
- Cierre: señalar el evento de cancelación, `CancelIoEx`, join del hilo, `CloseHandle`.

**[hueco 3] La escritura se acota o congela OBS.** Con control de flujo por hardware, un aparato que
baja RTS deja `WriteFile` esperando indefinidamente, y `write` corre en el hilo Qt. s87 aprobó
`tcp.write` síncrono y esto se le parece solo por el nombre: `QTcpSocket::write` encola en un buffer y
vuelve, y un `HANDLE` de COM no. Se fija `WriteTotalTimeoutConstant`/`WriteTotalTimeoutMultiplier` en
`SetCommTimeouts` y el vencimiento devuelve `timeout` (`kErrTimeout`).

**[hueco 7] `WriteFile` puede escribir de menos**: se reintenta con el resto hasta agotar los bytes o
vencer el plazo del hueco 3. Un `ok` significa que salieron todos.

**[hueco 13] Un hilo propio por puerto, y nunca el pool global.** `FsCapability` recibe un `async` que
ejecuta en `QThreadPool::globalInstance()` (`plugin_main.cpp:322`) y se registra tres líneas antes que
esta capacidad, así que reutilizarlo es la salida natural y es un error: un hilo bloqueado en `ReadFile`
mientras el puerto viva ocupa un hilo del pool para siempre, y unos pocos puertos abiertos dejan a `fs`
sin dónde correr. El `CreateFile` es el primer acto de ese hilo propio, no una tarea del pool.

**[hueco 14] Los timeouts de lectura deciden si la capacidad sirve.** Sin política, `ReadFile` vuelve
con lo primero que llegue y a 115200 baudios eso puede ser un evento por byte, unos 11.000 por segundo:
la cola acotada de la fase 5 se pasaría la vida descartando **justo cuando más datos hay**, que es el
peor momento posible para tener agujeros. `COMMTIMEOUTS` se configura para acumular lo que llegue en una
ventana corta con tope total, de modo que se emite **un evento por lectura, no por byte**.

**[hueco 18] Un `OVERLAPPED` y un evento por operación.** Lectura y escritura tocan el mismo `HANDLE`
desde dos hilos distintos, que es legal precisamente mientras cada operación lleve su propia estructura;
compartirla es la forma clásica de que dos operaciones se pisen y una se quede colgada.

**[hueco 8] El hilo lector se une antes de que muera el `QObject`.** Qt retira los eventos ya encolados
hacia un objeto destruido, pero eso no cubre un hilo que sigue vivo posteando durante la destrucción.
El destructor cancela, hace join y solo entonces suelta el resto.

## Tasa de eventos

Nada nuevo en el mecanismo. Los eventos salen por `push_plugin_event` y entran en la cola acotada por
`(cliente, ref)` construida en la fase 5, así que un aparato que hable sin parar ya está gobernado.

**[hueco 10] Lo que significa un descarte aquí no es lo que significaba en `udp`.** Un datagrama
perdido es un mensaje que no llegó; un `data` perdido de un puerto serie es **un agujero en mitad de un
flujo**, y lo que sigue parece contiguo sin serlo. El aviso de cuántos se perdieron, que la fase 5 ya
entrega, es el único modo que tiene el plugin de saber que debe resincronizar por su delimitador en vez
de seguir parseando. Va documentado con la capacidad, no solo con la cola.

## Cableado

**[hueco 16]** Ausente de la primera versión del spec, y es donde se pierde una tarde: algo compila en
un target y falta en el otro.

- `plugin_main.cpp`: un `RealSerialPortFactory g_serial_factory` global junto a los de udp/tcp/process
  (`plugin_main.cpp:89-91`) y un `caps.add("serial", …)` en el mismo bloque de registro.
- `host/CMakeLists.txt`, fuentes de **`spectra-host-tests`**: `src/serial_capability.cpp` y
  `tests/test_serial_capability.cpp`.
- `host/CMakeLists.txt`, fuentes de **`spectra-obs`**: `src/serial_capability.cpp` otra vez, más
  `src/real_serial_port.cpp` y su `.h` si lleva `Q_OBJECT`, que es como están listados
  `real_udp_socket.h`, `real_tcp_connection.h` y `real_child_process.h` para AUTOMOC.
- Nada en `plugin_manifest.cpp`: los manifiestos no declaran capacidades (verificado s89), coherente con
  la confianza total del spec padre.

## Verificación

1. Tests de host contra un fake `SerialPort` **y un fake `SerialPortFactory` con `list()`**, con el
   molde de `tests/test_tcp_capability.cpp`. Uno de ellos afirma que `serial` **no** está en la
   allow-list de `plugin_capability_needs_loopback`, en vez de darlo por hecho.
2. Sonda CDP offline contra `dev_server` con la capacidad fingida, y comprobación en negativo con
   `tools/debug/negcheck.py`.
3. Smoke en vivo: **no en esta fase**. El usuario está en remoto en s89 y no puede instalar drivers ni
   enchufar hardware. Sale como TODO propio de `state.md`.

**[hueco 11] El fixture necesita trabajo propio.** `dev_server.py:95` lleva su propia allow-list de
capacidades (`store`, `obs`, `midi`, `http`, `udp`, `tcp`, `fs`, `process`): sin añadir `serial` ahí, la
sonda mide `unknown_capability` y no el producto. Con las dos reglas de s88: el fixture es instrumento
de la sonda y **no se retrocede en `negcheck`**, y ninguna comprobación afirma estado que ponga el
propio fixture.

**No hay trabajo en JS.** `plugin_api.js` entrega las capacidades por un `Proxy` genérico y su propio
comentario dice que la lista de nombres no está ahí a propósito (`plugin_api.js:82`), así que `serial`
es alcanzable desde un plugin sin tocar el panel. Lo confirma también que `ctx.capability` no valida
nombres: el nombre desconocido lo rechaza el host.

Plan del smoke diferido, para cuando se pueda:

- com0com (par de puertos virtuales enlazados, mismo papel que loopMIDI en s75) para datos reales en
  las dos direcciones.
- El COM3 real de la máquina (`Intel(R) Active Management Technology - SOL (COM3)`, presente y en
  estado OK, verificado s89) para `list` y para provocar `busy` al segundo `open`.

**[hueco 21] Lo que queda sin cobertura, con nombre.** `real_serial_port.cpp` entero: cae fuera del
target de tests como el resto de los `real_*` (hueco general anotado en s87) y su única cobertura
prevista es el smoke diferido. Hasta que ese smoke ocurra, la fase entrega **la capacidad verificada
contra el fake y el camino al hardware sin ejercitar ni una vez**. Es el mismo estado en que s87 dejó
dos líneas de `bridge_server.cpp` antes de engancharlas al smoke de la fase 5, con la diferencia de que
aquí son unas trescientas.

Dos límites heredados que aquí aplican igual:

- Al ser solo-cabina, un panel de LAN no puede ejercitar `serial`, así que la prueba con dos paneles
  solo comprueba el 403, como pasó con `fs` y `process` en s88.
- El camino de la gracia de presencia comparte `release` con desactivar y no se ejercita por separado,
  por la misma razón que en s88: el dock no se puede cerrar desde CDP.

**[hueco 22] Sin documentación de usuario en esta fase.** La documentación del sistema de plugins es
trabajo de la fase 6 según el spec padre, y `serial` entra ahí con el resto del catálogo. Es una
decisión, no un olvido.
