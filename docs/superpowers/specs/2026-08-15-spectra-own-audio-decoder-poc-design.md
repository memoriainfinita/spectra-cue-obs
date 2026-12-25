# PoC — decodificación propia del audio de cue — diseño

Fecha: 2026-08-15 (sesión 108)

## Objetivo

Decidir, sin tocar la app, si Spectra puede decodificar el audio de una cue por su cuenta y
alimentar una fuente de OBS con sus propias muestras, en lugar de conducir un `ffmpeg_source`.

El PoC responde a un supuesto —que una fuente alimentada por nosotros mantiene el reloj en OBS— y a
seis consecuencias suyas. No implementa la vía.

## Origen

TODO abierto en `state.md`: el punto de bucle produce artefactos audibles (13 transitorios en
~14 s, medidos en s107) y **el bucle no reproduce la región que se le pide** (con `ls=1000
le=3000` toca 1170→3048).

s107 dejó cuatro caminos y recomendó empezar por el 1: comprobar si sigue haciendo falta pausar
el medio para seekear.

## Lo leído en las fuentes de OBS antes de decidir

Árbol completo de OBS Studio 31.1.1 en `poc/.deps/obs-studio-31.1.1`. **OBS instalado es 32.1.1**:
todo lo de esta sección está leído contra 31.1.1 y queda pendiente de reverificar (supuesto A0).

| Hallazgo | Origen |
|---|---|
| La pausa **no** hace falta para que el seek se honre: el hilo atiende la rama `seek` antes del `if (pause) continue;` | `shared/media-playback/media-playback/media.c:797-808` |
| Lo único que compra la pausa es suprimir el detector de EOF durante la preparación de frames del seek | `media.c:266` (`actively_seeking = m->seek_next_ts && m->pause`) |
| `mp_media_play_pause` pone `reset_ts = !pause`, y `reset_ts()` reancla `base_ts` y `play_sys_ts` al reloj de pared | `media.c:967-972`, `media.c:725-730` |
| Los 960 ms no son un ajuste de nuestra fuente: son el búfer **global** del núcleo de audio, y 960 ms es su tope por defecto (45 ticks x 1024 muestras a 48 kHz) | `libobs/obs-audio.c:319` (`add_audio_buffering`), `libobs/obs.c:1575-1577` |
| Con timestamps próximos al reloj del sistema OBS usa marca directa y no aplica `handle_ts_jump` | `libobs/obs-source.c:1476-1490` |
| **El búfer global es monótono**: `total_buffering_ticks` no se reinicia a 0 en ningún punto de libobs. Solo `buffering_wait_ticks` decrece. Una vez en el tope, sigue en el tope hasta que el proceso muere | `libobs/obs-audio.c:623` (único decremento), ausencia de asignación a 0 en todo `libobs/` |
| Con el búfer en el tope, `add_audio_buffering` retorna sin registrar nada | `libobs/obs-audio.c:330` (`if (audio_buffering_maxed(audio)) return;`) |

Consecuencia que reordena los cuatro caminos de s107: **quitar la pausa no quita la discontinuidad,
la cambia de sitio.** Sin el reanclaje de `reset_ts`, las marcas de tiempo de salida saltarían hacia
atrás la longitud de la región, y quien lo absorbe entonces es `handle_ts_jump` → `reset_audio_data`.

Qué pasa con los cuatro caminos de s107, a la luz de esto:

| Camino | Estado |
|---|---|
| 1 — comprobar si sigue haciendo falta pausar para seekear | **Respondido leyendo, y no sirve**: no hace falta, pero quitarlo empeora. No hay que compilar nada para saberlo |
| 2 — corregir solo los tiempos | Sigue vivo como vía A, con su techo |
| 3 — no seekear, dos instancias | Sigue vivo como vía B; no compra precisión |
| 4 — atacar el búfer | **Disuelto**: la contradicción era aparente. El `buffering: disabled` del log es el modo unbuffered de la fuente asíncrona; los 960 ms son el búfer global del núcleo. No hay ajuste de fuente que tocar |

## El techo de precisión de la vía actual

| Límite | Origen |
|---|---|
| La API de posición de la fuente de medios es **en milisegundos** en los dos sentidos. A 48 kHz, 1 ms son 48 muestras | `plugins/obs-ffmpeg/obs-ffmpeg-source.c:737` (`set_time(void*, int64_t ms)`), `:730` (`get_time`) |
| La posición que se lee deriva de `next_pts`, o sea del pts del siguiente frame ya decodificado por adelantado, no del que suena | `media.c:324-333`, `media.c:1002` |

La segunda es candidata a explicar por qué el aterrizaje se lee en 1170 con un seek hacia atrás que
por construcción debería caer antes del objetivo. **No está medida.**

## Decisiones del usuario

| # | Decisión |
|---|----------|
| 1 | El bucle sirve a los dos casos —cama musical que gira indefinidamente, y vamp que espera un pie— con prioridades distintas |
| 2 | El error de región importa **por sí mismo**, no solo como síntoma del artefacto |
| 3 | La app es profesional, no un MVP: tiene que ser lo más precisa posible |
| 4 | No asumir: hacer un PoC antes de tocar la app |
| 5 | La fila de mp3 entra en el PoC |

## Las tres vías consideradas

| Vía | Qué alcanza | Coste |
|---|---|---|
| A — corregir los tiempos alrededor del seek actual (camino 2 de s107) | Decenas de ms, **no determinista**: compensa un sesgo que depende del archivo, del códec y del decode-ahead | Barato, testeable offline |
| B — dos instancias alternándose en la costura (camino 3 de s107) | Quita el hueco, **no mejora la precisión**: el punto de entrada de cada instancia sale del mismo seek en ms con el mismo sesgo | Doble de fuentes y de decodificación |
| C — decodificar nosotros el audio | Precisión de muestra por construcción y determinista: los puntos de bucle son índices, la costura es concatenación de buffers, no hay seek ni remapeo de timestamps | Subsistema nuevo; solo cubre audio |

Vía elegida para validar: **C**, por ser la única que responde a la decisión 3 en vez de acercarse.

C no es ajena a la arquitectura existente:

- FFmpeg ya corre en proceso y ya lo usamos directo, saltándonos la fuente de OBS:
  `host/src/real_obs_backend.cpp:161-169` (`avformat_open_input` en `probe_duration`).
- El bus ya es un mezclador propio de float planar con anillos que reinyecta con
  `obs_source_output_audio`: `host/src/real_obs_backend.cpp:585-632`.

## Alcance de C, si el PoC lo valida

| Variante | Contenido |
|---|---|
| C1 | Decodificador propio, salida por el bus a OBS como ahora |
| C2 | C1 más salida propia al dispositivo, opcional por bus |

Este spec cubre el PoC de **C1**. C2 queda fuera.

## Evidencia sobre la app anterior

El usuario aportó que en la app de jamming no se oían clicks. Comprobado en
`DOCS/CODING GIT/plugin OBS/jamming/jamming-display.html`:

- Reproducía con `new Audio(e.src).play()` (`:1536`, `:1547`) dentro de una browser source, de modo
  que **su audio nunca pasaba por el mezclador ni el monitoring de OBS**.
- `grep` de `loop` en ese archivo **no devuelve nada**: la app anterior no hacía bucles de región.

Vale como evidencia de que la cadena de audio de OBS es la que ensucia. **No** vale como evidencia
de que este defecto estuviera resuelto allí.

## Ubicación

Cuarta ronda dentro de `poc/`, el plugin del PoC original: 890 líneas en `poc/src/plugin-main.cpp`,
fuera del repo desde `9610655`, con su toolchain funcionando. Los resultados van a
`docs/archive/poc-resultados.md`, que sí está tracked y ya está organizado por rondas.

No se toca ningún archivo de `core/`, `host/` ni `examples/`.

**`poc/` está ignorado, así que git no preserva el banco.** Es deliberado y con precedente —el PoC
original vive igual—, pero tiene consecuencia: el registro de esto es `docs/archive/poc-resultados.md`, que
sí está tracked. Lo que no quede escrito allí se pierde cuando la carpeta desaparezca. Los dos
analizadores nuevos de la pieza 7, en cambio, van a `tools/debug/` si el PoC valida C, porque
entonces sirven para el spec de C1.

## Supuestos a validar

Ordenados para que el más barato de refutar vaya primero. A1 se mide en las dos configuraciones de
la pieza 5; los demás, en la que corresponda a lo que preguntan.

| # | Supuesto | Criterio |
|---|---|---|
| A0 | Lo leído en 31.1.1 vale para el 32.1.1 instalado | Las siete filas de "Lo leído en las fuentes de OBS" siguen en pie contra las fuentes de 32.1.1 (ver método abajo) |
| A1 | Una fuente alimentada por nosotros mantiene el reloj en OBS | **10 minutos** sonando con la traza propia acotada (ver criterio abajo), en **las dos configuraciones** de la pieza 5 |
| A2 | La costura del bucle es limpia concatenando muestras | **Cero transitorios coincidentes con las costuras**, cuyas posiciones se conocen exactamente por la derivación (pieza 6). Los transitorios de fondo se cuentan aparte y se comparan con el control sin bucle de la misma tanda |
| A3a | Lo que entregamos es la región exacta | Sobre la derivación, no sobre la grabación: las 20 vueltas son **idénticas muestra a muestra** a la concatenación esperada, calculada por separado desde el archivo |
| A3b | OBS no estropea lo que entregamos | Sobre la grabación: el intervalo entre marcas de entrada no deriva a lo largo de 20 vueltas, dentro de la resolución de la cadena de medida |
| A4 | El coste del reloj y la salida es asumible en esta máquina | Delta medido dentro del propio PoC (ver criterio abajo), no peor que el mismo delta de un `ffmpeg_source` en la misma tanda |
| A5 | Cuánto se pierde con mp3 | Sobre la derivación: el desplazamiento del punto de entrada con un mp3 respecto al wav equivalente, y si es **el mismo en las 20 vueltas** |

A1 es el supuesto de verdad: decide si C quita el problema de timestamps o solo lo mueve. Los demás
solo importan si A1 pasa.

### Método de A0

En `poc/.deps` solo está el 31.1.1, así que A0 no se puede resolver con lo que hay en disco. Hay que
traer las fuentes de la etiqueta 32.1.1 y comparar **los cuatro archivos** que sostienen la tabla:
`shared/media-playback/media-playback/media.c`, `libobs/obs-audio.c`, `libobs/obs-source.c` y
`plugins/obs-ffmpeg/obs-ffmpeg-source.c`.

A0 pasa si las funciones citadas no han cambiado en lo que la tabla afirma. Un cambio en cualquiera
obliga a rehacer la fila, no a descartarla.

### Criterio de A1

El log **no puede ser el criterio primario**, por las dos filas nuevas de la tabla de hallazgos: el
búfer global es monótono, de modo que si algo lo llevó al tope antes de la toma no habrá ninguna
línea aunque nuestra fuente vaya retrasada, y las líneas que salgan pueden ser de otra fuente.

1. **Primario**: la traza propia por bloque (pieza 6). La diferencia entre el timestamp estampado y
   `os_gettime_ns()` se mantiene acotada y **no crece monótonamente** durante los 10 minutos.
2. **Precondición de toma válida**: OBS relanzado limpio, y **ninguna línea `adding N milliseconds
   of audio buffering` en el log desde el arranque** hasta el inicio de la toma. `total_buffering_ticks`
   es interno de `obs_core_audio` y no hay API para leerlo, así que el log desde el arranque es la
   única forma de saber que el búfer está a cero. Una toma que arranque con búfer ya acumulado se
   descarta, no se interpreta.
3. **Corroboración**: ausencia de `adding N milliseconds of audio buffering` y de
   `Restarting source audio` atribuidos a nuestra fuente por nombre.

### Criterio de A4

El PoC carga el archivo en RAM, así que **mide el coste del reloj y la entrega, no el de
decodificar**. El coste de decodificación en streaming es del producto y queda fuera. Por eso A4 no
se compara contra el 26% de s105, que es del producto con motor corriendo:

- Delta = CPU del proceso con la fuente del PoC sonando, menos CPU en reposo.
- Contra = el mismo delta con un `ffmpeg_source` del mismo archivo, **en tomas consecutivas** de la
  misma tanda y máquina. Nunca las dos fuentes sonando a la vez: eso mediría la suma, no cada una.

Un A4 bueno es un **suelo**, no el coste del producto.

## Piezas del banco

**1. Material.** El tono constante de s107 servía para A2 y **no sirve para A3 ni A5**: mide cada
cuánto se repite, no qué parte del archivo suena. Un bucle que tocase 1170→3170 tendría el periodo
exacto con la región mal, y si A2 pasa no quedan transitorios de los que medir periodo alguno.

El material del PoC lleva **marca de posición**: la región empieza y acaba con tramos de frecuencia
distinta a la del cuerpo, todas de ciclo entero a la tasa del archivo. La grabación dice entonces
dónde entra cada vuelta, no solo cada cuánto. Con eso A3 y A5 se miden aunque no haya un solo click,
y A2 sigue midiéndose igual porque los tramos siguen siendo tonos de ciclo entero.

Se generan tres: wav a 44100 (la tasa de `examples/shows/media/`, verificada), wav a 48000 (la tasa
de mezcla de OBS, para separar el remuestreo del resto) y mp3 (para A5).

**2. Decodificación.** avformat/avcodec en proceso. El PoC carga el archivo entero en memoria como
float planar. Deliberado: el streaming desde disco es problema del producto y contaminaría A1 con
E/S. Consecuencia declarada: A4 no mide el coste de decodificar.

**Orden, que es una decisión y no un detalle.** Los ejemplos son 44100 y OBS mezcla a 48000
(verificado sobre los tres wav del repo). Remuestrear antes de concatenar dejaría los puntos de
bucle en muestras fraccionarias de salida, o sea perdería la precisión justo donde se promete. El
PoC **concatena en el dominio del archivo y remuestrea después**, con el remuestreador como estado
que **no se reinicia en la costura**: su filtro la cruza con continuidad, que es lo que se quiere.

"Precisión de muestra" en este documento se refiere siempre al **reloj del archivo**.

**3. El reloj.** Un hilo propio entrega bloques de 1024 muestras. El timestamp de cada bloque sale de
**un ancla única más el número de bloque**, no de acumular la duración de cada sueño: acumulando se
mide la deriva propia y se atribuye a OBS.

**4. El bucle, por índice de muestra.** `loop_start` y `loop_end` son índices. Al llenar un bloque,
si el cursor alcanza `loop_end`, sigue rellenando **el mismo bloque** desde `loop_start`. La costura
ocurre dentro de un bloque, nunca entre dos: no hay hueco ni salto que esperar.

**5. La salida, en dos configuraciones.** Una fuente asíncrona propia registrada por el PoC,
alimentada con `obs_source_output_audio` — la misma llamada que usa la fuente de OBS y la que ya usa
el bus. Se mide en las dos, porque **la primera sola validaría una configuración que C1 no va a
usar**:

- **S1, canal directo**: la fuente en un canal de salida, como la primera ronda hizo con el 62.
  Suena sin escena. Es el caso limpio, sin nada nuestro en medio.
- **S2, miembro de bus**: la fuente atada a un `spectra_bus` como miembro, con el bus mezclando y
  reinyectando. Es la configuración de C1, y es donde está lo que S1 no puede ver: **el bus no tiene
  cadencia propia, cabalga la del miembro reloj**. Mezcla desde el callback de captura de ese miembro
  y reinyecta con `out.timestamp = audio->timestamp` suyo (`host/src/real_obs_backend.cpp:585-632`,
  `attach_to_bus:440-443`).

  El callback es un `obs_source_add_audio_capture_callback`, así que **sigue disparándose con una
  fuente alimentada por nosotros**: la cadencia del bus no desaparece, pasa a ser la de la pieza 3.
  Eso es exactamente lo que S2 mide — si nuestro reloj sirve para gobernar la mezcla del bus, y no
  solo para alimentar una fuente suelta.

Un A1 que pase en S1 y falle en S2 no aprueba C1: dice que el decodificador propio sirve y que el
reloj del bus necesita diseño aparte.

**6. La derivación: lo que entregamos, antes de que OBS lo toque.** Justo antes de cada
`obs_source_output_audio`, el PoC escribe el bloque tal cual a un wav, y una línea de traza con el
número de bloque, el timestamp estampado y `os_gettime_ns()` en ese instante.

Es la pieza que hacía falta y no estaba, y resuelve tres problemas a la vez:

- **La precisión de muestra solo es medible aquí.** La grabación por loopback pasa por mezclador a
  48000, monitoring, dispositivo, captura y codificación AAC: por esa cadena no se resuelve una
  muestra. Sobre la derivación sí, porque es exactamente lo que entregamos.
- **Separa "lo hacemos mal" de "OBS lo estropea".** Con las dos señales, un defecto en la grabación
  que no esté en la derivación es de OBS, y al revés. Sin ella, todo fallo es ambiguo.
- **Verifica que las muestras son correctas, no solo que los timestamps lo son.** Un bloque perdido o
  duplicado dejaría la traza de timestamps impecable y el audio mal. La comparación muestra a muestra
  contra la concatenación esperada lo detecta; la traza sola, no.

El coste de escribir a disco es del banco y no del producto, y hay que declararlo: **la derivación se
apaga en las tomas de A4**, o mediría la escritura además del reloj.

**7. La medición sobre la grabación.** `tools/debug/obs_audio_loopback.py` graba y
`tools/debug/audio_click_meter.py` cuenta transitorios, los dos ya en el repo.
`probe_loop_seam_audible.py` es el arnés de A2 y sobrevive en el scratchpad de s107, pero **conduce
una cue de Spectra**: hay que reapuntarlo a la fuente del PoC.

Dos analizadores nuevos, porque el de s107 solo cuenta transitorios:

- **Comparador de derivación** (A3a, A5): lee el wav derivado y lo compara muestra a muestra con la
  concatenación esperada, calculada por separado desde el archivo original. Devuelve, por vuelta, el
  desplazamiento del punto de entrada.
- **Localizador de marcas** (A2, A3b): localiza en la grabación los tramos de marca de la pieza 1, y
  devuelve el intervalo entre entradas y la posición de cada costura. Las posiciones de costura son
  las que A2 necesita para preguntar si hay un transitorio **ahí** y no en cualquier sitio.

## Fuera de alcance

Varispeed, fades, envolventes, panorama, vídeo, streaming desde disco, más de una fuente sonando a
la vez, y la salida propia al dispositivo (C2).

La mezcla en bus **entra** en alcance, pero solo lo que A1 necesita: una fuente del PoC como miembro
de un bus (S2). No entran varios miembros a la vez ni los envíos con trim.

## Límites conocidos, que el PoC no quita

- **Con formatos comprimidos la precisión de muestra no existe para nadie**: mp3 y aac llevan retardo
  de codificador y muestras de relleno. Con PCM y FLAC sí. Lo que C compra con un mp3 es que el error
  sea el mismo siempre en vez de distinto cada vuelta. A5 lo mide.
- **A2 tiene suelo y no es cero**: el residuo de 1-2 clicks por 30 s del monitoring de OBS (s104,
  s105) sigue ahí y C1 no lo quita. Hay que medir el mismo montaje **sin bucle** en la misma tanda,
  como control, para distinguir la costura del suelo.
- **A4 se mide contra una máquina concreta.** Un resultado bueno aquí no es un resultado bueno en
  general, ni al revés.
- **C1 no quita el residuo de clicks del monitoring.** Eso es C2.

## Qué se decide con cada resultado

| Resultado | Decisión |
|---|---|
| A0 falla | La tabla de lectura se rehace contra 32.1.1 **antes de medir nada más**. El razonamiento que descartó los caminos 1 y 4 se apoya entera en ella, así que un A0 rojo puede reabrirlos |
| A1 falla en S1 | C está muerta: el problema no es el `ffmpeg_source` sino la cadena asíncrona de OBS. El trabajo bueno pasa a ser A, asumiendo su techo. C2 sube de opcional a único camino a la precisión |
| A1 pasa en S1 y falla en S2 | El decodificador propio sirve y el reloj del bus necesita diseño aparte. C1 sigue viva con una pieza más |
| A1, A2 y A3a pasan | C1 se diseña e implementa como spec propio, con el PoC como evidencia |
| A3a pasa y A3b falla | Lo que entregamos es exacto y OBS lo estropea. Eso no lo arregla C1, y es el argumento de C2 |
| A2 falla con A3a en verde | La concatenación es correcta muestra a muestra y aun así se oye: el artefacto no está en la costura sino en la cadena. Se investiga dentro del PoC, no en la app |
| A4 falla | No mata C, la condiciona: se anota el coste y se decide si esta máquina es el objetivo o el peor caso |
| A5 sale grande pero constante | No bloquea nada: se anota como límite de los formatos comprimidos y se decide en C1 si se compensa |
| A5 sale variable entre vueltas | C no cumple la decisión 3 con mp3. Habría que decidir si el producto exige PCM para bucles precisos |

## Huecos corregidos

Dos pasadas por escenarios, no por líneas. Se anotan porque varios invalidaban criterios que
parecían razonables escritos, y uno era una afirmación falsa.

### Segunda pasada

| # | Hueco | Corrección |
|---|---|---|
| H1 | El criterio de A1 podía dar **falso aprobado**: con el búfer global ya en el tope, `add_audio_buffering` retorna sin registrar nada aunque nuestra fuente vaya retrasada; y las líneas que salgan pueden ser de otra fuente, porque el mecanismo es global | El log pasa a corroboración; el criterio primario es la traza propia. Se añade precondición de toma válida |
| H2 | **A2 pasando destruía el instrumento de A3**: el periodo se medía por el espaciado de transitorios, y con 0 transitorios no hay nada que espaciar. Además un bucle 1170→3170 tiene el periodo exacto y la región mal | Material con marca de posición (pieza 1); A3 mide fase, no periodo |
| H3 | A5 no era medible sin marca | Lo resuelve la misma pieza 1 |
| H4 | A1 validaba **una configuración que C1 no usa**: el bus no tiene reloj propio y el PoC medía solo el canal directo | Dos configuraciones, S1 y S2 (pieza 5) |
| H5 | Orden de remuestreo sin decidir, con los ejemplos a 44100 y OBS a 48000 | Concatenar en el dominio del archivo, remuestrear después, sin reiniciar el remuestreador en la costura (pieza 2) |
| H6 | A4 comparaba el PoC sin motor contra el 26% del producto con motor, y además el PoC no decodifica en tiempo real | A4 pasa a ser un delta medido dentro del PoC, declarado como suelo |
| H7 | "Varios minutos" y "N vueltas" sin números | 10 minutos, 20 vueltas |

### Tercera pasada

| # | Hueco | Corrección |
|---|---|---|
| H8 | **El criterio de A3 era físicamente inmedible**: pedía +/-1 muestra sobre una grabación que atraviesa mezclador, monitoring, dispositivo, captura y AAC | A3 se parte: A3a sobre la derivación (exacto), A3b sobre la grabación (sin deriva) |
| H9 | **A2 no podía pasar nunca**: pedía 0 transitorios absolutos con un suelo reconocido de 1-2 por 30 s | Cero transitorios **en las costuras**, cuya posición se conoce; el fondo se cuenta aparte contra el control |
| H10 | **Nada comprobaba que las muestras entregadas fuesen correctas**: un bloque perdido dejaría la traza de timestamps impecable | La comparación muestra a muestra de la pieza 6 |
| H11 | **A0 no era ejecutable**: pedía verificar contra unas fuentes que no tenemos | Método explícito: traer la etiqueta 32.1.1 y comparar los cuatro archivos |
| H12 | La tabla de decisiones no cubría A0 fallando, A5, ni S1 contra S2 | Cinco filas nuevas |
| H13 | **Afirmación falsa**: "si el miembro deja de ser un `ffmpeg_source`, ese reloj desaparece". No desaparece: `on_member_audio` es un `obs_source_add_audio_capture_callback` y se dispara igual | Reescrito: la cadencia del bus pasa a ser la nuestra, y eso es lo que S2 mide |
| H14 | El spec no decía qué pasaba con los cuatro caminos de s107, que es de donde viene el encargo | Tabla de estado de los cuatro |
| H15 | `poc/` está ignorado y el spec no declaraba la consecuencia | Dicho, con qué se preserva y dónde |

## Pendiente que este PoC no cierra

La instrumentación `SPECTRA_LOOP_DEBUG` que s104 dejó en `host/include/spectra_host/media_playback.h`
está atada a cerrar el TODO del bucle. El PoC no lo cierra, así que **la instrumentación se queda**.
