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

### La propiedad central

**La posición en el archivo y el reloj de salida quedan desacoplados.** De ahí salen tres
consecuencias directas, no tres funciones que escribir:

- **Un `seek` es una asignación de índice.** Sin pausa, sin espera del hilo de demux, sin seek
  perdido, y la salida no se entera.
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

Si la región de bucle cabe en el anillo, el lector **no vuelve a tocar el disco tras la primera
pasada**. Es el caso de uso principal —cama musical, vamp— y sale de la geometría del anillo, sin
modo especial ni caché aparte.

### Formato

El anillo guarda **siempre** formato de mezcla. Toda conversión ocurre en el hilo de prefetch:
remuestreo entre tasas, varispeed, archivo mono y mezcla descendente, todo por `swresample`, ya
presente en las deps de OBS 32.2.1 (`swresample-6`).

**El hilo del reloj no convierte nada**: solo copia y multiplica.

### Tres estados, nunca confundidos

| Estado | Devuelve | Efecto |
|---|---|---|
| Normal | 1024 muestras de material | — |
| **Agotado** (fin de región sin bucle, o fin de archivo) | silencio | Señala fin; la voz dispara `on_finished` y el reloj la retira |
| **Underrun** (el anillo no llegó a tiempo) | silencio | Se reporta como defecto, con cue y número de bloque. **El reloj no se para** |

Los dos últimos suenan igual y significan lo contrario. s116 documentó que un lector agotado que
devuelve ceros es invisible: por eso van separados hasta el registro.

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

`update()` conserva su sitio en el contrato, pero su cuerpo cambia: drena los contadores y sucesos
que produjo el hilo de audio —vueltas hechas, fin, underruns— y **deja de sondear posición**, que es
lo que hoy ocupa `media_playback.h:184-212`.

## Errores

Sin canales nuevos: `ObsBackend::set_error_reporter` (`obs_backend.h:197`) y el registro de eventos
(`event_logger.cpp`).

| Situación | Qué hace |
|---|---|
| Archivo ausente o no abrible, al arrancar | Cue **rota**, igual que hoy hace `audio_cue.cpp:61` sin bus. Sin sonido, sin voz registrada, con motivo en el registro |
| Error de decodificación a mitad | Se trata como **agotamiento**: fin de la voz, `on_finished`, entrada en el registro con cue y posición. No se reintenta a ciegas |
| Underrun del anillo | Silencio en ese bloque, entrada en el registro con cue y número de bloque. El reloj no se para |
| Fallo del sumidero | Se reporta y se sigue emitiendo a los demás buses. Un bus caído no calla el espectáculo |

## Pruebas

El instrumento ya existe: los cinco analizadores viven en `tools/audio_bench/` desde s114, con sus
tests.

| Nivel | Qué |
|---|---|
| `AudioReader`, offline | Índices de región, continuidad en la costura, agotamiento **distinguido** de underrun, remuestreo entre tasas, mapeo mono/estéreo/descendente, recorte gapless |
| Peaks ↔ lector, offline | Un transitorio conocido cae en el mismo índice en los peaks del host y en la entrega del lector |
| `CueVoice`, offline | Ganancia por muestra, interpolación de envolventes, rampas de fade, auto fade-out |
| `AudioClock`, offline | Enrutado a varios sends con niveles distintos, drenaje del miembro ajeno, silencio en reposo, con `compare_mix` |
| Dentro de OBS | Todo lo anterior, con el mismo arnés y los mismos analizadores de la sexta y séptima tanda |

El límite de lo offline es el `BusSink`: por debajo se prueba entero sin OBS, por encima hay que
lanzarlo. Un arreglo puede pasar offline y seguir roto en real cuando el arnés no ejercita el camino
real.

El grifo temporal permite tomar producto y C1 el mismo día con el mismo analizador, que es el método
que en s114 corrigió el diagnóstico.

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
