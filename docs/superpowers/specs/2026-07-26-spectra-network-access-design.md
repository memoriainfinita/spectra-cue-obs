---
date: 2026-07-26
topic: spectra network access (panel visible en la LAN)
status: approved
---

# Acceso por red al panel de spectra

## Objetivo

El panel del plugin, hoy solo accesible en `127.0.0.1`, pasa a ser accesible desde
cualquier navegador de la LAN en `http://<ip-del-PC>:<puerto>/`, con el mismo control
total que el dock. Patrón "dev server visible en la red" (Vite/Jupyter).

## Alcance

Dentro:
- Bind del bridge a todas las interfaces IPv4.
- Ampliar la allowlist de `Host` a las IPs LAN del propio equipo.
- Puerto por defecto configurable.
- Mostrar/inyectar la URL de red (log de OBS + etiqueta en el panel).

Fuera (descartado por el usuario en brainstorming):
- Toggle de activación / opt-in.
- PIN o contraseña.
- Roles vista/control.
- mDNS, QR.
- Acceso fuera de la LAN (internet).
- Abrir el puerto en el firewall automáticamente (ver "Firewall").

## Fuente de verdad: las IPs LAN del equipo

Una única función pura enumera las direcciones IPv4 no-loopback de las interfaces activas
(`QNetworkInterface`), excluyendo loopback y bajas. Su salida alimenta tres cosas:
1. La allowlist de `Host` (qué peticiones se aceptan).
2. Las URLs que se loguean y se inyectan en el panel.
3. La verificación.

Se listan **todas** las IPv4 candidatas (puede haber varias: Ethernet, WiFi, y adaptadores
virtuales de WSL/Hyper-V/VirtualBox). No se intenta adivinar "la buena": se muestran todas y
el usuario elige la de su red. Función testeable a partir de una lista de interfaces de entrada.

## Comportamiento

- El bridge escucha en `QHostAddress::AnyIPv4` desde el arranque (hoy
  `QHostAddress::LocalHost`, `bridge_server.cpp:59`). Cualquier navegador de la LAN abre la
  URL y obtiene el panel completo con control total.
- Sin toggle ni PIN. Red de confianza asumida.
- Multi-cliente ya soportado: `sse_clients_` es un `std::vector` y cada evento se emite a
  todos en bucle (`bridge_server.cpp:342`), y `/api/snapshot` es sin estado. El dock y los
  navegadores son clientes del mismo estado, sin trabajo nuevo.

## Allowlist de Host (arreglo obligatorio)

`bridge_routes.cpp:7` (`host_ok`) hoy devuelve `forbidden` salvo que el header `Host` sea
`127.0.0.1[:puerto]` — un guard anti DNS-rebinding. Con el bind a la LAN, un cliente remoto
envía `Host: 192.168.x.x:4470` y sería rechazado con 403.

Arreglo: `host_ok` acepta el `Host` si su hostname es `127.0.0.1`, `localhost`, o **una de las
IPs LAN enumeradas** del equipo. Rechaza cualquier otro hostname (mantiene la protección
anti-rebinding: un nombre DNS arbitrario que resuelva a la IP sigue bloqueado). Esto exige
pasar el conjunto de hosts permitidos a `route_request`/`host_ok` (cambio de firma).

## Puerto

- Campo nuevo `network_port` en `AppSettings` (`app_settings.h` / `app_settings.cpp`),
  persistido en `settings.json`. Default `4470` (evita el `4455` de obs-websocket).
- Backcompat: `settings.json` existente sin el campo → `j.value("network_port", 4470)` da el
  default. Sin migración (mismo patrón que el resto de campos).
- El usuario cambia el puerto editando `settings.json`.
- Si el puerto está ocupado al arrancar: fallback a puerto efímero (`listen(AnyIPv4, 0)`) para
  que el dock siga funcionando, con aviso en el log de OBS
  (`network port 4470 in use, using <n>; change network_port in settings.json`).
- `port()` ya devuelve `server_->serverPort()` (el puerto realmente enlazado, incluido el de
  fallback) y `url()` = `http://127.0.0.1:<port>/`. **`url()` se mantiene en loopback**: es la
  que carga el dock (`plugin_main.cpp:205`) y debe seguir siendo local. Las URLs LAN son un
  cálculo aparte (sección siguiente), no salen de `url()`.

## Descubrimiento de la URL

- Al arrancar, con las IPs LAN enumeradas, loguear la(s) URL(s) de red en el log de OBS
  (`spectra: panel on http://192.168.x.x:<puerto>/`), una por IP candidata.
- Inyectar la(s) misma(s) URL(s) en el HTML servido, con el mismo mecanismo del token
  (`inject_token`, `bridge_routes.cpp:78`): un placeholder sustituido en `index.html`. Es la
  única vía para que el panel muestre la URL LAN aunque se vea desde el dock (donde
  `window.location` es 127.0.0.1, inútil para compartir).
- Mostrar esa URL en una etiqueta dentro del panel, para leerla desde el móvil sin mirar el log.

## Firewall (fuera de alcance, documentado)

El primer bind a interfaz no-loopback hace que Windows bloquee las conexiones entrantes de la
LAN hasta que exista una regla de firewall (o el usuario acepte el prompt de OBS al arrancar).
No se automatiza en esta feature. Se documenta en la doc de usuario: si el móvil no conecta,
permitir OBS/el puerto en el Firewall de Windows.

## Lo que no cambia

- El token servido en el HTML se mantiene (protege contra CSRF de otras webs; no separa
  dispositivos dentro de la LAN, lo cual es intencional con el modelo abierto).
- El confinamiento de estáticos (`resolve_static`, `bridge_routes.cpp`) se mantiene.
- Core sin tocar. Solo `host`.

## Seguridad

Consecuencia asumida y permanente: con el bind a la LAN, cualquier dispositivo de la red puede:
- Dirigir el show (GO, disparar/parar cues).
- Editar el show en memoria (`new_show`, `edit_cue`, add/remove/move cue, buses, botones...).
- Leer la media de las cues del show vía `/api/media` (acotado al `target` de una cue por
  `cue_id`, no rutas arbitrarias; `begin_serve_media`).

El token no separa dispositivos de la LAN (va en el HTML servido a todos). Se acepta bajo el
supuesto de red de confianza. Si en el futuro se quiere endurecer, el punto de extensión es el
PIN/roles descartado aquí.

### Comandos restringidos a loopback (arreglo incluido)

Cuatro comandos pasan por un dispatch especial (`bridge_server.cpp:158-161`) y o bien abren un
diálogo modal **en la pantalla de la máquina de OBS**, o bien tocan el sistema de archivos por
ruta del cliente: `pick_file` e `import_media` (`QFileDialog`, `bridge_server.cpp:308,322`),
`open_show` (diálogo si no hay ruta; con ruta leería un archivo arbitrario del host) y
`save_show` (guardar-como). Un cliente LAN podría hacer aparecer diálogos sobre el operador en
pleno show, o leer/escribir rutas del host.

Arreglo: los cuatro se **restringen a loopback**. El dato fiable es la dirección del peer del
socket (`sock->peerAddress().isLoopback()`), no el header `Host` (controlado por el cliente).
Un cliente LAN recibe error controlado (`local only`). El dock y un navegador en la propia
máquina siguen abriendo/guardando/importando. Desde la LAN quedan GO, disparo y edición en
memoria; abrir/guardar/importar el show son tareas de cabina (loopback). Un predicado puro
`command_needs_loopback(cmd)` decide, y `handle` lo combina con el peer del socket.

## Limitación conocida

La enumeración de IPs y la allowlist se calculan una vez al arrancar el bridge. Si la IP LAN
del equipo cambia después (reconexión WiFi, VPN), la URL mostrada y la allowlist quedan
obsoletas hasta reiniciar OBS. Aceptable para un equipo de show (IP estable). No se re-enumera
en caliente en esta feature.

## Archivos afectados

- `host/src/bridge_server.cpp` — bind a `AnyIPv4`, puerto desde settings, fallback, enumeración
  de IPs, inyección de URLs, `url()`/`port()` con el puerto real.
- `host/include/spectra_host/bridge_server.h` — firma para recibir el puerto.
- `host/src/bridge_routes.cpp` + `host/include/spectra_host/bridge_routes.h` — `host_ok` con
  allowlist de IPs; `route_request` recibe los hosts permitidos y expone si la petición vino por
  loopback; placeholder de URL en el HTML. Actualizar los llamadores y tests de `route_request`
  por el cambio de firma.
- Dispatch de comandos (`bridge_server.cpp` / `bridge_commands.cpp`) — `pick_file`,
  `import_media` y el guardar-como sólo se ejecutan si la petición vino por loopback.
- `host/include/spectra_host/app_settings.h` + `host/src/app_settings.cpp` — campo
  `network_port` (default 4470) en el round-trip JSON.
- `host/tests/test_app_settings.cpp` — cobertura del campo nuevo (default + round-trip).
- `host/src/plugin_main.cpp` — pasar `g_settings.network_port` al bridge.
- Panel (UI) — etiqueta con la URL de red (desde el valor inyectado).

## Verificación

- `test_app_settings`: default `4470` y round-trip del campo nuevo.
- Enumeración de IPs LAN: función pura, a partir de una lista de interfaces de entrada
  (filtra loopback e interfaces bajas, se queda con IPv4). Casos: sin NICs, una NIC, varias.
- `host_ok`: acepta `127.0.0.1`, `localhost` y las IPs enumeradas con y sin puerto; rechaza un
  hostname arbitrario y un `Host` ausente.
- Gating por loopback: `pick_file`/`import_media`/guardar-como devuelven error si la petición no
  vino por loopback; se ejecutan si vino de `127.0.0.1`.
- Bind: `AnyIPv4` + puerto fijo; fallback a efímero si el puerto está ocupado; `url()`/`port()`
  reflejan el puerto real.
- Real: abrir la URL de red desde otro dispositivo de la LAN y dirigir el show (tras permitir
  el puerto en el Firewall de Windows).
