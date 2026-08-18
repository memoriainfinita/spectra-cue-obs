# C1 — motor de audio propio en el producto — diseño

Fecha: 2026-08-19 (sesión 118)
Relacionado: `2026-08-15-spectra-own-audio-decoder-poc-design.md`,
`2026-08-16-poc-round5-own-output-and-streaming-design.md`,
`2026-08-16-bus-frontier-own-clock-design.md`, `../../poc-resultados.md`,
`../../prior-art-audio-obs.md`

## Objetivo

Llevar C1 al producto: Spectra decodifica el audio de sus cues, lo mezcla con reloj propio y lo
entrega a OBS por una interfaz de sumidero, sustituyendo a `ffmpeg_source` en el camino de audio.

## Por qué C1 y no otra cosa

El techo del camino actual es de diseño, no de ajuste: la API de posición de la fuente de medios es
en milisegundos en los dos sentidos (48 muestras de grano a 48 kHz) y la posición que se lee deriva
de `next_pts`, el frame decodificado por adelantado. Las vías A y B se descartaron en s108 por eso.
La vía C la validó el PoC, y s117 midió la frontera del bus y eligió F2, el bus por tirón.

## Decisiones del usuario

| # | Decisión |
|---|----------|
| 1 | Alcance: decodificador propio, bus por tirón, interfaz de sumidero con `obs_source_output_audio`, streaming desde disco por diseño, multicanal desde el principio |
| 2 | `WasapiOutput` fuera. Salir de OBS sigue aparcado desde s114 |
| 3 | Ninguna tanda de medición nueva antes de implementar |
| 4 | Audio y vídeo se separan partiendo la implementación, conservando el contrato que el motor ya usa |
| 5 | Un reloj global, no uno por bus |
| 6 | Grifo temporal por variable de entorno durante la implementación, retirado antes de cerrar el frente |
| 7 | Los peaks los calcula el host con el mismo lector de C1 |

## Prior art

Verificado leyendo el código de los dos plugins, no la web.

| Hallazgo | Origen |
|---|---|
| `cg2121/obs-soundboard` solo reproduce archivos enteros: booleano `looping` más `obs_source_media_restart`. Cero referencias a seek, trim, loop-start, loop-end, in-point u out-point | Lectura de `src/Soundboard.cpp` |
| `CodeYan01/media-playlist-source` hace bucle a nivel de lista (`S_LOOP`, `current_media_index = 0`); su `media_file_data` no tiene in/out point, y `obs_source_media_set_time` delega directo sin comprobar límites de región | Lectura de `src/media-playlist-source.c` |
| El mismo plugin reemite con el timestamp del hijo sin tocar (`*ts_out = source_ts`) | ídem |
| **Ninguno de los dos hace bucle de región.** El defecto está en un camino que no pisan | ídem |
| `obs_source_output_audio` da 848 resultados en GitHub, 89 acotado a plugins de terceros: C1 sale por la puerta estándar | `prior-art-audio-obs.md` |
| Ancla más número de bloque es práctica de `fzwoch/obs-gstreamer` | ídem |
| Mezclador propio dentro de un plugin es práctica de `atkAudio/PluginForObsRelease` | ídem |
| La compensación de deriva tiene dos implementaciones independientes en el ecosistema, y es requisito de C2, no de C1 | ídem |
| Esperar arreglo aguas arriba no es plan: el issue #12028 sigue abierto sin respuesta desde 2025-04-03, y el búfer dinámico es deuda que jp9000 lamenta en el PR #3863 | ídem |
| QLab enruta a OBS por dispositivo virtual, no por media source | ídem |

## Estado del producto

Leído en esta sesión, con línea.

| Hecho | Sitio |
|---|---|
| El mezclador de bus **ya es multicanal**: `mix_channels_ = get_audio_channels(oai.speakers)`, itera `for ch < chans`, sale `AUDIO_FORMAT_FLOAT_PLANAR` con `speakers = chans` | `real_obs_backend.cpp:369`, `:578`, `:632-634` |
| El pan por miembro ya existe, y el balance de bus también | `:571`, `:619` |
| Lo que corrió en mono fue el banco del PoC, no el producto | `poc-resultados.md`, séptima tanda |
| El mezclador consume `min(frames, ring.size())`, así que un anillo corto desplaza al miembro para siempre; uno largo salta al tope de ~1 s | `:607`, `:592` |
| El bus enmudece si el miembro reloj se va; el comentario propone una fuente de reloj silenciosa por bus | `:558-562` |
| El varispeed va por `speed_percent`, entero recortado a 1..200 | `:60-63` |
| `create_media_source` tiene **exactamente dos llamadas** en `host/` y `core/` | `media_playback.cpp:52`, `:71` |
| `MediaPlayback` tiene **exactamente dos usuarios** | `audio_cue.cpp:126`, `video_cue.cpp:158` |
| Una cue puede enviar a **varios buses a la vez**, cada uno con su nivel | `media_playback.h:265`, `audio_cue.cpp:54` |
| Las cues de audio van siempre por `create_for_bus` y exigen al menos un bus | `audio_cue.cpp:61` |
| El pool de canales es de vídeo | `video_cue.cpp:54` |
| Volumen, envolventes y fades se aplican como ganancia de fuente a cadencia de tick del motor | `media_playback.h:131-133`, `:244`, `:256-257` |
| `media_time()` deriva de `next_pts`, y es lo que hizo que s107 leyera 1170 donde sonaba 1000 | `poc-resultados.md`, sexta tanda |
| La forma de onda se decodifica **en el navegador**, con `decodeAudioData` a `audioCtx.sampleRate` | `host/data/ui/waveform_data.js:29`, `:33`, `:34`, `:41` |

## Arquitectura

```
audio_cue ──> AudioPlayback ──┐
                              │  (registra su voz)
video_cue ──> MediaPlayback ──┼──> [ffmpeg_source] ──push──┐
              (sin tocar)     │                            │
                              v                            v
                      ┌───────────────────────────────────────┐
                      │              AudioClock               │
                      │  un hilo, un bloque por tirón         │
                      │  1. tira de cada voz nativa           │
                      │  2. drena el anillo de los ajenos     │
                      │  3. enruta a los buses por send       │
                      └───────────────────────────────────────┘
                              │            │
                              v            v
                        BusSink        BusSink
                              │            │
                              v            v
                     obs_source_output_audio (spectra_bus)
```

### Piezas

| Pieza | Responsabilidad |
|---|---|
| `AudioReader` | Abre con FFmpeg, decodifica a tasa y canales de la mezcla, transmite desde disco. `read(frames, out[chans])` devuelve exactamente lo pedido, posicionado por índice de muestra. Dueño de la región de bucle, in/out point y loop count, todos como índices |
| `CueVoice` | Una por cue de audio sonando. Envuelve un `AudioReader` y aplica **por muestra**: volumen maestro, rampa de fade, envolvente de volumen, envolvente de pan, auto fade-out |
| `AudioClock` | Un hilo en toda la app. Por bloque: tira una vez de cada voz, drena los anillos de los miembros ajenos, y suma cada bloque en los buses a los que envía con el nivel del send |
| `BusSink` (interfaz) | Recibe el bloque mezclado de un bus. Implementación única: `ObsSourceSink`, que aplica volumen y balance de bus y llama a `obs_source_output_audio` sobre la fuente `spectra_bus` de hoy |
| `AudioPlayback` | Implementa el contrato de reproducción para audio. Posee una `CueVoice`, la registra en el reloj, e implementa `seek`, `pause`, `resume`, `set_master`, `arm_volume_fade`, `devamp` como operaciones de índice y ganancia |
| Servicio de peaks | Calcula los peaks en el host con un `AudioReader`, y los sirve a la UI |
| Contrato extraído | `create_for_bus`, `attach_send`, `set_master`, `apply_in_point`, `arm_volume_fade`, `stop`, `pause`, `resume`, `seek`, `devamp`, `vamping`, `loops_done`, `loops_total`, `media_time`, `update` |

### Decisiones de arquitectura

| # | Decisión | Motivo |
|---|---|---|
| 1 | `video_cue.cpp` no se toca; conserva la implementación de hoy íntegra | C1 es solo audio |
| 2 | El audio de las cues de vídeo sigue por `ffmpeg_source` y entra como **miembro ajeno empujado** con su anillo | Es la condición E6 de s117, la única que podía refutar F2, y la pasa |
| 3 | El miembro ajeno **pierde su bloque 0**: 1024 muestras descartadas, no retrasadas, y desde ahí la mezcla es exacta | Medido en E6. Como el audio de vídeo entra por ahí, es propiedad del producto, no nota del banco |
| 4 | El varispeed conserva su semántica (el tono cambia con la velocidad) y pasa a ser **continuo** | Remuestrear es lo que ya hace el lector; el recorte a entero 1..200 desaparece con `speed_percent` |
| 5 | `MediaSettings` conserva sus campos tal cual | Ya está en milisegundos de archivo, que mapean a índices sin ambigüedad |
| 6 | El pool de canales no se toca | Verificado que ninguna cue de audio lo usa |

## Tiempos

Bloques de **1024 muestras** (`AUDIO_OUTPUT_FRAMES` en `libobs/media-io/audio-io.h:31`).

```
timestamp(n) = anchor_ns + n * 1024 * 1_000_000_000 / mix_rate
```

Ancla más número de bloque, aritmética entera, **no** acumulación de incrementos. La tasa es la de la
mezcla; la sexta tanda verificó 48000 en los cuatro logs, pero eso es el entorno medido, no una
constante del diseño.

**Nunca se usa `audio->timestamp` de OBS**: ese era el camino F1. Con marcas próximas al reloj del
sistema, OBS usa marca directa y no aplica `handle_ts_jump` (`obs-source.c:1476-1490`), que es por
qué C1 dio 0 `Restarting source audio` contra los 8 del producto.

El reloj es un **hilo dedicado que duerme hasta el instante del siguiente bloque** con
`os_sleepto_ns`, el mismo mecanismo con el que el PoC midió `bounded` en las ocho instancias de la
ronda 5. Queda leído de s114 que `os_sleepto_ns` despierta hasta 1 ms antes del objetivo y **gira en
vacío** con `YieldProcessor` ese último milisegundo: es coste conocido y aceptado, y con un solo
reloj se paga una vez en toda la app en lugar de una por cue.

### La propiedad central

**La posición en el archivo y el reloj de salida quedan desacoplados.** De ahí salen tres
consecuencias directas, no tres funciones que escribir:

- **Un `seek` es una asignación de índice.** Sin pausa, sin espera del hilo de demux, sin seek
  perdido, y la salida no se entera. Lo que sí toca es el anillo, que guarda material del punto
  anterior: si el índice pedido cae dentro de la ventana ya residente —el caso de una vuelta de
  bucle, y de cualquier scrub corto— no hay nada que hacer; si cae fuera, el anillo se invalida y se
  recarga, con la misma regla de cebado del arranque. **El reloj no espera esa recarga**: entrega
  silencio y lo cuenta como underrun, porque eso es exactamente lo que es.
- **Una costura de bucle es una concatenación dentro del mismo bloque.** Sin bloque parcial, sin
  hueco, sin remapeo de marcas. Es por lo que 22 costuras dieron 0 transitorios y el periodo salió
  2000,0 ms exacto cinco veces.
- **El varispeed no perturba el reloj.** Salen 1024 muestras por bloque siempre; varía cuánto archivo
  se consume para llenarlas.

### Un bus que nunca enmudece

El reloj global corre mientras la app viva y emite silencio en reposo. Elimina la limitación
documentada en `real_obs_backend.cpp:558-562` sin promoción de reloj y sin miembro reloj.

### Cada tirón

| Paso | Qué |
|---|---|
| 1 | Para cada voz nativa activa: `read(1024, out)`, que resuelve internamente costuras, fin de región y agotamiento |
| 2 | La voz aplica por muestra volumen, rampa de fade, envolventes de volumen y pan, y auto fade-out. La posición de archivo de cada muestra se conoce exacta, así que las envolventes se interpolan por muestra en vez de a cadencia de tick |
| 3 | Para cada miembro ajeno: drenar 1024 de su anillo, completando con ceros si tiene menos |
| 4 | El bloque de cada voz se suma en cada bus al que envía, multiplicado por el nivel de ese send |
| 5 | Cada `BusSink` aplica volumen y balance de bus y emite con el sello del paso 0 |

La suma es en **float y sin recorte**, que es lo que hace hoy el mezclador (`real_obs_backend.cpp`
no tiene ningún clamp en ese camino). C1 no cambia el comportamiento de nivel: si hoy una mezcla se
pasa, con C1 se pasa igual. Cambiarlo sería un cambio de sonido escondido dentro de un cambio de
motor.

### Deriva

C1 **no lleva compensación de deriva**, y queda declarado. Nuestro reloj y el de OBS salen los dos
del reloj del sistema. A1 midió retrasos de 65 µs, 44 µs y 6 ns, con la derivación creciendo a
97 KB/s exactos. E1, en la séptima tanda, midió que ninguna de las dos fronteras del banco deriva en
diez minutos.

`media_time()` pasa a ser la posición real del lector, exacta en muestras.

## El lector

### Un solo hilo de prefetch

Uno de los cobros de F2 es que con tirón no hace falta un hilo por cue. Un hilo de decodificación por
lector lo reintroduce.

**Un solo hilo de prefetch compartido**, con un anillo por lector, recorriendo el que más vacío esté.
Un disco es un dispositivo: serializar las lecturas se acerca más al óptimo que N hilos compitiendo.
Mantiene el camino de reproducción en **dos hilos en total**, reloj y prefetch, sea cual sea el
número de cues. El servicio de peaks usa su propio `AudioReader` fuera de ese camino.

Riesgo declarado: bloqueo de cabeza de cola. Lo absorbe la profundidad del anillo, y es el primer
candidato a medir cuando C1 esté en el producto.

### Dimensionado

Anillo de **2 s por lector**, en formato de mezcla, rellenado al bajar de la mitad.

| | Coste |
|---|---|
| Un lector estéreo, 48 kHz, float | 2 × 48000 × 4 × 2 = **768 KB** |
| 20 cues cargadas | **~15 MB** |
| Lo mismo con el archivo entero en RAM, que es lo que midió el PoC | **~1,1 GB** |

### Región residente

Un anillo de prefetch normal se **consume**: lo leído se descarta y se rellena por detrás. Así que
"la región cabe en el anillo, luego no se vuelve a leer del disco" **no sale gratis de la geometría**,
como decía una versión anterior de este spec. Hace falta decirlo como modo, porque lo es.

**Modo residente**: cuando la región de bucle efectiva mide **menos o igual que la capacidad del
anillo**, el lector la carga entera una vez y la lee en círculo sin consumirla. No vuelve a tocar el
disco mientras la región no cambie.

| Condición | Comportamiento |
|---|---|
| Región ≤ capacidad del anillo | Residente. Lectura circular sobre RAM, cero disco tras la primera pasada |
| Región > capacidad del anillo, o sin región (archivo entero) | Streaming normal, consumiendo y rellenando |
| La región cambia en caliente (el usuario mueve una manija) | Se reevalúa la condición; si pasa a residente, se carga; si sale de residente, se vuelve a streaming |

Es un modo pequeño y vale la pena: el caso de uso principal —cama musical, vamp que espera un pie—
cae siempre del lado residente, y ahí el bucle es aritmética sobre RAM con cero riesgo de disco.

### Formato

El anillo guarda **siempre** formato de mezcla. Toda conversión ocurre en el hilo de prefetch:
remuestreo entre tasas, varispeed, archivo mono y mezcla descendente, todo por `swresample`, ya
presente en las deps de OBS 32.2.1 (`swresample-6`).

**El hilo del reloj no convierte nada**: solo copia y multiplica.

### Cebado: por qué el arranque no es un underrun

En el instante del GO el anillo está **vacío**. Si la voz entrara al reloj en ese momento, sus
primeros bloques serían underruns y cada GO de la función dejaría un defecto falso en el registro.

**Una voz entra al reloj solo cebada**: el arranque abre el lector, lo posiciona en el punto de
entrada y espera a que el anillo tenga al menos un bloque. El cebado es parte de `start`, tiene cota,
y si no la cumple la cue se marca rota con motivo, igual que un archivo que no abre.

Por tanto **underrun significa siempre "se quedó seco sonando", nunca "todavía no había empezado"**.
Es lo que hace que la cifra sirva para algo.

El coste del cebado es latencia de GO a sonido, que **no se ha medido nunca por ninguna cadena**
(spec de la ronda 5). Adelantar el cebado antes del GO queda fuera de alcance: optimizar antes de
medir es adivinar.

### Posicionamiento exacto en contenedores comprimidos

Un `seek` en mp3, AAC o cualquier contenedor comprimido aterriza en **frontera de paquete**, no en la
muestra pedida. El lector posiciona buscando el paquete anterior al objetivo y **decodificando hacia
delante hasta el índice exacto, descartando**. El índice que entrega es exacto sea cual sea la
granularidad del contenedor.

Sin esto, "la posición es un índice de muestra" sería cierto en wav y falso en mp3, que es la mitad
del material de una función.

### Tres estados, nunca confundidos

| Estado | Devuelve | Efecto |
|---|---|---|
| Normal | 1024 muestras de material | — |
| **Agotado** (fin de región sin bucle, o fin de archivo) | silencio | Señala fin; la voz dispara `on_finished` y el reloj la retira |
| **Underrun** (el anillo se quedó seco sonando) | silencio | Se reporta como defecto. **El reloj no se para** |

Los dos últimos suenan igual y significan lo contrario. s116 documentó que un lector agotado que
devuelve ceros es invisible: por eso van separados hasta el registro.

Un underrun sostenido son 47 bloques por segundo. **Se reporta por racha, no por bloque**: una
entrada por tramo contiguo, con la cue, el bloque de inicio y cuántos bloques duró. Un defecto que
inunda el registro esconde a los demás.

### Metadatos gapless

Confiar en `AV_PKT_DATA_SKIP_SAMPLES` de FFmpeg y declararlo. A5 midió mp3 con desplazamiento 0 en
las 20 vueltas, coherente con que FFmpeg ya lo aplique de forma constante.

Definición declarada: **la posición 0 de una cue es la primera muestra decodificada después del
recorte de FFmpeg**, no el byte 0 del archivo.

## Peaks

Hoy hay **dos decodificadores distintos**: el navegador (Web Audio dentro de CEF) para dibujar la
onda, y FFmpeg en C++ para sonar. El navegador entrega a `audioCtx.sampleRate`, que es la tasa del
dispositivo de salida de CEF, no la del archivo ni la de la mezcla. Nada los ata, y en mp3 y AAC
coinciden solo si Chrome y FFmpeg aplican idéntico recorte de retardo de codificador, que nadie ha
comprobado.

Invariante que hay que sostener:

> Las muestras que el lector reproduce y las muestras sobre las que la UI dibujó la forma de onda
> tienen que ser la misma numeración.

Si se rompe, los puntos de entrada, salida y bucle que el usuario coloca mirando la onda caen donde
no suena, con desplazamiento de milisegundos y constante: el mismo defecto que C1 viene a arreglar,
reintroducido en otra capa y más difícil de ver.

**El host calcula los peaks con el mismo `AudioReader` y los sirve a la UI.** El navegador deja de
decodificar. Elimina la clase entera de discrepancia por construcción en vez de vigilarla con un
test, y de paso deja de mandarse el archivo entero por HTTP al navegador.

Coste: una pieza más, y toca la UI, que en el resto del diseño queda intacta.

## Cruce de hilos

Los cambios de parámetro —volumen, seek, pausa, sends— llegan del hilo del motor al del reloj por
**cola sin bloqueo**, y se aplican en **frontera de bloque**. El hilo del reloj no toma nunca un
mutex que el hilo del motor pueda tener.

Precedente en el propio proyecto: una escritura serie inline en el hilo de Qt congela el bridge
1810 ms, y sigue como TODO abierto.

### Lo que el hilo del reloj no hace nunca

**Ni asignar memoria, ni tomar un mutex, ni hacer E/S, ni llamar al motor o a la UI.**

No es una precaución genérica: el callback de audio de hoy hace dos de esas cuatro cosas. Asigna en
cada bloque —`std::vector<float> mix[MAX_AUDIO_CHANNELS]` con su `mix[ch].resize(frames)` dentro de
`on_member_audio`— y toma `bus_mx_`, el mismo mutex que toman crear y destruir un bus. Que hoy no
muerda no lo hace correcto: significa que nadie ha creado un bus en el momento malo.

Con C1:

| Regla | Cómo |
|---|---|
| Sin asignaciones | Los búferes de mezcla se reservan al tamaño máximo de bloque cuando el reloj arranca |
| Sin mutex | La tabla de enrutado se sustituye entera por publicación; el reloj lee siempre una versión coherente sin bloquear |
| Sin E/S | Todo lo que toca disco vive en el hilo de prefetch |
| Sin llamar hacia arriba | Vueltas, fin y underruns salen por la cola que `update()` drena a 5 ms. El reloj nunca invoca un callback del motor ni de la UI |

`update()` conserva su sitio en el contrato, pero su cuerpo cambia: drena los contadores y sucesos
que produjo el hilo de audio —vueltas hechas, fin, underruns— y **deja de sondear posición**, que es
lo que hoy ocupa `media_playback.h:184-212`. Ese `update()` corre a 5 ms (`engine_thread.cpp`), que
es la cadencia a la que hoy se mueven volumen, envolventes y fades: 240 muestras a 48 kHz. Con C1
pasan a moverse por muestra.

## Fronteras con el código existente

Una voz de C1 **no es una fuente de OBS**. De ahí salen cuatro consecuencias concretas sobre código
que ya está escrito, y ninguna es opcional.

### `SourceHandle` no vale para una voz

`SourceHandle` es `void* ptr` sin tipo (`obs_backend.h:19-22`) y el backend lo castea a `obs_source*`
para cada llamada. Meter una voz de C1 por ese hueco es una confusión de tipo esperando a
manifestarse en el hilo de audio.

**Las voces de C1 no viajan nunca como `SourceHandle`.** `AudioPlayback` posee su voz directamente y
no enruta esas llamadas por `ObsBackend`. Los buses sí siguen siendo `SourceHandle`, porque siguen
siendo fuentes de OBS de verdad.

### Ganancia y pan de miembro dejan de leerse de OBS

Hoy el mezclador los lee del objeto de OBS **dentro del callback**: `obs_source_get_volume(source)` y
`obs_source_get_balance_value(source)` (`real_obs_backend.cpp:566`, `:571`). Una voz de C1 no tiene
ese objeto.

Ganancia maestra, pan y nivel de send pasan a vivir **en la voz y en la tabla de enrutado**, y se
actualizan por la cola de frontera de bloque. `set_source_master` y `set_source_balance` del backend
quedan para los miembros ajenos, que sí son fuentes.

### `on_member_audio` se queda, pero deja de mezclar

La función sobrevive solo para el audio de las cues de vídeo, y adelgaza a **empujar al anillo del
miembro ajeno**. Salen de ella: la mezcla, el concepto de miembro reloj, la promoción a reloj y la
suma de los otros anillos. Quien mezcla es `AudioClock`.

### La máscara de pistas no se toca

Vive en el bus (`bus_manager.cpp:57`, con lectura de vuelta al guardar en `:171`). Hoy los miembros
se ponen a cero (`real_obs_backend.cpp:456`) para que solo se oiga el bus; con C1 no hay fuente de
miembro que poner a cero, y el guardado sigue leyendo del bus igual que ahora.

### Una sola derivación de la duración

`probe_duration` abre el archivo por su cuenta con avformat (`real_obs_backend.cpp:161-169`) y
alimenta `finite_loop_duration` y los tiempos del motor (`audio_cue.cpp:168`, `:175`). El lector, en
cambio, conoce el recuento exacto de muestras. **Dos derivaciones del mismo hecho acaban
discrepando**, y en una secuencia con auto-continue esa discrepancia es una entrada que llega antes o
después de lo que suena.

`probe_duration` pasa a resolverse por el mismo camino que el lector, y la duración se reporta desde
el recuento exacto de muestras.

### Una sola regla de conversión ms ↔ índice

`MediaSettings` está en milisegundos y el lector trabaja en índices. La regla de conversión —y su
redondeo— se define **una vez**, en un sitio, y la usan el lector, el servicio de peaks y el cálculo
de duración.

Si el lector y los peaks convirtieran por su cuenta, el invariante de la sección Peaks volvería a
romperse por la puerta de atrás, con un desplazamiento de una muestra que nadie vería hasta medirlo.

## Ciclo de vida y bordes

| Situación | Qué |
|---|---|
| **Creación de la voz** | El lector se abre al arrancar la cue, no antes: la precarga previa al GO está fuera de alcance. Abrir, posicionar y cebar ocurren en el hilo de prefetch |
| **Retirada de la voz** (STOP, choke, fin natural) | Va por la misma cola de frontera de bloque que los cambios de parámetro. El reloj suelta la voz en una frontera; nadie destruye una voz que el reloj pueda estar leyendo |
| **Cierre del lector** | En el hilo de prefetch, nunca en el del motor ni en el del reloj. Cerrar un archivo es E/S, y ninguno de esos dos hilos hace E/S |
| **Dos cues del mismo archivo a la vez** | Dos lectores independientes, con su anillo y su posición. Es el caso normal de un retrigger, y no comparten nada |
| **Bus borrado con cues enviándole** | La entrada de enrutado se retira en frontera de bloque. Las cues siguen sonando por sus otros sends; una cue que se queda sin ningún send deja de mezclarse pero no muere |
| **Dos sends de la misma cue al mismo bus** | La tabla de enrutado conserva la regla de hoy: se deduplica por bus resuelto y **gana el último** (`audio_cue.cpp:54-60`). Sumar los dos doblaría el nivel |
| **La región de bucle cambia sonando** | Se reevalúa la condición de residente y, si hace falta, se recarga. El reloj no espera |
| **Cambio de tasa o canales de mezcla en OBS** | `mix_rate_` y `mix_channels_` se capturan al crear el bus (`real_obs_backend.cpp`, `create_bus`), así que un cambio en caliente los deja obsoletos y **todos los anillos quedan en el formato viejo**. C1 reconstruye reloj, sumideros y anillos ante ese cambio; hasta que lo haga, el estado es incoherente y hay que declararlo, no suponerlo |

## Errores

Sin canales nuevos: `ObsBackend::set_error_reporter` (`obs_backend.h:197`) y el registro de eventos
(`event_logger.cpp`).

| Situación | Qué hace |
|---|---|
| Archivo ausente o no abrible, al arrancar | Cue **rota**, igual que hoy hace `audio_cue.cpp:61` sin bus. Sin sonido, sin voz registrada, con motivo en el registro |
| El cebado no cumple su cota | Cue **rota**, con el mismo tratamiento. La voz no llega a entrar al reloj |
| Error de decodificación a mitad | Se trata como **agotamiento**: fin de la voz, `on_finished`, entrada en el registro con cue y posición. No se reintenta a ciegas |
| Underrun del anillo | Silencio mientras dure. Una entrada por **racha** —cue, bloque de inicio, duración—, no una por bloque. El reloj no se para |
| Fallo del sumidero | Se reporta y se sigue emitiendo a los demás buses. Un bus caído no calla el espectáculo |

## Pruebas

El instrumento ya existe: los cinco analizadores viven en `tools/audio_bench/` desde s114, con sus
tests.

| Nivel | Qué |
|---|---|
| `AudioReader`, offline | Índices de región, continuidad en la costura, agotamiento **distinguido** de underrun, remuestreo entre tasas, mapeo mono/estéreo/descendente, recorte gapless |
| `AudioReader`, bordes | Cebado: la voz no entrega hasta tener un bloque, y el arranque **nunca** cuenta como underrun. Entrada y salida del modo residente al cambiar la región. Seek dentro de la ventana residente sin recarga, y fuera con ella. Posicionamiento exacto en mp3 y AAC, contra un índice conocido, que es donde la frontera de paquete rompería la exactitud |
| Peaks ↔ lector, offline | Un transitorio conocido cae en el mismo índice en los peaks del host y en la entrega del lector |
| `CueVoice`, offline | Ganancia por muestra, interpolación de envolventes, rampas de fade, auto fade-out |
| `AudioClock`, offline | Enrutado a varios sends con niveles distintos, drenaje del miembro ajeno, silencio en reposo, con `compare_mix` |
| `AudioClock`, ciclo de vida | Retirada de una voz en frontera de bloque sin muestra perdida ni leída después de soltarla; bus borrado mientras le envían; cue que se queda sin ningún send. Bajo detector de carreras |
| Registro | Un underrun sostenido produce **una** entrada por racha, con bloque de inicio y duración, no 47 por segundo |
| Conversión y duración | La regla ms ↔ índice da el mismo resultado en lector, peaks y duración, incluidos los casos que no caen en muestra entera (44,1 kHz contra mezcla a 48 kHz). La duración reportada sale del recuento exacto de muestras y concuerda con lo que el lector entrega |
| Hilo del reloj | Una corrida larga sin una sola asignación ni toma de mutex en el camino del bloque, y crear y destruir un bus mientras el reloj corre sin bloquearlo |
| Dentro de OBS | Todo lo anterior, con el mismo arnés y los mismos analizadores de la sexta y séptima tanda |

El límite de lo offline es el `BusSink`: por debajo se prueba entero sin OBS, por encima hay que
lanzarlo. Un arreglo puede pasar offline y seguir roto en real cuando el arnés no ejercita el camino
real.

### El grifo temporal, definido

Permite tomar producto y C1 el mismo día con el mismo analizador, que es el método que en s114
corrigió el diagnóstico. Lo que hay que dejar escrito es qué apaga exactamente, porque un grifo mal
definido deja las dos cadenas alimentando los buses a la vez y la toma no mide ninguna de las dos.

| | Con el grifo cerrado (camino de hoy) | Con el grifo abierto (C1) |
|---|---|---|
| `audio_cue` construye | `MediaPlayback` | `AudioPlayback` |
| `AudioClock` | **no arranca** | arranca |
| `on_member_audio` | mezcla, como hoy | solo empuja miembros ajenos |
| Audio de cue de vídeo | como hoy | miembro ajeno empujado |

Se decide **al arrancar la app**, no por cue: las dos cadenas no conviven en una misma sesión. El
grifo y el camino viejo de audio se borran antes de cerrar el frente.

## Criterios de aceptación

C1 en el producto reproduce, con el mismo instrumento, lo que C1 en el PoC ya dio.

| Criterio | Umbral | Origen |
|---|---|---|
| Marcas de entrada y salida íntegras | ≥ 98 de 100 ms, las dos | Sexta tanda: C1 dio 98-99 en ambas; el producto dio 85, 62, 62, 62, 101 en la de salida |
| Periodo del bucle | 2000,0 ms, sin deriva en la toma | Sexta tanda: C1 dio 2000,0 × 5; el producto 1987,0 · 1962,0 · 1963,0 · 1963,0 |
| Transitorios en costura | 0 | Cuarta ronda A2: 22 costuras limpias |
| `Restarting source audio` | 0 | Sexta tanda: C1 dio 0, el producto 8 |
| `adding N milliseconds of audio buffering` | 0 | Sexta tanda: C1 dio 0, el producto 1 |
| Exactitud contra la concatenación esperada | 0 discrepancias | Cuarta ronda A3a, séptima tanda F2 |
| Mezcla de N cues en un bus | 0 discrepancias en la ventana | Séptima tanda: F2 dio 0 en 2.922.496 muestras |

La última salida íntegra del producto (101) es artefacto de que corrió con bucle finito de 5, y la
sexta tanda ya lo declara.

## Fuera de alcance

| Fuera | Motivo |
|---|---|
| `WasapiOutput` y salir de OBS | Aparcado en s114 por el vídeo. La interfaz `BusSink` queda escrita para abaratar la reapertura |
| C2 y compensación de deriva | Requisito del cristal de un dispositivo ajeno |
| Varispeed que estira el tiempo sin tocar el tono | Algoritmo aparte, y no es lo que la app ofrece hoy |
| Decodificación propia del audio de vídeo | Sigue por `ffmpeg_source`, entrando como miembro ajeno |
| Precarga antes del GO | La latencia GO→sonido no se ha medido nunca por ninguna cadena |
| E5, coste de CPU de F1 contra F2 | TODO propio; la decisión de F2 se sostiene sin él |
| Los dos defectos del banco de s117 | TODO propio |

## Lo que cierra

Salen del TODO de `state.md` al terminar: el bucle roto del producto, la pregunta 3 de la ronda 5, el
requisito del sumidero de s114, y la limitación del bus de `real_obs_backend.cpp:558-562`.

Se borran del lado de audio: `apply_in_point` (`media_playback.h:102-104`), `seek()` (`:112-120`),
`seek_file()` (`:363-374`), la lógica de región de `update()` (`:184-212`), `SPECTRA_LOOP_DEBUG`,
`SPECTRA_DERIVE` y el grifo temporal de C1. El lado de vídeo conserva todo eso intacto.
