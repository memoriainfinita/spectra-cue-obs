---
created: 2026-07-27
revised: 2026-08-03 (sesión 83) — auditado contra el código en `26da3a4`; ver "Revisión 2026-08-03"
status: diseño (análisis, sin implementación)
responde-a: plan de trabajo sesión 62, punto 6 (ejes de extensibilidad); TODO "Ejes de extensibilidad de spectra"
origen: decisiones del usuario en la sesión 71 + docs/diseno.md §2/§7 + core/include/spectra/cue_type.h
---

# Ejes de extensibilidad de spectra — análisis y mapa

## Revisión 2026-08-03 (sesión 83): el árbol se movió bajo el análisis

El análisis se escribió en s71 (2026-07-27). Entre s72 y s82 se construyeron el runtime de
integraciones (s72-s75), la documentación (s76) y el slice de UX (s78-s81). Auditoría del spec
contra el código en `26da3a4`; las correcciones van marcadas en su sección con **[s83]**.

| # | Corrección | Sección afectada | Efecto |
|---|---|---|---|
| 1 | La única pieza nativa del v1 ya existe (runtime MIDI/OSC/HTTP bidireccional) | Conjunto v1 fundacional | El v1 pasa a ser loader + JS + persistencia; sin C++ nuevo de runtime |
| 2 | `control-surface` ya está construido host-side (feedback s74); MIDI learn no estaba contemplado | Veredicto §2 | Eje sube de diferido a candidato v1 |
| 3 | No hay un cue-type genérico de integración: son tres cue-types y los destinos viven en el show | Veredicto §1, Ciclo de vida | Contradice "lo operativo va a app settings"; decisión pendiente |
| 4 | `AppSettings` es un struct cerrado que descarta claves desconocidas | Ciclo de vida | Persistencia de plugins exige trabajo nativo nuevo, no previsto |
| 5 | Los puntos de inserción de `ui-surface` están identificados, y el slice de UX impuso reglas de estilo que un plugin debe cumplir | Veredicto §3 | Amplía el contrato de `ui-surface` |
| 6 | `event-consumer` y `language-pack` ganaron base; `theme` queda bloqueado | Veredicto §3/§4 | Reordena el roadmap |
| 7 | La mitad "bridge" de la documentación de nivel 1 ya está escrita | Relación con el diseño | Queda solo documentar el host de extensión |

## Objetivo

Definir la superficie de plugins de spectra: qué puede añadir un tercero, por qué mecanismo y
con qué horizonte. Entregable de análisis, sin código. Base directa para la futura documentación
de plugins (el otro TODO abierto: docs de usuario + API de control del bridge).

## Alcance (decisiones del usuario, sesión 71)

- **Entregable**: análisis + mapa de ejes en documento. Sin tocar código.
- **Visión**: los plugins dan a los usuarios la posibilidad de añadir cosas a spectra —
  funcionalidades nuevas o lo que se les ocurra— de forma contenida, toggleable y útil, al estilo
  de Obsidian.
- **Modelo de plugin**: formato propio de spectra (directorio + manifiesto propio), independiente
  del sistema de plugins de OBS. Refina lo que decía `diseno.md` §2 ("un plugin externo de OBS
  registra cue-types vía Vendor API"): el eje principal deja de ser el .dll de OBS de un tercero y
  pasa a ser un plugin propio cargado por spectra.
- **Criterio**: lo mejor para la app, app robusta y completa, no un MVP con funcionalidades añadidas
  después.

## Modelo de dos niveles

Un mismo manifiesto, dos niveles de plugin.

| | Nivel 1: JS-en-panel | Nivel 2: Nativo |
|---|---|---|
| Corre en | El panel CEF (renderer) | Proceso de OBS (.dll con ABI propia de spectra) |
| Habla con el core por | El bridge (API pública) | Enlace directo contra cabeceras públicas |
| Para qué | UI, triggers, cues de integración (OSC/MIDI/HTTP), comandos, settings | Cue-types que necesitan libobs/GPU, extensión de core |
| Barrera / confianza | Baja, mediado por el bridge | Alta, confianza total |
| Caso común | Sí (la mayoría de "lo que se les ocurra") | No, reservado |

El nivel 1 tiene una superficie de plugin de **dos mitades**, y conflatar las dos oculta trabajo:

- **El bridge** (comandos entrantes + stream de eventos saliente): hablar con el core. Enlaza con el
  TODO de documentar el bridge como superficie de control.
- **Un host de extensión en el panel**: registrar contribuciones dentro de la app viva (montar una
  vista, añadir un command, un status-widget, un campo de inspector). Es el equivalente JS del
  registro del core (`CueTypeRegistry`) y **hoy no existe**: es componente nuevo del v1. El bridge no
  monta UI; el host de panel no ejecuta lógica de show.

## Frontera de tiempo de vida: panel vs show

Invariante de `diseno.md` §5: si el panel (CEF) muere o se recarga, el show sigue sonando. De ahí
una regla dura para los plugins, y la corrección de fondo de este análisis:

- Todo lo que afecta a la salida del show **en el momento de disparo o por tick** se ejecuta en el
  **host** (nativo). El plugin de nivel 1 solo aporta **datos/configuración** (mapeos, params) o UI;
  no ejecuta el efecto del show.
- Consecuencias directas: la emisión de las cues de integración (OSC/MIDI/HTTP) y la evaluación de
  los triggers ocurren host-side; el plugin declara el mapeo. spectra aporta un **runtime nativo
  bidireccional** (MIDI/OSC/HTTP) compartido por `trigger-source` (entrada) y `cue-type de
  integración` (salida). La composición de una `automation-target` es host-side por la misma razón
  (la de pan/volumen de la s70 ya se compone en el hilo del motor).
  **[s83] El runtime nativo bidireccional ya existe**: salida `real_osc_sender.cpp` (s72),
  `real_midi_sender.cpp` (RtMidiOut + hotplug, s74) y `real_http_sender.cpp` (QNAM en hilo GUI, s75);
  entrada `real_trigger_input.cpp` + `trigger_dispatch.cpp` (s73). La regla de esta sección se cumple
  hoy sin plugins: la emisión y la evaluación de triggers ya ocurren host-side.
- Los `event-consumer` en JS y toda la UI son **panel-lifetime**: corren solo con el panel vivo. No
  pueden portar lógica crítica del show; sirven para reaccionar en la UI, no para automatizar la
  ejecución.

## Ciclo de vida contenido y toggleable

Común a ambos niveles, estilo Obsidian.

- Instalación por carpeta: `plugins/<id>/` con `manifest.json` + entrypoint. Sin marketplace en v1.
  El manifiesto discrimina **nivel** (1 JS / 2 nativo) y **entrypoint** (módulo JS / nombre de lib).
- Pantalla de plugins: lista, enable/disable por plugin, acceso a los settings de cada plugin.
- **Versionado de la API de plugin**: el manifiesto declara la versión de API/schema que requiere y
  la versión mínima de spectra, con el mismo criterio de migraciones hacia adelante del show file
  (`diseno.md` §3) y del descriptor de propiedades (§2). Ids de plugin únicos; colisión de ids de
  command/surface entre plugins = regla de resolución explícita (a fijar en la spec de
  implementación: el primero gana o se rechaza el segundo).
- **Aislamiento de errores** (distinto por nivel, no una promesa uniforme):
  - Nivel 1 (JS): las llamadas van mediadas por el bridge y aisladas; el fallo del plugin o la
    muerte del panel no tumban el motor (garantía estructural de §5).
  - Nivel 2 (nativo): aislamiento **best-effort** — el core envuelve las llamadas al plugin como ya
    hace con el `start()` de cue-types de terceros (§5), pero un crash nativo puede afectar al
    proceso de OBS. No hay hot-disable seguro de una .dll: enable/disable de un plugin nativo toma
    efecto **al reiniciar**.
  - Modo seguro que arranca sin plugins.
- **Activación/desactivación limpia**: un plugin de nivel 1 expone `activate`/`deactivate`; al
  desactivarlo el host desmonta sus contribuciones (vistas, commands, widgets) y cancela sus
  suscripciones — hot-disable real. El nivel 2 no lo tiene (desactivar exige reinicio).
- **Autoridad y confianza**: un plugin de nivel 1 corre en el contexto del panel y hereda la
  **autoridad completa del bridge** (el token vive en el panel, s69). Puede hacer todo lo que el
  panel puede. El scoping de capacidades por plugin queda **fuera de v1** (ver Límites y riesgos).
  Nivel 2 es confianza total por definición.
- El estado activado/desactivado y los settings de cada plugin persisten en **app settings**, no en
  el show file (el show es contenido artístico; los plugins son operativos — criterio de
  `diseno.md` §3).
  - **[s83] `AppSettings` no tiene hoy dónde guardarlo, y perdería lo que se le escriba.**
    `app_settings_from_json`/`to_json` (`host/src/app_settings.cpp:21-44`) son una whitelist de 7
    campos: cualquier clave desconocida en `settings.json` desaparece en el primer round-trip, y el
    fichero se reescribe entero al cambiar el puerto de red (`plugin_main.cpp:124`). Guardar el
    enable/disable y los settings por plugin exige una sección namespaced nueva y decidir el
    comportamiento ante claves no reconocidas (preservarlas vs descartarlas). **Es trabajo nativo del
    v1 que este análisis no había contado.**
  - **[s83] El precedente ya tomado va en sentido contrario.** Los destinos con nombre OSC/MIDI/HTTP,
    los triggers y el feedback —todos operativos por el criterio de esta sección— se guardan **en el
    show** (`core/include/spectra/show.h:161-165`), y el diálogo de configuración los etiqueta como
    bloque `show` frente a `application` (`host/data/ui/settings_nav.mjs:10-18`). Antes de escribir el
    loader hay que decidir dónde caen los settings de plugin y si un plugin puede definir destinos.

## Catálogo de extension-points

Puntos de extensión candidatos, en cuatro familias. El veredicto (mecanismo / horizonte / contrato)
va en la sección siguiente.

1. **Cue / motor**: cue-type (nativo/JS), cue-type de integración, automation-target,
   next-action / group-mode.
2. **Entrada / control**: trigger-source, control-surface.
3. **UI / experiencia**: ui-surface / view, command, inspector-contribution, property-field-kind,
   status-widget, theme / appearance, plugin-settings, language-pack.
4. **Core / datos**: event-consumer / hook, persistence-hook, importer / exporter.

Base existente: el cue-type es hoy el único eje real, vía `CueTypeRegistry::register_type` con
`PropertyDescriptor` para que la UI genere el inspector sin HTML inyectado
(`core/include/spectra/cue_type.h`).

## Veredicto por eje

Horizonte: **v1 fundacional** = espina mínima para que el sistema de plugins sea coherente (no un
MVP); **diferido** = valioso, sobre la base ya probada; **no-eje** = no exponer.

### 1. Cue / motor

| Eje | Mecanismo | Horizonte | Contrato |
|---|---|---|---|
| cue-type de integración | Servicio nativo + JS declara | v1 | Declara el mapeo (dirección OSC/MIDI/HTTP, valor); la emisión la ejecuta el runtime nativo host-side al dispararse (invariante §5) |
| cue-type nativo | Nativo (ABI) | diferido | El registry ya existe interno; exponerlo a terceros como ABI estable es trabajo aparte (ver Límites y riesgos) |
| automation-target | JS declara + host consume | diferido | Registra destino de lane (extiende `automation_target_range` de s70); la composición por tick es host-side |
| next-action / group-mode | — | no-eje | Se queda en el core: tocar el secuenciador rompe determinismo y tests. No se expone |

Nota (cue-type de nivel 1): un plugin JS **no registra un `CueType` propio** en el core (es C++).
Declara un **binding** sobre un cue-type genérico nativo que provee spectra (protocolo + dirección +
valor), parametrizado vía params; el registro en `CueTypeRegistry` sigue siendo del host.

**[s83] El cue-type genérico no existe: son tres, y no son parametrizables desde JS.** `osc`, `midi`
y `http` se registran uno a uno en `plugin_main.cpp:146-163`, cada uno con su sender inyectado por
constructor, y el registro es una lista fija en tiempo de carga del módulo. Los params sí son opacos
por cue-type, así que la mitad "declarativa" del contrato se sostiene; lo que no existe es un punto
donde un plugin añada un protocolo nuevo sin C++. Dos caminos para el v1, a decidir:
(a) generalizar los tres a un cue-type de integración parametrizado por descriptor, o
(b) aceptar que el conjunto de protocolos es cerrado y que el plugin solo declara destinos y mapeos
sobre los tres existentes. La opción (b) es mucho menos trabajo y cubre el caso común; la (a) es la
que cumple literalmente lo que dice este análisis.

### 2. Entrada / control

| Eje | Mecanismo | Horizonte | Contrato |
|---|---|---|---|
| trigger-source | Servicio nativo + JS declara | v1 | El runtime MIDI/OSC nativo escucha; el plugin declara el mapeo evento→cue, evaluado en el host (punto 7 del plan) |
| control-surface | Servicio nativo + JS | diferido → **[s83] candidato v1** | Control continuo con feedback (fader→bus, LEDs/motores); bidireccional |

**[s83] `control-surface` se dio por diferido porque su servicio nativo no existía. Existe.**
`FeedbackBinding` (`show.h:114`) + `FeedbackDriver` (`host/src/feedback.cpp`, s74) ya se suscriben al
EventBus y encienden LEDs por el `MidiSender`, con smoke en vivo contra puerto real. Lo que queda del
eje es que un plugin **declare** bindings, no construir el runtime. Baja de coste lo suficiente como
para reconsiderar su horizonte al fijar el conjunto v1.

**[s83] Falta un mecanismo del que este análisis no se enteró: el MIDI learn.** El bridge expone
`learn_start` / `learn_stop` / `learn_poll` (`host/src/bridge_commands.cpp:563-571`), que es como se
configura hoy un trigger sin teclear bytes a mano. Un `trigger-source` de plugin querrá reutilizarlo:
entra en el contrato del eje.

### 3. UI / experiencia

| Eje | Mecanismo | Horizonte | Contrato |
|---|---|---|---|
| command | JS | v1 | Acción con id + label, invocable por paleta/atajo (el teclado ya es asignable, §4) |
| ui-surface / view | JS | v1 | Monta una vista/pestaña/dock propio en el panel; sin lógica de show, habla por el bridge |
| plugin-settings | JS | v1 | Panel de ajustes propio; persiste en app settings (parte del ciclo de vida) |
| inspector-contribution | JS | diferido | Campos/pestañas extra en el inspector de una cue |
| property-field-kind | JS + descriptor | diferido | Amplía el vocabulario de `kind` (color-picker, editor de curva...) |
| status-widget | JS | diferido | Pieza en la barra de transporte (reloj, cuenta atrás, estado de red) |
| theme / appearance | JS/CSS | diferido **[s83] bloqueado** | Restyle del panel |
| language-pack | JSON | diferido **[s83] coste bajo** | Set de strings (i18n ya externalizado desde el día uno, §4) |

**[s83] Los tres puntos de inserción de `ui-surface` están identificados, y los tres son arrays fijos**:
pestañas del sidebar (`host/data/ui/sidebar.js:236-242`, tres literales), pestañas del panel inferior
(`resolveBottomTab`, `host/data/ui/layout.mjs:77`, cadena de ifs) y secciones del diálogo de
configuración (`SETTINGS_SECTIONS`, `host/data/ui/settings_nav.mjs:10-18`). La tercera es además el
sitio natural de la pantalla de plugins y de `plugin-settings`: ya está partida en bloques
`show`/`application` y su modelo es puro y testeable.

**[s83] El slice de UX (s78-s81) creó reglas que una UI de plugin tiene que cumplir**, y que no
existían al escribir este análisis. El contrato de `ui-surface` y de `command` deja de ser "monta una
vista" y pasa a incluir: texto visible solo desde `strings.json` (ningún literal de interfaz en un
`.js`, corregido en s81); glifos por `ui_icons.mjs` / `cue_icons.mjs`, nunca caracteres sueltos;
ningún `<select>` nativo (`dropdown.js`, 9 migrados en s81); diálogos por `modal.js`, cuya trampa de
foco filtra por `tabIndex >= 0`; teclas consumidas con `stopPropagation`, porque `key_gate.mjs`
clasifica una flecha sobre un `BUTTON` como global y movería el playhead; y colores por variables CSS
con contraste AA medido. Sin esto, un plugin conforme al análisis produciría UI que desentona y que
además rompe atajos.

**[s83] `theme` queda bloqueado por deuda propia, no por diseño**: hay al menos 15 reglas de color en
hex fijo fuera del sistema de variables en `styles.css` (TODO abierto, recuento no definitivo). Hasta
cerrarlo, un tema de plugin solo repintaría parte del panel.

**[s83] `language-pack` es hoy casi gratis**: `strings.json` es un fichero plano ya organizado por
familias de prefijo y es la única fuente de texto visible. El eje se reduce a fusionar un JSON.

### 4. Core / datos

| Eje | Mecanismo | Horizonte | Contrato |
|---|---|---|---|
| event-consumer / hook | JS (panel-lifetime) | v1 | Se suscribe al stream de eventos del core (SSE del bridge, ya existe); solo con el panel vivo, no para lógica crítica del show |
| importer / exporter | JS | diferido | Traduce shows/media de otros formatos (QLab/LiSP) a comandos del bridge |
| persistence-hook | JS | diferido (con cautela) | Guarda datos propios del plugin en una sección namespaced del show, sin tocar params de cue (preserva la opacidad por cue-type) |

**[s83] `event-consumer` ya tiene consumidor de referencia y banco de pruebas.** `log_buffer.mjs` +
la pestaña Log (s80) son exactamente la forma del eje: suscripción al stream, filtrado de los eventos
de alta frecuencia (`cue_progress`, `bus_level`, que llegan a decenas por segundo), severidad y
recorte. Dos cosas que el contrato del eje debe heredar: **el filtro de alta frecuencia no es opcional**,
y el enganche va en `onEvent`, no en `applyEvent`, que no ve `show_loaded`/`show_edited` y recibe
desordenado lo encolado durante un resync. `dev_server` tiene `_emit_event` (dev-only, s80) para
ejercitarlo offline.

## Conjunto v1 fundacional

La espina robusta de extremo a extremo, no un MVP: loader + ciclo de vida + los ejes marcados v1:
`command`, `ui-surface`, `plugin-settings`, `event-consumer`, `trigger-source`, `cue-type de
integración`. Con eso un plugin ya puede ver, mostrar, reaccionar, disparar y actuar. El resto queda
mapeado como roadmap, no como deuda.

`trigger-source` y `cue-type de integración` comparten un requisito nativo nuevo: el **runtime
bidireccional MIDI/OSC/HTTP** en el host (entrada + salida). Es la única pieza nativa del v1; el
resto del v1 es JS.

**[s83] CORRECCIÓN PRINCIPAL: ese runtime ya está construido, con smoke en vivo, entre s72 y s75.**
Salida OSC (s72), entrada MIDI+OSC (s73), salida MIDI + feedback (s74), salida HTTP (s75); MIDI-in
end-to-end verificado en s75 con loopMIDI. El párrafo de arriba describía el mayor bloque de trabajo
nativo del v1 y **ya no queda nada de él por hacer**.

Reparto real del v1 tras la corrección:

| Pieza | Estado en `26da3a4` | Lenguaje |
|---|---|---|
| Runtime MIDI/OSC/HTTP bidireccional | **hecho** (s72-s75) | — |
| Ejecución host-side de triggers y cues de integración | **hecho** (s73/s74) | — |
| Persistencia de plugins (enable/disable + settings) | **no existe**, y `AppSettings` descarta lo desconocido | C++ |
| Loader + ciclo de vida + manifiesto + pantalla de plugins | no existe | C++ (descubrimiento) + JS (pantalla) |
| Host de extensión del panel | no existe | JS |
| `command`, `ui-surface`, `plugin-settings`, `event-consumer` | no existen | JS |
| Declaración de `trigger-source` / integración por un plugin | no existe (el runtime sí) | JS |

La única pieza nativa pendiente pasa a ser **la persistencia**, no el runtime. El v1 es
mayoritariamente JS, más de lo que este análisis suponía.

## Rechazos explícitos

- **next-action / group-mode**: no se exponen como eje. El secuenciador es núcleo; su determinismo y
  su suite de tests dependen de que los modos sean cerrados.
- **persistence-hook**: no acceso a los params de cue. Datos del plugin en sección namespaced del
  show, para preservar la opacidad por cue-type de la serialización (`diseno.md` §3).

Escape hatch de secuenciación: un plugin logra comportamiento de secuencia propio componiendo
`command` + `trigger-source` + `event-consumer` sobre los modos existentes, no añadiendo modos al
core.

## Límites y riesgos (conocidos)

- **Estabilidad de ABI del nivel nativo**: una .dll de tercero compilada por separado contra las
  cabeceras públicas es frágil ante cambios de compilador o de versión de spectra (tipos de la std
  cruzando la frontera de DLL). Es la razón de fondo de que el nivel nativo vaya diferido y de que su
  contrato deba ser una interfaz versionada estilo C o virtual puro, no cabeceras C++ ricas. A
  resolver en su propia spec.
- **Confianza del nivel 1**: sin scoping de capacidades, un plugin de nivel 1 con un bug puede
  disparar cues, editar el show o abrir diálogos de fichero (los gateados a loopback en s69 lo están
  desde el panel). "Contenido" hoy significa toggleable y aislado de crashear el motor, no un sandbox
  de permisos. El scoping por plugin es trabajo futuro.
- **Exposición LAN de la UI de plugins**: desde s69 el panel se sirve a toda la LAN, así que la UI de
  los plugins llega a todos los clientes conectados. Las acciones gateadas a loopback (abrir/guardar/
  importar) siguen siendo solo-cabina también para los plugins.
- **Hot-disable nativo**: desactivar un plugin nativo requiere reinicio; no hay descarga segura de
  .dll en caliente.

## Relación con el diseño y con el otro TODO

- Refina `diseno.md` §2 (extensibilidad para terceros) y §7 (control externo): §7.1 (triggers de
  entrada) = eje `trigger-source`; §7.2 (cues de integración de salida) = eje `cue-type de
  integración`.
- La documentación de plugins (TODO "Documentación para usuarios + capacidades de control del
  plugin") se apoya en este mapa: el nivel 1 se documenta como la API del bridge + el host de
  extensión del panel; el catálogo de extension-points es el índice de lo que un plugin puede
  contribuir.
  - **[s83] La mitad "bridge" ya está escrita**: `documentation/control-api.md` (s76), verificada
    contra el código. Queda por documentar solo el host de extensión del panel, cuando exista.
- **Portabilidad del show entre máquinas con distinto set de plugins**: un show que usa un
  cue-type/target provisto por un plugin ausente en otra máquina degrada esas cues a `broken`
  (patrón de §3: target inexistente nunca rompe la carga) y el show abre igual.
