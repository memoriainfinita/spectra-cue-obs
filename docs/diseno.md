---
created: 2026-07-04
status: aprobado por secciones en sesión de brainstorming
origen: docs/archive/investigacion-hallazgos.md, docs/archive/investigacion-hallazgos-2.md, docs/archive/poc-resultados.md
---

# spectra — Diseño

## Principios del proyecto

- App universal y robusta. Sin lógica MVP, sin versiones incrementales orientadas a captar usuarios, sin criterios comerciales. Declarado por el usuario 2026-07-04
- El core correcto primero; la implementación tarda lo que tenga que tardar
- Todo es plugin: el core no sabe qué es audio ni vídeo; los cue-types propios usan la misma API que usaría un tercero
- En decisiones de diseño: recomendar lo mejor para la app (criterio del usuario)

## 1. Modelo de dominio del core

Base: QLab v5 (vocabulario probado) + generalizaciones de Linux Show Player donde son estrictamente más expresivas.

### Cue (primitivo universal)

- Identidad: número (decimal ordenable: 1, 1.5, 2...; único por show, con herramienta de renumerado), nombre, notas, color
- Target opcional: otra cue, o recurso que el cue-type interpreta (archivo, dirección OSC...)
- Tiempos: pre-wait, duración (propia o heredada del target), post-wait
- Next action (5 valores, de LiSP; sustituye a auto-continue/auto-follow de QLab): do nothing / trigger after post-wait / trigger after end / select after post-wait / select after end
- Estado: `idle → pre-waiting → running → post-waiting/done`; además `armed/disarmed` y `broken` (target inválido = no disparable)
- Política de retrigger por cue (disparo sobre cue ya sonando): `restart / nueva instancia / ignorar`. El modelo admite múltiples instancias vivas de la misma cue
- Operaciones de control (stop, fade, pause) sobre una cue con múltiples instancias vivas: actúan sobre todas
- Fade in/out propio opcional (duración + curva por extremo), ejecutado por el cue-type vía el mismo `fade_to`
- Contrato del cue-type, core→plugin: `load / start / stop / pause / resume / preview / fade_to(param, valor, curva, duración)`. `preview` ejecuta la cue fuera de secuencia: sin next action, sin mover playhead
- Callbacks plugin→core: `on_finished / on_progress / on_error` — sin ellos "trigger after end" no puede funcionar. La duración efectiva (con rate, play count y slices) la calcula y reporta el cue-type

### Edición durante la ejecución

- Las ediciones de parámetros aplican al próximo start; la instancia viva no muta
- Borrar una cue detiene sus instancias primero
- El historial de undo cubre solo ediciones del show; el transporte no se deshace (GO no es un comando reversible)

### Cue list

- Secuencia ordenada de cues con playhead ("standing by") y verbo GO
- Varias cue lists por show; una es la lista activa. Playhead por lista; GO opera sobre la activa
- Group cues: contenedor recursivo. Cuatro modos (QLab v5):
  - timeline: todas las hijas arrancan a la vez; pre-wait de cada hija = offset. Requisito de primera clase del usuario
  - start first & enter: secuencial dentro del grupo
  - start first & exit: dispara la primera y el playhead sigue fuera
  - playlist: secuencial con siguiente automático
- El secuenciador planifica N hijas concurrentes con offsets exactos

### Fade cues

- Cues normales cuyo target es otra cue: piden `fade_to` sobre un parámetro con curva editable y "stop target al terminar"
- El parámetro es una clave que expone el cue-type del target; el core no sabe qué es volumen. Un cue-type de luces expondría "intensidad" y las fade cues le funcionan sin cambios

### Transporte global

- GO, Panic/Stop-all (con fade de pánico configurable), pausa global
- Semántica de pausa: congela el reloj del secuenciador — pre/post-waits y fades incluidos; el cue-type decide cómo pausar su media
- Todos los tiempos con el reloj inyectado, nunca el reloj del sistema directamente

## 1b. Cue-types de media propios

Parámetros por tipo, referencia QLab v5 (investigación 2):

### Audio cue

- Matriz de niveles: filas = canales del archivo, columnas = salidas; crosspoints libres, −inf a +0 dB arrastrando, >0 dB a mano
- Semántica de "salidas" en OBS: tracks de audio (1-6) + monitoring. Validado en PoC ronda 3 (`obs_source_set_audio_mixers` + `obs_source_set_monitoring_type`)
- Envelope de fade integrado: curva lineal o custom con puntos de control editables
- Play count: entero o infinito; slices con play count propio (0 = saltar sección)
- Rate (varispeed): control de velocidad con el tono desplazándose, rango 0.1–2.0 (límite de
  `ffmpeg_source`; el 0.03–33 del diseño original no es alcanzable). **Preservar el pitch
  (time-stretch) DESCARTADO** (decisión del usuario 2026-07-22): territorio de DAW, no se hará bien.
  El campo `preserve_pitch` se eliminó del código en la sesión 60

### Video cue

- Target = archivo + salida sobre programa (canal de salida OBS, equivalente al "stage" de QLab)
- Geometría: posición, escala, rotación, opacidad 0–100%, anchor; fill modes fit / fill / stretch
- Mecanismo de geometría: un source en canal se renderiza a tamaño natural en el origen del canvas, sin transform. Cada video/image cue envuelve su source en una escena privada (las escenas dan transform por item); opacidad vía filtro `color_filter_v2` (el id `color_filter` v1 interpreta opacity como int 0–100). Validado en PoC ronda 3
- Audio embebido: mismos parámetros que una audio cue
- Play count y rate como audio

### Image cue

- Geometría y opacidad como video cue; duración propia (sin fin natural)

## 2. Arquitectura de capas

Tres piezas con fronteras duras. Motor agnóstico: la frontera con OBS la impone el compilador.

### spectra-core (librería C++ pura, sin OBS, sin Qt)

- Modelo de dominio, secuenciador, registro de cue-types, serialización del show, bus de eventos saliente (cue arrancó/paró, progreso, playhead movido...)
- Undo/redo: historial de comandos en el core (patrón command; toda edición del show es un comando reversible) — cualquier UI lo hereda
- Dependencias inyectadas: reloj y scheduler
- Compila sola; suite de tests propia sin OBS

### Host OBS (el plugin)

- Instancia el core con el reloj real
- Registra los cue-types de media (audio, vídeo, imagen), que hablan con libobs directamente: canales de salida validados en la PoC
- Pool dinámico de canales de salida: rango configurable (los 64 canales se comparten con OBS —canal 0— y otros plugins como Downstream Keyer —7+—); adquisición al arrancar la cue, liberación al parar; pool agotado → la cue falla a `broken`, el show sigue
- Z-order de vídeo/imagen concurrentes: lo da el canal (mecanismo confirmado); el pool asigna por orden de disparo
- Crea el dock CEF y expone el bridge UI↔core: HTTP local de la PoC evolucionado — comandos entrantes + stream de eventos saliente
- Seguridad del bridge: token de sesión generado al arrancar e inyectado al panel CEF; el bridge rechaza peticiones sin token. Sin CORS wildcard (el `Access-Control-Allow-Origin: *` de la PoC permitiría a cualquier página web de la máquina disparar cues vía fetch a localhost)

### UI web (panel CEF)

- Vista del estado del core vía bridge; sin lógica de show
- Si la UI muere o se recarga, el show sigue sonando

### Extensibilidad para terceros

- Cue-types propios y ajenos usan la misma API de registro
- Un plugin externo de OBS puede registrar cue-types en spectra (patrón Vendor API, investigación 1)
- UI de cue-types ajenos: descriptor de propiedades (el cue-type declara sus parámetros, la UI genera el inspector). Sin HTML inyectado
- El schema del descriptor lleva versión propia, como el show file

## 3. Persistencia: show file

- Un show = un archivo JSON legible (`.spectra`), schema versionado (`format_version`) con migraciones hacia adelante desde el día uno
- JSON por robustez: diffs en git, inspección a mano, recuperación manual
- Contenido: cue lists completas + sección opaca por cue-type (cada cue-type serializa lo suyo) + layout de Action Buttons a nivel de show (dims de la rejilla, páginas, posición de cada botón; incluye las cues propias de botones detached)
- Un solo show abierto a la vez
- Media por ruta: relativa al show file cuando el archivo está en su carpeta (show portable)
- Target inexistente al cargar → cue `broken`; nunca fallo de carga por archivo movido
- Guardado atómico (temporal + rename), autosave periódico, backup rotatorio (`.spectra.bak`). Un crash a mitad de guardado no corrompe el show
- Recuperación tras crash: al abrir un show con autosave más reciente que el archivo, ofrecer restaurar el autosave
- No va en el show file: estado de ejecución (playhead, cues sonando). Un show abre siempre en frío
- Settings de app separados del show file (JSON en el config dir de OBS): intervalo de autosave, fade de pánico, rango del pool de canales y demás parámetros operativos. Lo que afecta al contenido artístico va al show; lo operativo, a settings

## 4. UI

Principio: vista sin estado propio; muestra el stream de eventos del core, edita por comandos del bridge. Teclado primero: espacio = GO, Escape = Panic, todo asignable.

| Vista | Contenido |
|-------|-----------|
| Cue list (principal) | Tabla estilo QLab: número, nombre, target, pre-wait, duración, post-wait, next action. Playhead visible, estado en vivo por fila (progreso, armed/broken), groups plegables en árbol |
| Editor timeline | Para groups en modo timeline: pistas horizontales, cue hija = bloque posicionado por offset (pre-wait) con longitud = duración; arrastrar mueve el offset, coherente con la vista de lista. Regla, zoom, playhead animado |
| Inspector | Cue seleccionada: pestañas básicas (identidad, tiempos, next action) + pestañas declaradas por el cue-type vía descriptor de propiedades. Botón de preview (ejecuta la cue fuera de secuencia). Relink de media en cues broken: rediálogo de archivo por cue y relink por carpeta ("buscar aquí los que falten") |
| Action Buttons | Superficie única de show (no por cue list): rejilla de botones con páginas y dims configurables. Cada botón dispara una cue con `play_cue`, referenciada (`cue_ref`) o propia (cue detached embebida en el botón, editable en el inspector normal). Sin playhead ni next actions. Modo Edit/Play con toggle |
| Transporte | Barra fija: GO, Panic/Stop-all, pausa global, indicador de show cargado/modificado |

Stack: HTML/JS en panel CEF (validado en PoC). Framework concreto: decisión del plan de implementación, no condiciona el diseño.

Idioma: UI en inglés como base, strings externalizados desde el día uno (i18n trivial después). Decisión del usuario 2026-07-04.

## 5. Ejecución, errores y robustez

- Hilo del motor: el core corre el secuenciador en hilo propio con reloj real inyectado. El bridge serializa comandos de la UI hacia ese hilo — una sola cola de entrada, sin carreras
- Regla: el show nunca se detiene por un error
  - Cue que falla al arrancar (archivo desaparecido, source no creable) → `broken`, evento emitido, la secuencia continúa según next action. Ninguna excepción sin capturar derriba el motor
  - Cue-type tercero que lanza en `start()` → llamada aislada por el core; la cue queda `broken`, el show sigue
  - UI (CEF) muere o se recarga → el motor no se entera; al reconectar, la UI pide snapshot completo y se resincroniza
  - OBS cierra → shutdown ordenado: stop-all con fade corto, autosave si hay cambios
- Validación previa: al cargar y al armar, cada cue verifica su target y marca `broken` anticipadamente — el operador ve los problemas antes del GO
- Logging propio de spectra con eventos de ejecución timestamped: reconstruir un show fallido leyendo el log debe ser posible

## 6. Testing

- Core: suite exhaustiva sin OBS con reloj simulado — tests deterministas de secuencia (waits, next actions, groups en los 4 modos, timeline con offsets concurrentes, fades con curvas, panic durante cadenas)
- Cue-types OBS: mecanismos validados empíricamente en la PoC; cobertura por checklist de smoke-test manual reproducible en OBS real
- Bridge y UI: protocolo del bridge testeado contra el core sin CEF (HTTP + eventos); UI probada en navegador normal contra core simulado

## 7. Control externo

Dos vías, ambas por la API pública de cue-types/triggers, sin privilegios internos:

1. Triggers de cue: además del GO manual, disparadores propios por cue — hotkey (API de hotkeys de OBS, visibles en su config estándar); futuro: MIDI note, OSC message. El core define el concepto de trigger; cada fuente de triggers es un plugin de integración
2. Cues de integración (categoría LiSP): cue-types que emiten hacia fuera — OSC, MIDI, HTTP, vendor request de obs-websocket. Permite dirigir luces, otro software o el propio OBS (cambiar escena como action cue sobre el host)

## 8. Licencia

GPL-3.0 para todo el proyecto, spectra-core incluido. Decisión del usuario 2026-07-04. Compatible con libobs (GPL-2.0-or-later).
