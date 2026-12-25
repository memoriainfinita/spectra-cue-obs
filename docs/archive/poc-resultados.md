---
created: 2026-07-02
status: completado
codigo: ../poc/
---

# PoC — resultados

Objetivo: validar los supuestos técnicos de la vía híbrida (motor nativo C++ + UI en browser panel) antes del diseño. Criterio de éxito: dock con HTML cuyo botón dispara un sonido.

## Entorno

- OBS Studio 32.1.1 (Steam: `C:\Program Files (x86)\Steam\steamapps\common\OBS Studio`)
- Toolchain instalado en esta PoC: VS 2022 Build Tools 17.14 + Windows SDK 10.0.22621 + CMake 4.3.3 (winget)
- Base: obs-plugintemplate (master, jul 2026), renombrado `spectra-poc`, `ENABLE_FRONTEND_API` + `ENABLE_QT` + Qt6 Network

## Resultados

| Supuesto | Resultado |
|----------|-----------|
| Toolchain Windows | Compila a la primera; plugin carga en OBS 32.1.1 |
| Browser panel desde plugin de terceros | Dock CEF funcionando; `obs_browser_init_panel()` devuelve QCef, panel API v3 |
| `window.obsstudio` en panels | Presente, v2.26.8 |
| Audio sin escena | `ffmpeg_source` oculto en canal 62: suena sin fuentes en escena, visible en el mixer, retrigger fiable en ráfaga (<300 ms entre disparos) |
| Imagen sobre programa | `image_source` en canal 61: aparece/desaparece sobre la salida de programa sin tocar escenas |
| Canal JS→C++ | Servidor HTTP local (QTcpServer, 127.0.0.1:42839) + `fetch()` desde el panel: round-trip 6.4 ms |

### Segunda ronda (2026-07-02)

| Supuesto | Resultado |
|----------|-----------|
| Multi-voz simultánea | 3 `ffmpeg_source` en canales 58-60 disparados a la vez: acorde completo audible, retrigger en ráfaga fiable |
| Fade por rampa de volumen | QTimer 20 ms + `obs_source_set_volume`, rampa de 2 s: progresivo, sin saltos audibles |
| Acceso a archivos locales | `QFileDialog::getOpenFileName` nativo abierto desde el bridge (endpoint `/video`): devuelve ruta real al plugin; patrón validado para cargar media desde la UI web |
| Vídeo con movimiento | mp4 del usuario en loop sobre el programa (canal 56): fluido, con su audio, toggle on/off inmediato |

### Tercera ronda (2026-07-04)

Validación de los dos supuestos técnicos marcados en `diseno.md`:

| Supuesto | Resultado |
|----------|-----------|
| Geometría de vídeo vía escena privada | `obs_scene_create_private` + `obs_scene_add` + transform de scene item (pos, escala 0.5, rot 15°) + filtro `color_filter_v2` (opacity 0.6), escena en canal 55: vídeo sobre programa transformado y semitransparente, toggle fiable |
| Ruteo de audio a tracks + monitoring | `obs_source_set_audio_mixers` (máscara de tracks) + `obs_source_set_monitoring_type` sobre source en canal 54: los tres estados (tracks sin monitor / monitor sin tracks / todo) observables en mixer y Advanced Audio Properties |

Bug encontrado y resuelto: el filtro de color creado con id `color_filter` (v1) interpreta
`opacity` como entero 0–100 — un double 0.6 se trunca a 0 y el vídeo queda invisible
(pero audible). OBS 32 registra la versión actual como `color_filter_v2`, con opacity
float 0.0–1.0. Diagnóstico por log: la escena se creaba y asignaba sin errores.

### Cuarta ronda (2026-08-16) — decodificar el audio nosotros

Spec `superpowers/specs/2026-08-15-spectra-own-audio-decoder-poc-design.md`, plan
`superpowers/plans/2026-08-15-own-audio-decoder-poc.md`. La pregunta: si Spectra decodifica el audio
de una cue por su cuenta y alimenta una fuente de OBS con sus propias muestras, ¿desaparece el
artefacto del punto de bucle que s107 midió en el camino actual?

**Entorno, distinto del de las tres rondas anteriores.** Steam actualizó OBS de 32.1.1 a **32.2.1**
el 2026-08-16 a la 1:00, durante la sesión que midió la ronda anterior. La 32.2.1 trae FFmpeg 8
(`avformat-62`, `avutil-60`, `swresample-6`) y los dos plugins importaban FFmpeg 7.1: dejaron de
cargar con `LoadLibrary failed ... (126)`, tanto `spectra-poc` como `spectra-obs`. Resuelto con
obs-deps **2026-07-15**, cuyas DLL coinciden una a una con las instaladas, y recompilando los dos.
A0 reverificado contra fuentes de 32.2.1: **7 de 7 en verde** (`poc/tools/a0_verify.md`).

**El defecto que invalidó las tomas de la ronda anterior.** `OBSBasic::ClearSceneData()` pone a
`nullptr` los 64 canales de salida, y corre al cargar la colección de escenas, o sea **después** de
`obs_module_post_load`. La ronda 4 armaba sus canales en `post_load`, así que OBS se los llevaba un
segundo más tarde. La fuente seguía viva y su hilo de reloj seguía entregando muestras —la
derivación crecía— pero la mezcla solo acumula desde fuentes de canal (`obs-audio.c:681`), de modo
que no llegaba a la mezcla ni al monitor. El código es igual en 32.1.1: **las tres tomas mudas de la
sesión anterior tienen esta única causa**, no el dispositivo de audio. Arreglado armando los canales
en `OBS_FRONTEND_EVENT_FINISHED_LOADING`, y confirmado por el arreglo: la misma toma que daba cero
pasa a dar señal sostenida.

| Supuesto | Resultado |
|----------|-----------|
| A0 — la lectura de las fuentes de OBS | 7/7 en verde contra 32.2.1 |
| A1 — el reloj propio no deriva | Retrasos de 65 y 44 microsegundos y 6 ns en la traza; derivación creciendo a 97 KB/s exactos (48000 muestras x 2 bytes) |
| A2 — transitorios en las costuras | **1 transitorio en 44,69 s, y está en t=0**, el arranque de la grabación. 22 costuras, ninguna con transitorio. Suelo mediana 135, p95 139 |
| A2 — réplica en un segundo dispositivo | Misma cifra por el endpoint HDMI, con material a -12 dBFS: 1 transitorio en t=0, 22 costuras limpias, suelo 19/20 |
| A2 — contra el camino actual | s107, material equivalente: **3 transitorios por vuelta**, 13 en ~14 s |
| A3a — precisión de muestra | Exacto: 20 vueltas, desplazamiento 0, cero muestras distintas frente a la concatenación esperada |
| A3b — intervalo de vuelta | 22 entradas, 21 intervalos, **todos 2000,0 ms**, sin deriva en 45 s. Resolución del localizador: ventana de 10 ms |
| A4 — coste de CPU | Reposo 22,1% de un núcleo; `ffmpeg_source` estándar en bucle 23,4%; fuente del PoC 24,3%. El PoC cuesta ~0,9 puntos más que la fuente estándar |
| A5 — con mp3 | Desplazamiento **0 en las 20 vueltas**, idéntico. No exacto muestra a muestra: diferencia máxima 606 y media 383 sobre amplitud 20000 (1,9%), acotada y sin crecer — ruido del códec, no desalineación |

**A2 no se puede medir con el material marcado.** Su cola de 100 ms a 400 Hz empalma con su cabecera
de 100 ms a 600 Hz, y el detector mide segunda diferencia: un cambio de frecuencia la rompe aunque el
empalme sea perfecto. Medido: 23 transitorios, uno por costura, con el mecanismo que en material sin
marcas da cero. Las marcas siguen haciendo falta para A3b, que pregunta *qué parte* del archivo entra.
Material sin marcas para A2: tono constante de 480 Hz, que a 48 kHz son 100 muestras por ciclo, así
que una región en milisegundos enteros es un número entero de ciclos y una costura correcta es
continua por construcción.

**Confirmación de oído**, del usuario, escuchando el bucle por la tele: sin artefactos salvo al
iniciar el audio. Coincide con el recuento.

**El nivel grabado depende del volumen del endpoint, no del camino.** Por Synaptics, material de
20000 sale a 31000; por el HDMI, material de 8000 sale a 4748. Grabando la mezcla directa, el mismo
material da 20446, que es lo correcto.

**Aparte del PoC, medido en la misma sesión**: el plugin del producto funciona en 32.2.1 — cue de
audio disparada por el bridge y grabada en la mezcla a pico 32749.

### Quinta ronda (2026-08-16) — pregunta 1: N fuentes a la vez

La pregunta: si N cues, cada una con su hilo de reloj, conviven en esta máquina de 4 hilos. Decide
si "un hilo por cue" sigue en pie, que es la decisión de arquitectura más cara de revertir después.

**Método.** `SPECTRA_POC_INSTANCES=N` monta N fuentes privadas, una por canal desde el 40, cada una
con su hilo de reloj y su traza. OBS **relanzado limpio en cada toma** (`poc/tools/run_take.ps1`),
porque el búfer global es monótono y una toma sobre una sesión que ya bufereó no puede decir nada
sobre búfer. Entorno construido a mano, sin heredar `SPECTRA_POC_*`. Tomas de 150 s con
`material-48000-plain.wav`, región 1000-3000 ms, sin derivación (escribe 97 KB/s por instancia desde
el hilo de reloj y contaminaría la cifra de CPU). CPU en 5 ventanas de 20 s tras 30 s de
asentamiento.

| Toma | CPU mediana (min-max) | Trazas | Retraso mediana | Bloques tarde >1 bloque |
|------|----------------------|--------|-----------------|-------------------------|
| Reposo | 21,1% (19,8-23,7) | — | — | — |
| N=1 | 29,0% (26,0-36,4) | 1/1 `bounded` | 0,007 ms | 76 de 7076 |
| N=4 | 31,5% (29,0-34,8) | 4/4 `bounded` | 0,008-0,171 ms | 92-97 de ~7077 |
| N=8 | 33,4% (27,2-37,0) | 8/8 `bounded` | 0,005-0,249 ms | 246-282 de ~7073 |

**Ocho hilos de reloj conviven.** Las ocho trazas dan `bounded`, y las cuatro tomas dan **cero**
`adding N milliseconds of audio buffering` y **cero** `Restarting source audio`.

**Lo que sí escala con N es el retraso**: los bloques que llegan más de un bloque (21,3 ms) tarde
pasan del 1,1% con una instancia al 3,8% con ocho. No llega a lo que libobs mira, pero es la
tendencia a vigilar.

**Los picos grandes no son contención entre hilos.** Caen en el **mismo número de bloque en todas las
instancias** —2986/3080 con N=8, 6609 con N=4—, o sea que se para el proceso entero. Máximos de 133
a 156 ms con N=8, 103 ms con N=1.

**La CPU no escala por instancia, y no se sabe por qué.** La primera instancia cuesta 8 puntos sobre
reposo; cada instancia adicional, 0,6. El escalón de la primera está fuera de la dispersión de la
medida (±3-4 puntos); el incremento por instancia está dentro. **La hipótesis del temporizador queda
descartada leyendo las fuentes**: libobs ya sube la resolución del proceso a 1 ms en su `DllMain`
(`platform-windows.c:785`), así que nuestra llamada a `timeBeginPeriod(1)` es redundante y no puede
explicar el escalón. Sí queda leído que `os_sleepto_ns` duerme hasta 1 ms antes del objetivo y
**gira en vacío** con `YieldProcessor` ese último milisegundo, cada bloque (`platform-windows.c:338`),
pero un giro por instancia predice un coste proporcional a N que la medida no da. Sin explicación.

**Corrección a A4 de la cuarta ronda.** Aquella toma daba 0,9 puntos de coste para la fuente del PoC
sobre un `ffmpeg_source`, y 2,2 sobre reposo. Con reposo idéntico (22,1% en la primera toma de esta
sesión, la misma cifra que A4) **una instancia cuesta 8 puntos**, medido en cinco ventanas. La cifra
de A4 no se reproduce y no se usa.

**Lo que esta ronda NO mide.** Nada se escuchó ni se grabó: el criterio es la traza y el log. Las N
instancias van en canales independientes, no mezcladas en un bus, porque el bus de la ronda 4
**no mezcla** —`round4_member_audio` reemite el miembro que dispare, así que con N miembros ganaría
el último—. **N cues propias mezclándose en un bus sigue sin medirse**, y es código que no existe.

**Dos defectos del arnés, encontrados y corregidos midiendo.** El guion enganchaba el log de la toma
anterior, porque el marcador de la toma en reposo ya estaba en él, y reportaba recuentos de otra
corrida como propios. Y una sola ventana de CPU no era legible: leyó 26,6% para dos instancias y
32,3% para una, que no es una medida de N sino de la dispersión.

### Quinta ronda (2026-08-16) — pregunta 2: salida propia al dispositivo

La pregunta: si sacar el audio nosotros al dispositivo compra lo que creemos. Tres cosas medibles —el
residuo de clicks, la latencia de GO a sonido (**nunca medida hasta hoy**) y la deriva contra el
reloj de mezcla de OBS— y una cuarta, el modo exclusivo, que no se puede observar.

**Método.** Un productor dirigido por el evento de WASAPI entrega **el mismo bloque** al dispositivo
y a `obs_source_output_audio`. Con `SPECTRA_POC_DEVICE` sin poner, el camino es el de la ronda 4, sin
tocar. OBS relanzado limpio en cada toma. Grabación **por captura directa del endpoint**
(`wasapi-manual loopback`), sin OBS de por medio: `record_poc.py` crea un `wasapi_output_capture`
dentro de OBS, y en OBS 32 una captura que comparte dispositivo con el monitoring pone a cero los
búferes de mezcla de las fuentes en `MONITOR_AND_OUTPUT` (`obs-audio.c:510-553`).

**Lo que acepta cada endpoint, medido antes de nada** (`poc/tools/wasapi_endpoints.md`): en
compartido float32 con búfer de 1056 tramas (22,00 ms) y `GetStreamLatency` **0,00 ms**; en exclusivo
**int16** —float32, int32 e int24 rechazados— con búfer de 160 tramas (3,33 ms) y latencia 3,33 ms.
Idéntico en Synaptics y en el HDMI de la tele.

#### B1 — la deriva: 0,0070 ms/min

Toma de 10 minutos con el dispositivo mandando, una instancia.

| | medido |
|---|---|
| bloques / tramas | 60047 / 28.823.136 (600,5 s) |
| veredicto | `bounded` |
| retraso mediana | −4,007 ms |
| primera / última ventana | −4,212 / −4,001 ms |
| **pendiente** | **0,0070 ms/min** |
| `adding N milliseconds` | 0 |
| `Restarting source audio` | 0 |
| CPU mediana | 30,1% (26,8-31,8) |

**0,0070 ms/min son 0,117 ppm**, con cristales típicos entre 20 y 100 ppm: en esta máquina el reloj
del dispositivo y el del sistema no divergen de forma apreciable en diez minutos. El retraso mediano
**negativo** no es un defecto: la marca va 4 ms por delante del reloj de pared porque entregamos al
búfer audio que sonará después, y esa distancia no crece (−4,212 a −4,001 de la primera a la última
ventana). La CPU es la misma que la del hilo de reloj propio (30,3% en la toma de no-regresión).

#### B2 — los clicks: cero por los dos caminos

Cuatro tomas de 30 s **alternadas** (nuestra salida, monitoring de OBS, nuestra salida, monitoring),
una sola cadena abierta en cada una, mismo endpoint, `material-48000-plain.wav` con región
1000-3000 ms (15 costuras por toma). Cadena verificada en el log de cada toma: 1 y 3
`device-driven thread`, 2 y 4 `clock thread` + `MONITOR_ONLY`.

| Toma | Cadena | Transitorios | Suelo residual (mediana / p95) | Pico |
|---|---|---|---|---|
| 1 | nuestra salida | **0** | 150 / 152 | 32297 |
| 2 | monitoring OBS | **0** | 150 / 152 | 32297 |
| 3 | nuestra salida | **0** | 150 / 152 | 32297 |
| 4 | monitoring OBS | **0** | 150 / 152 | 32298 |

**Regla de decisión, escrita en el plan antes de mirar los números**: si nuestra cadena da 0 en las
dos tomas y el monitoring da 1-2 por 30 s, independizarse compra el residuo; si las dos dan lo mismo
dentro de ±1, **no lo compra en este eje**. Las dos dan 0. **No lo compra.**

Lo que esto compara son **salidas**, no lectores: las dos cadenas reproducen nuestro bucle sin
costura, así que el residuo de 1-2 clicks por 30 s del camino roto del producto no aparece en
ninguna. La cadena de monitoring de OBS, alimentada con un lector que no reinicia, no ensucia nada.

#### B3 — la latencia de GO a sonido, medida por primera vez

Diez disparos por cadena, `material-48000-burst.wav`, con el lector puesto en la primera muestra del
tono antes de cada GO. El GO se sella con `os_gettime_ns` en la primera línea del manejador; el
sonido, con la posición QPC que el propio motor de captura da para el paquete. Mismo reloj los dos.

| Cadena | Mediana | Min / max | Dispersión | Profundidad de búfer |
|---|---|---|---|---|
| Nuestra salida (compartido) | **42,99 ms** | 39,40 / 45,49 | **6,09 ms** | 1056 tramas (22,00 ms) |
| Monitoring de OBS | **33,15 ms** | 27,72 / 46,22 | **18,50 ms** | pide 1 s, sin evento (`wasapi-output.c:197`) |

**La nuestra es 10 ms más lenta en mediana y tres veces más consistente.** Lo primero era previsible y
está en el mecanismo: con el dispositivo mandando hay silencio ya encolado por delante del GO, y esa
cola es el búfer de 22 ms. Lo segundo no se había previsto y es lo que un espectáculo nota: la cadena
de OBS varía 18,5 ms entre disparos, la nuestra 6,1.

Diez de diez disparos utilizables en las dos cadenas, con suelo **0,00000** en todos.

#### B4 — el exclusivo: modelo, no observación

**No se puede medir por captura**, y eso está verificado y no supuesto
(`poc/tools/verify_exclusive_deafness.md`): la captura por loopback de un flujo exclusivo no graba
silencio, **no captura ni una trama**, porque el loopback compartido no entrega paquetes cuando el
motor compartido no corre — que es lo que un flujo exclusivo provoca. El control en compartido, en la
misma tanda, sí se oye (258240 tramas, pico 0,9866, 480 Hz en la grabación).

Modelo, con las dos cifras medidas del endpoint: la parte de dispositivo baja de **22,00 ms** de
búfer más el motor compartido, a **3,33 ms** de búfer con `GetStreamLatency` de 3,33 ms y sin motor
compartido en medio. La parte común —HTTP, salto entre el hilo de Qt y el productor— no se separa con
la instrumentación de hoy, así que **no se publica una cifra total de exclusivo**.

**Medido de paso, y pesa más que el modelo**: un endpoint tomado en exclusivo rechaza a cualquier
otro con `AUDCLNT_E_DEVICE_IN_USE`. Si la salida propia va en exclusivo, **OBS no puede sonar por ese
dispositivo**: exige endpoint dedicado. Es una restricción de producto, no del banco.

#### Lo que la pregunta 2 deja decidido

- **La salida propia funciona y es estable**: diez minutos sin un evento de búfer ni un reinicio, con
  deriva de 0,117 ppm y sin coste de CPU frente al hilo de reloj.
- **En clicks no compra nada** en esta máquina: cero por los dos caminos.
- **En latencia mediana tampoco**: es 10 ms más lenta que el monitoring de OBS en compartido. Lo que
  sí compra es **estabilidad**, tres veces menos dispersión.
- **El exclusivo no es gratis**: se lleva el dispositivo entero, y en esta máquina solo acepta int16.

#### Defectos del arnés encontrados midiendo

- **La ventana de suelo se solapaba con el tono** cuando el reproductor arrancaba antes que el
  grabador: suelo y pico salían iguales y la toma se leía como muda. Pasó dos veces, en la tarea 5 y
  en las cuatro tomas de B2, donde el veredicto automático dice "SILENT" sobre grabaciones que tienen
  señal a −0,1 dBFS. El recuento de transitorios no depende de ese veredicto.
- **El camino de silencio del productor no escribía traza**, así que una toma con GO y pausa empezaba
  en el bloque 1854 con un hueco de 83 bloques — indistinguible de un hilo de reloj muerto.
- **El analizador multiplicaba bloques por 1024** para dar la duración, y con el dispositivo mandando
  los bloques son de 480 y 1056: daba 1281 s de audio para una toma de 600 s.

### Sexta tanda (s114, 2026-08-16) — producto contra C1, medidos el mismo día

Motivo: los números del camino actual venían de s107, tomados contra OBS 32.1.1 y con un arnés sin
ninguna de las protecciones que el banco aprendió después. Compararlos con los de C1 comparaba dos
métodos tanto como dos caminos.

Cuatro tomas alternadas producto / PoC. OBS 32.2.1, relanzado limpio en cada toma. Material
`material-48000.wav`, región 1000-3000 ms. Mezcla verificada a **48000 en los cuatro logs**, igual
que el material: sin remuestreo en medio. Analizador `tools/audio_bench/derived_marks`, el mismo
para los cuatro.

| | Producto | PoC C1 |
|---|---|---|
| Marca de entrada (100 ms intactos) | 99, 99, 97, 98, 97 | 99, 98, 98, 98, 98, 98, 98 |
| Marca de salida (100 ms intactos) | 85, **62, 62, 62**, 101 | 99, 99, 99, 99, 99, 99 |
| Periodo (región = 2000,0 ms) | 1987,0 · **1962,0 · 1963,0 · 1963,0** | **2000,0** × 5 |
| `Restarting source audio` | 8 | 0 |
| `adding N milliseconds` | 1 | 0 |

Las dos tomas de cada camino dan resultados **idénticos hasta el último dígito**.

- **El defecto es salir pronto, no entrar tarde.** Las marcas de entrada están íntegras en todas las
  vueltas; las de salida están cortadas 38 ms. La región que suena es **1000→2962**, no 1170→3048.
- **Corrige el diagnóstico de s107.** Aquel 1170 se leyó de `media_time()`, que deriva de `next_pts`
  — el frame decodificado por adelantado, no el que suena. El spec de la cuarta ronda ya marcó esa
  lectura como sospechosa y la dejó sin medir. La derivación mide lo entregado.
- **Es determinista**: los mismos 85/62/62/62 en las dos tomas. No es jitter del tick del motor, que
  habría variado entre tomas.
- Los 1963 ms reproducen el 1,963 s de s107, con el mecanismo ahora visible.

Límites de esta tanda, declarados:

- Un material, una tasa, una máquina, una versión de OBS.
- Determinista **para este archivo**. El spec advierte que el sesgo de la vía A depende del archivo y
  del códec; con un solo material no se puede saber si sería compensable en general.
- El producto corrió con bucle finito de 5 y el PoC con bucle infinito. La última salida íntegra del
  producto es artefacto de esa diferencia, no un resultado.
- Las browser sources de jamming del usuario estaban cargadas en las cuatro tomas por igual, y entran
  en los recuentos de búfer y reinicios.

#### Defectos encontrados construyendo el instrumento

Cinco del banco, todos por tests y ninguno visible leyendo:

- El correlador de `compare_derived` **recortaba en silencio**: reportó 460 para un desplazamiento
  real de 8160 muestras. Y ensanchar la ventana no lo arregla, lo empeora: dio −14340, que son 225
  periodos exactos del tono de cuerpo. Su alcance queda fijado por un test.
- El detector de banda disparaba al **empezar a solapar** la marca, situando el borde hasta una
  ventana antes. Mide el cruce del 50%, cuyo sesgo es constante.
- La banda de cabecera (600 Hz) disparaba **dentro de la marca de cola**: un tono puro de 400 Hz fuga
  más al bin de 600 que al de 480. La medida se toma contra los tres tonos.
- Una **costura se leía como marca**, 7 detecciones para 4 vueltas: una discontinuidad tiene energía
  en todas las bandas.
- Sin **calibrar contra una marca intacta**, el sesgo del propio analizador se leería como el
  hallazgo. La calibración es la primera comprobación de la suite.

Dos del arnés, encontrados corriéndolo:

- La derivación fue a parar a un **flujo alternativo de NTFS**: el bus se llama `Spectra Bus: Main` y
  los dos puntos en una ruta de Windows abren un stream. Quedó un archivo de cero bytes, que se lee
  igual que un grifo que nunca escribió.
- El arnés conectaba con la línea `spectra: bridge on`, que se escribe **antes** de que cargue el
  panel CEF. Esperar al target de CDP arregla la carrera y además deja que OBS termine de arrancar,
  que es lo que le permite atender el cierre.

Uno de método, que habría invalidado la comparación entera:

- `-Instances 1` **no da "una instancia del camino C1"**: `SPECTRA_POC_INSTANCES` selecciona la ronda
  5, cuyas instancias se indexan desde **uno**, y solo el índice cero escribe derivación. La ausencia
  de esa variable es lo que selecciona la ronda 4, que es C1. La primera toma corrió el camino
  equivocado sin derivar. `run_take.ps1` tiene ahora `-Round4`.

### Séptima tanda (s117, 2026-08-18) — la frontera del bus

Motivo: el mezclador de bus del producto nunca se había medido con miembros gobernados por nuestro
reloj. Dos fronteras: **F1**, la cue como fuente de OBS empujando a un anillo; **F2**, la cue
entregando directa al bus por tirón. La recomendación del spec era F2, y la tanda mide las dos para
poder refutarla.

Trece tomas válidas, OBS 32.2.1 relanzado limpio en cada una, F1 y F2 alternadas dentro de cada par
comparable. Mono a 48000, declarado en el log de las trece. Cuatro miembros de tono puro —400, 600,
1000 y 1500 Hz— con regiones de 2000, 1500, 1300 y 1100 ms: envergaduras no múltiplas entre sí, y
cada una un número entero de ciclos de su tono (800, 900, 1300 y 1650). Dll del PoC construido a las
00:49 del mismo día, con los ocho arreglos de s116 dentro. Banco en verde antes de medir: 46 checks
de C++ y 69 tests de Python.

`push_mixer.h` leído contra `real_obs_backend.cpp:563-641` antes de la primera toma: reproduce el
tope de ~1 s (`:592`) y el consumo `min(frames, ring.size())` (`:607`), que son las dos conductas que
la tanda observa. No lleva ganancia de master ni de send, panorama por miembro, balance de bus ni
multicanal: caminos que la tanda no ejercita, porque corre en mono y sin volumen.

| | F1 | F2 |
|---|---|---|
| E2, 2 miembros (`e23-*-2`) | 97,5 % de muestras discrepantes | **exacto**, 0 de 2.922.496 |
| E2, 4 miembros (`e23-*-4`) | 99,6 % discrepantes | **exacto**, 0 de 2.918.400 |
| E2, desplazamiento por miembro | **16** y **32** muestras (mód. periodo) | **0** |
| E2, acumulación en 5 min (`e2-F1-long`) | **0,0 muestras/min** | — |
| E1, retardo mediano en 10 min (`e1-*`) | 0,418 ms | **0,032 ms** |
| E1, peor pico | 41,1 ms | **9,1 ms** |
| E1, pendiente | −0,0031 ms/min | −0,0009 ms/min |
| E3, costura contra fondo p99 | 155 contra 300 | 192 contra 289 |
| E4, se va un miembro normal | **pierde 1024 muestras** | no pierde nada |
| E4, se va el reloj | la promoción tira **1024** más | no aplica |
| E6, miembro ajeno | — | pierde el bloque 0, exacto después |

- **F2 es exacto muestra a muestra**, con dos miembros y con cuatro. El tirón entrega a cada lector el
  mismo recuento en cada bloque, así que la alineación es propiedad de la estructura y no un acuerdo
  entre relojes, que es lo que el spec predecía y lo que E2 estaba puesto para poder desmentir.
- **F1 no acumula deriva, pero nace desalineado y no se corrige nunca.** Los miembros 1 y 2 leen 16 y
  32 muestras de desplazamiento y los otros dos cero, idénticos en la toma de 60 s y en la de 300, y
  constantes en las 300 ventanas de un segundo. La pendiente es 0,0 muestras/min. El defecto no es
  que se separen: es que arrancan separados.
- **E1 no separa a las dos por deriva, sino por retardo.** Las dos fronteras quedan acotadas y ninguna
  deriva en diez minutos (28.169 y 28.171 bloques). Pero F2 entrega con un retardo mediano trece veces
  menor y su peor pico es 4,5 veces más pequeño.
- **Las costuras están limpias en las dos.** El pico en las costuras queda por debajo del fondo p99 de
  la propia toma, y los controles sin región dan el mismo fondo (300 y 289). El material está
  construido para que un bucle correcto sea continuo, así que lo que E3 pregunta es si el **lector**
  introduce una discontinuidad. No la introduce, por ninguna de las dos fronteras.
- **E4 responde al TODO que s107 dejó "leído y no medido"**: sí, el anillo llega a acumular en
  operación normal. Un miembro que se va deja **1024 muestras** (21,3 ms) que no suenan nunca
  (`member 1 left with 1024 samples in its ring`), y cuando el que se va es el reloj, promover al
  superviviente tira **otras 1024** de su atraso (`member 1 promoted to clock, 1024 samples of its
  backlog dropped`). En F2 no hay anillo: `no ring to leave behind`. La salida no produce
  discontinuidad medible en ninguna de las tres tomas —picos de 311, 311 y 293 contra fondos de 294,
  281 y 280—, o sea que la pérdida es un hueco en el contenido de ese miembro, no un click.
- **E6, la única condición que podía refutar F2, la pasa.** El miembro ajeno pierde su bloque 0 —960
  discrepancias, todas dentro de las primeras 1024 muestras, coincidiendo exactamente en los cruces
  por cero de su tono, que es el patrón de una contribución que falta entera— y desde la muestra 1024
  la mezcla es exacta hasta el final. Sus 1024 primeras muestras se descartan, no se retrasan.

#### Límites declarados

- **El desplazamiento solo es conocible módulo el periodo del tono.** El material de cada miembro es
  un tono puro en bucle sobre ciclos enteros, así que su señal emitida es un seno continuo: el 16
  podría ser 16+80k. La tanda demuestra que F1 desalinea y que F2 no, no cuánto desalinea F1.
- **E5 no se tomó** (decisión del usuario en s117, para acortar la tanda). La tanda no dice nada sobre
  coste de CPU de una frontera contra la otra.
- **El F1 del banco no cruza libobs por miembro**: sus hilos empujan directos al `PushMixer`, así que
  la tanda **subestima el coste de F1**. Declarado ya en s116.
- **Todos los miembros arrancan a la vez**: un miembro que se une a mitad de corrida sigue sin
  medirse. Declarado ya en s116.
- **Un evento de búfer de OBS en 1206,0 s de F1**, a los 64 s de `e2-F1-long` y atribuido por OBS a
  `spectra-poc-round6-bus`. `e1-F1` corrió 600,9 s en la misma frontera con cero. Queda como
  observación, no como cifra: un suceso no sostiene un veredicto.

#### Defectos encontrados midiendo

- **OBS conserva diez logs y la tanda fueron catorce lanzamientos.** Los logs de las cuatro primeras
  tomas se perdieron mientras corrían las demás, y hubo que repetirlas. El log es parte de la toma:
  sin él no se pueden comprobar tres de las cinco reglas de validez. El conductor copia ahora cada log
  fuera de la rotación al terminar su toma.
- **Un apagado incompleto de OBS deja el wav sin cerrar.** El cierre de `round6.cpp:440` no corre, y
  la cabecera se queda como la dejó el remiendo periódico de `:103`, que va cada 256 bloques: hasta
  5,5 s de audio escrito pero no declarado, 0,6 s en las dos tomas donde ocurrió. Todo lector que
  honre la cabecera se come el final en silencio. `run_take` solo comprobaba que el archivo pasara de
  44 bytes. Correlación verificada: la única toma con el wav abierto es la única cuyo log no llega a
  `Number of memory leaks`.
- **No era del miembro ajeno.** La primera vez apareció en la toma de E6, que es la única con un hilo
  extra que unir al cerrar; repetida, salió limpia, y el fallo se mudó a una toma de otra frontera con
  el mismo déficit exacto de 57.344 bytes.

#### Un error de lectura, corregido midiendo

`member_drift` devuelve fase más vueltas, así que un 120 con periodo 120 **es cero**. Leído en crudo,
sus salidas parecían desplazamientos constantes en todas las tomas y la di por muda para este defecto.
Reducida módulo el periodo del tono, concuerda exactamente con `compare_mix` en las cuatro tomas
analizadas: donde da ceros, la mezcla es exacta; donde da 16 y 32, discrepa el 97-99 % de las muestras.
El patrón de `e23-F1-2` —39 discrepancias y una coincidencia cada 40 muestras— es exactamente lo que
produce un seno de periodo 80 desplazado 16.

#### Lo que la séptima tanda deja decidido

- **C1 se diseña sobre F2.** Gana en todos los criterios que discriminan —E2, E1 y E4— y empata en el
  único que no —E3—. E6, la condición que existía para poder refutarlo, la pasa con 21,3 ms de
  transitorio de arranque y exactitud absoluta después.
- **Con tirón no hace falta un hilo por cue**, que era lo que la pregunta 1 de la ronda 5 fue a
  proteger.
- **El TODO del anillo de s107 queda cerrado con número**: 1024 muestras por miembro que se va, más
  otras 1024 si el que se va es el reloj. Ese código no sobrevive a F2, que no tiene anillo.

### Octava toma, s119: C1 dentro del producto, por primera vez

Primera vez que algo de C1 corre dentro de OBS. Todo lo anterior estaba verde en la suite offline y
**nunca se había ejecutado**. Esta toma **no es la tanda de cuatro** que pide la tarea 19 del plan:
es una sola toma con el grifo abierto, sin el material sintético del banco y sin sus analizadores.
Lo que sigue distingue lo medido de lo que sigue sin medir.

**Cómo**: dll desplegado el 2026-08-19 14:17 (con el arreglo del anillo, más abajo), UI desplegada
el mismo día 14:02, OBS lanzado con `SPECTRA_C1=1` y `SPECTRA_DERIVE`, cue de audio sobre
`lullaby.mp3` con `media_in_ms=1000`, `loop_start_ms=1000`, `loop_end_ms=3000`, `loop=true`,
conducida por el bridge (`add_cue` + `edit_cues` + `go`), 16 s de reproducción, OBS cerrado limpio.

**Medido, y en verde:**

- **Periodo de bucle 2000,0 ms, sin deriva en 8 vueltas.** `loops_done` sube exactamente una vez
  cada dos segundos: 1,2,3,4,5,6,7,8 a los 2,4,6,8,10,12,14,16 s. Criterio 2 del plan.
- **`Restarting source audio`: 0** en toda la sesión. Criterio 4, y el defecto de cabecera del
  camino viejo, que metía uno por vuelta.
- **El plugin carga y el reloj arranca** con el grifo abierto.

**Medido, y falla:**

- **`adding 21 milliseconds of audio buffering` (source: Spectra Bus: Main)**, una vez, al principio,
  sin crecer después. El criterio 5 pide 0. Son ~21 ms, que es un bloque: apunta al primer bloque
  emitido contra lo que OBS espera del ancla, no a una acumulación.
- **Un bloque seco cada ~16 s.** El log da `audio ran dry for 1 blocks` en los bloques 752, 1504,
  2256, 3008 y 3760: espaciados 752 bloques exactos, que son 16,04 s. Cada tramo aparece **dos veces
  en el log, y eso es por diseño**: el colector lo anuncia al abrirse y otra vez al cerrarse con su
  longitud final.

**Sin medir**, y por qué: marcas de entrada y salida, transitorios de costura, exactitud contra la
concatenación esperada y N cues sobre un bus (criterios 1, 3, 6 y 7) necesitan el material sintético
de `tools/audio_bench/make_material.py` y sus analizadores, que leen marcas por tono. La toma se hizo
con un mp3 real, sobre el que esos analizadores no aplican.

**Un análisis propio que hice y descarto**: comparar vueltas consecutivas del wav del grifo muestra
a muestra. El grifo graba el bus entero desde que existe, así que el "primer sample no nulo" cae en
ruido de fondo y las ventanas quedan mal alineadas; los números que salen no miden lo que dicen. Se
deja escrito para que nadie los reconstruya creyendo que valían.

**Tres trampas del montaje de una toma, para no volver a tropezar:**

- **El bus no existe hasta que hay una cue.** Recién arrancado, `bus_levels` viene vacío aunque el
  show declare `main`. Y como el `DerivationTap` se crea dentro de `create_bus`, **el wav del grifo
  no aparece hasta entonces**, igual que el reloj no arranca hasta entonces. Un `%TEMP%` sin fichero
  del grifo no significa que `SPECTRA_DERIVE` no haya llegado.
- **El wav del grifo graba el bus entero desde que se crea**, no la cue: dura toda la sesión y el
  audio de la toma está dentro, rodeado de silencio que no es exactamente cero.
- **`Start-Process` sí transmite las variables de entorno** (comprobado aparte con `cmd /c set`).
  La prueba de que llegaron a OBS es que el fichero del grifo se cree, porque eso solo pasa leyendo
  `SPECTRA_DERIVE`.

**Un defecto encontrado ejecutando, y arreglado**: un lector **no residente** que da la vuelta movía
la cabeza hacia atrás sin invalidar el anillo. El anillo seguía apuntando por delante, `ring_read`
devolvía 0 y `refill()` solo avanza, así que el lector quedaba **mudo desde la primera vuelta**. La
primera toma lo mostró como 16 s de audio y luego silencio. Arreglado: la vuelta suelta la ventana
que no puede servir, y el pool de prefetch pasa a recebar a un lector sin cebar, que es lo más
urgente que puede haber porque está sonando silencio. Con test de regresión offline.

**Dos errores míos de conducción, no del código**, que costaron dos tomas: la clave `loop` manda
sobre `play_count` (con `loop:false`, un `play_count:0` no hace bucle), y las claves de región son
`loop_start_ms`, `loop_end_ms` y `media_in_ms`, no `loop_start`, `loop_end` ni `media_in`. Con los
nombres cortos los valores se guardan en el show y **el parser los ignora en silencio**.

**Queda en la máquina**: OBS cerrado limpio; dll desplegado con dos `.bak` al lado
(`.2026-08-19-s119.bak` y `.2026-08-19-s119-b.bak`); `waveform.js` y `waveform_data.js` desplegados
con su `.bak`; dos wav del grifo en `%TEMP%` (`c1-smoke-*`, `c1-b-*`); cues de prueba en el show
autoguardado.

### Novena tanda, s120: los siete criterios de C1, en verde

La tarea 19 del plan. Cuatro tomas alternando el grifo `SPECTRA_C1`, una de tres cues sobre un bus,
una de región larga y un control sin grifo. OBS 32.2.1 relanzado limpio en cada toma, material
`material-48000.wav`, región 1000-3000 ms, 20 vueltas. Analizadores por
`tools/audio_bench/read_criteria`.

La tanda se tomó cuatro veces: cada pasada destapó un defecto que invalidaba la lectura de algún
criterio. Los números de abajo son los de la última, con el dll de las 03:03.

| Criterio | Camino viejo | C1 |
|---|---|---|
| 1 · marcas de entrada / salida íntegras | 8/20 · 1/20 | **20/20 · 20/20** |
| 2 · periodo de bucle | 1962-1963 ms | **2000,0 ms** (18 de 19 intervalos) |
| 3 · transitorios de costura | pico 124 | **523**, la referencia exacta |
| 4 · `Restarting source audio` | 31 | **0** |
| 5 · `adding N milliseconds` | 1, de 960 ms | 1, **anterior al disparo** |
| 6 · exactitud contra la concatenación | falla en la 1ª costura | **exacta**, offsets 0 en 20 vueltas |
| 7 · 3 cues mezcladas en un bus | — | **exacta**, 0 de 1.920.000 muestras |
| holgura mínima del prefetch | — | 978,7 ms; con región de 3000 ms, 1485,3 ms |
| nivel de bus | — | pico 0,6104; **0 muestras al tope** |

Las dos tomas de cada camino salen idénticas hasta el último dígito, igual que en la sexta tanda. El
camino viejo reproduce s114 con más vueltas —colas cortadas 38 ms, periodo 1963— lo que valida el
instrumento contra una respuesta ya conocida antes de creerle nada sobre C1.

#### El criterio 3 no se puede leer contra cero

Una concatenación **correcta por construcción** da pico 523 sobre un fondo p99 de 118: la costura une
el final de la marca de cola con el principio de la de cabecera, las dos en cruces por cero pero con
pendientes distintas, y una segunda diferencia ahí no es nula. El plan pide "0 transitorios" y eso es
inalcanzable con este instrumento. La lectura queda **contra esa referencia**, que es el mismo
movimiento que hizo la cuarta ronda al pasar de "en cualquier sitio" a "en las costuras".

#### Cuatro defectos del producto, encontrados midiendo

- **Mono a −3 dB.** La derivación de un archivo mono salía un 0,7071 constante del archivo. Es el
  remezclado mono→estéreo por defecto de FFmpeg, y `build_resampler` no fijaba matriz. Reproducido
  **fuera de nuestro código**: `ffmpeg -ac 2` sobre el mismo material da 887 donde el original tiene
  1255, las mismas cifras muestra a muestra. El camino viejo entrega a 0 dB, así que esto bajaba 3 dB
  toda cue mono de un show movido a C1. Un test de s119 ya fijaba el valor como "medido, no elegido";
  lo que no se vio entonces es lo que costaba.
- **La primera vuelta de toda cue en bucle se secaba.** La residencia se decide al cebar, y se ceba con
  la cabeza en el punto de entrada, **antes** de la región cuando hay entradilla: una región que
  cabría en el anillo se ceba como streaming y su primera vuelta encuentra una ventana que solo se
  movió hacia delante. Medido: la cue arranca en el bloque 195, el primer seco cae en el 335 —2,99 s
  después, que es la primera costura— y el segundo en el 2117, el final de las 20 vueltas. Ninguno en
  medio.
- **Una región mayor que el anillo no es residente nunca**, y se secaba **en cada vuelta**: uno cada
  141 bloques = 3,008 s con una región de 3000 ms contra el anillo fijo de 2 s.
- **Un lector residente no volvía nunca al prefetch.** `resident_` se fija al cebar y no se suelta, así
  que el pool no vuelve a rellenarlo; al agotarse las vueltas el lector sale de la región hacia
  material que su ventana nunca tuvo. Un bloque seco **por cue**: tres con tres cues, bloques
  1197/1641/2085, deterministas. El cebado lo mitigaba cargando más allá del final de la región "hasta
  donde llegue el anillo", y **dimensionar el anillo a la región dejó de dejar sitio**, con lo que el
  defecto pasó de latente a visible.

Los cuatro con test de regresión offline. Los dos del lector se verificaron **fallando sin el
arreglo**: sin él `ring_first_` valía 350 con la región empezando en 200, o sea que la ventana había
soltado el arranque de la región.

#### El control que refutó la hipótesis

Los tres bloques secos de la toma de mezcla apuntaban al propio grifo: `DerivationTap::write` hace
`fseek`, reescribe la cabecera del wav y hace `fflush` **en cada bloque y por cada bus** —tres buses en
este show— todo en el hilo del reloj. La misma toma **sin grifo** dio los mismos tres bloques y en los
mismos sitios (1197/1640/2084 contra 1197/1641/2085). El instrumento no era la causa; el defecto era el
del lector residente.

#### Dos clases de criterio, y solo una depende de la máquina

Los criterios 1, 2, 3, 6 y 7 se miden en la derivación, tomada **antes** del mezclador, del dispositivo
y del codificador. Preguntan qué muestras entregó el lector, y eso es aritmética: si el bucle concatena
bien aquí, concatena bien en cualquier máquina. Una máquina más lenta no cambia qué muestras se
entregan, cambia si llegan a tiempo. Para estos cinco el umbral es **cero en todas partes**.

Los criterios 4 y 5 y los bloques secos preguntan por cumplir un plazo, y ahí los números son de esta
máquina bajo esta carga. Por eso la tanda mide **la holgura y no solo el resultado**: el mínimo que el
lector tuvo por delante mientras dependía del disco. "No se secó" no transfiere; "no bajó de 978,7 ms"
sí. La máquina es un i5-6500 de 4 hilos, más cerca del caso peor que del mejor.

#### Cuatro defectos del instrumento

- La derivación del producto **no empieza donde empieza la cue**: el grifo se crea con el bus y graba
  toda la sesión. Los analizadores exactos indexan desde la muestra 0, así que medían la ventana
  equivocada. Sale `derivation_origin`: origen por la marca de cabecera, ajustado, y con el ajuste
  publicado junto al resultado.
- **La holgura estaba contaminada por el final del archivo.** Daba 5,3 ms, y el momento que nombraba era
  la salida del bucle en la última vuelta, donde queda poco por delante porque no hay más material. Se
  excluye el último anillo.
- **El margen del recorte inventa una costura**: la transición del último bucle al silencio cae donde el
  analizador espera la entrada del turno siguiente. Pico 1049 contra 523 sobre una toma correcta por
  construcción. Las marcas necesitan el margen y las costuras no, así que van sobre recortes distintos.
- **El arranque por banda de tono no sirve para separar miembros**: una ventana a caballo del arranque
  lleva solo un fragmento del tono, y un fragmento es espectralmente plano — la ventana del arranque del
  primer miembro satisfacía también la banda del segundo, y los dos salían arrancando a la vez fuese
  cual fuese la verdad. Los desplazamientos se buscan en la rejilla de bloques y se validan con la
  comparación exacta, que un ajuste equivocado no sobrevive.

#### Abierto

Lo de abajo se escribió al cerrar la novena tanda. Queda como estaba, con lo que s121 encontró
marcado en cada punto: la primera lectura era del instrumento y no del producto.

- **Los hijos de un grupo timeline no arrancan en el mismo bloque**: 3072 muestras, 64 ms, y los
  miembros 1 y 2 antes que el 0. Consistente en las dos tomas de mezcla, con ajuste exacto sobre los
  primeros 200 ms. Mecanismo sin establecer.
  **s121: el número y el sentido eran un artefacto del analizador.** La verdad sobre estas mismas
  dos tomas es 0, +2048 y +3072, en el orden en que el motor los lanza. El defecto del producto es
  real y está arreglado; el "1 y 2 antes que el 0" no existió.
- **El evento de búfer que queda es anterior al disparo**, y aparece en unas tomas y no en otras. El
  criterio 5 se cumple después de disparar, no en términos absolutos.
- **Regiones de más de 30 s siguen en streaming** y su vuelta cuesta un bloque. Es el límite declarado
  del tope de anillo, no un defecto.
  **s121: arreglado.** El lector guarda aparte la cabecera de la región y la vuelta se sirve de RAM.
- El `adding 21 milliseconds` de s119 **no se reprodujo** con material wav. Sigue abierto, acotado a mp3
  o a la ruta de streaming.
  **s121: reproducido con mp3 y explicado.** No es de la reproducción ni del mp3: son los buses al
  arrancar, antes de disparar ninguna cue.
- `close_obs` agotó sus tres intentos una vez y dejó OBS vivo, lo que hizo abortar la toma siguiente.
  **s121: arreglado**, y el arreglo salvó una toma el mismo día.

#### Límites de esta tanda

- Una máquina, una versión de OBS, un material, una tasa.
- Las cuatro tomas individuales usan una región de **2000 ms clavados**, y el anillo por defecto son 2 s
  con comparación `<=`: caen del lado residente por un margen de cero. La toma de región larga (3000 ms)
  cubre el otro lado.
- El bucle es finito, 20 vueltas, en los dos caminos, que es lo que hace comparables sus últimas
  vueltas.
- Las browser sources del usuario estaban cargadas en todas las tomas por igual.

**Queda en la máquina**: OBS cerrado; dll desplegado a las 03:03 con cuatro `.bak` al lado
(`.2026-08-20-s120{,-b,-c,-d}.bak`); derivaciones y recortes de las tomas en `%TEMP%`
(`derive-{f,g,h}-*`); autosaves de `01-tour` apartados por el arnés.

### Décima tanda, s121: lo que quedó abierto de la novena, medido y cerrado

Tres tomas, todas con C1 y el dll de las 06:46. Dos de ellas responden preguntas que la novena
dejó abiertas; la tercera comprueba un arreglo del producto.

| Pregunta | Antes (s119/s120) | Ahora |
|---|---|---|
| tres hijos de un grupo timeline, arranque | 0, +2048, +3072 muestras | **0, 0, 0**, ajuste exacto |
| región de 35 s, 3 vueltas: bloques secos | uno por vuelta | **0** |
| región de 35 s: holgura en el peor momento | 13,3 ms (lectura contaminada) | **484,0 ms** |
| `adding N milliseconds` con mp3 | visto en s119, sin explicar | **3 eventos, los tres antes del disparo** |

#### El desfase de los hijos era del instrumento, y el defecto del producto era otro

`locate_mix` buscaba los desplazamientos de los miembros en la rejilla de bloques y validaba con
comparación exacta. El material de cada miembro es un **tono puro constante** de 30 s
(`make_material.make_member`), así que su aportación se repite cada periodo —120, 80 y 48 muestras
para el trío de 400, 600 y 1000 Hz— y cualquier combinación desplazada en periodos enteros encaja
igual de exacta. Un ajuste exacto no era, por tanto, una medida.

Comprobado contra una respuesta conocida: sobre una toma sintética construida con arranques
[0, 2048, 3072], el método de rejilla contestó **[0, -3072, -3072] con `probe_mismatch` 0**, que son
los mismos números que dio sobre la toma del producto en s120.

La verdad sobre las dos tomas de s120, leída pelando un miembro cada vez: el miembro 0 arranca en la
muestra 215040 y 225280 —fronteras de bloque exactas—, el 1 a +2048 y el 2 a +3072. El orden es el
orden en que el motor los lanza.

El analizador pasa a colocar un miembro cada vez y a restarlo de lo que queda. La posición no se
busca: se **lee** donde el residuo abandona su suelo, porque el material de cada miembro empieza en
un cero exacto y el pelado mantiene el residuo en su suelo hasta que entra el siguiente. Eso es lo
que rompe el alias, y no hay ventana de búsqueda que pueda caminar a otro periodo.

#### El defecto del producto: nada alineaba el arranque de N cues

Una voz se hacía audible en `clock_.add_voice`, al final de su propia preparación —abrir el archivo
y cebar hasta 2 s de audio—, y los hijos de un grupo timeline se lanzan en serie dentro de una sola
pasada del motor. Cada uno sonaba cuando terminaba lo suyo.

Ahora una voz se registra **en espera** y se publica en lote: el bucle del motor llama a
`release_pending()` al final de cada pasada, después de sus comandos y de su tick. La garantía es
más general que el grupo: **todo lo que arranca en la misma pasada suena en el mismo bloque**, lo
que cubre también varias cues disparadas por un mismo GO. Medido en el producto: `starts=[0, 0, 0]`.

#### La vuelta de una región larga ya no cuesta un bloque

El lector guarda aparte la cabecera de la región —un cuarto del anillo, medio segundo con el anillo
por defecto de 2 s— cuando la región no cabe entera. La vuelta se sirve de esa copia mientras la
ventana busca hacia atrás, en el hilo de prefetch. Región de 35 s, tres vueltas: cero bloques secos,
cero eventos de búfer, cero reinicios.

La primera toma de esta región dio **13,3 ms** de holgura y el momento que nombraba era el último
bloque antes de la costura. Es el mismo artefacto que el final del archivo, que ya estaba excluido:
acercándose al final de la región la ventana tiene menos por delante porque la región acaba ahí, no
porque nada llegara tarde, y lo que viene después está en RAM. La holgura de un bucle en streaming
pasa a contar el resto de la región **más la cabecera guardada**. La misma toma, con la medida
arreglada: **484,0 ms**, que es la cabecera menos lo que se consume entre la vuelta y el primer
rellenado.

#### El `adding 21 milliseconds` no es de la reproducción

Reproducido con `material-44100.mp3`, que es donde s119 lo vio. Los tres eventos de la toma caen
**antes de disparar la cue**, mientras OBS carga la escena:

- `21 ms (source: Audio del escritorio)` — una fuente del usuario, no nuestra
- `21 ms (source: Spectra Bus: Monitor)`
- `128 ms (source: Spectra Bus: FX)`

Después del disparo, ninguno. La hipótesis de s120 —mp3 o la ruta de streaming— queda refutada: el
mp3 da los mismos eventos, en la misma fase, que el wav.

Lo que sí dice la toma es que **nuestros buses hacen que OBS crezca su búfer global unos 150 ms al
arrancar**, y ese búfer es monótono para toda la sesión. Adelantar la marca de tiempo del reloj un
bloque lo quitaría si la causa es que OBS quiere una delantera, pero eso desplaza el audio contra el
vídeo y no se toca sin medir el sincronismo. Queda como pregunta con número, no como defecto sin
explicar.

#### Cuatro arreglos del banco

- El remiendo de cabecera del wav pasa a hacerse **en cada bloque** (`round6.cpp`), como el grifo del
  producto. Cada 256 dejaba hasta 5,5 s escritos y sin declarar si OBS no completaba su apagado.
- `run_take.ps1` y `take_loop_region.py` comprueban que la derivación **cubre la toma**, no solo que
  pasa de 44 bytes.
- `close_obs` escala sus esperas a 45, 60 y 90 s y **la toma que deja OBS vivo es la que lo dice**,
  saliendo con 2. En s120 lo decía la toma siguiente, al negarse a arrancar. El mismo día en que se
  arregló, el tercer intento salvó una toma.
- `--material` se hace absoluta. Una toma corrió con la cue rota y el bus a cero porque OBS resuelve
  una ruta relativa contra su propio directorio, y la comprobación de existencia del arnés había
  pasado contra otro directorio.

#### Límites de esta tanda

- Una máquina, una versión de OBS, una tasa de mezcla.
- La región larga se midió con **tres vueltas**, no con veinte.
- El material de la región larga es un tono constante sin marcas, así que la toma se lee del log:
  no dice nada sobre exactitud ni sobre costuras, solo sobre bloques secos y holgura.
- La toma de mezcla es de **cinco vueltas**, que es lo que hace falta para leer los arranques.

### Undécima tanda, s123: la suite de audio, cinco tandas y sus diecinueve criterios en verde

OBS 32.2.2, dll del 2026-08-21 01:13, `DESKTOP-O01O7CH`. Cinco tandas de la suite entera: dos de
ensayo, una con los umbrales puestos, una cuarta con el escenario de streaming dentro y una quinta
de confirmación, **los diecinueve criterios en verde y código de salida 0**. Duraciones: 228,5 s,
210,2 s, 229,2 s, 313,7 s y **298,4 s** con el escenario largo dentro, contra los dos o tres minutos
que el spec estimó.

| Escenario | Criterio | Medido | Umbral |
|---|---|---|---|
| buffer | C5 búfer añadido | 0 ms y 64 ms | 250 ms |
| loop | C1 marcas cortas | 0 | 0, exacto |
| loop | C2 desviación del periodo | 1,0 ms | 1,0 ms |
| loop | C3 pico de costura | 523 | 700 |
| loop | C6 no exacto | 0 | 0, exacto |
| loop | tramos secos | 0 | 0, exacto |
| loop | holgura de prefetch | 973,3 y 994,7 ms | 400 ms |
| mix | C7 muestras discrepantes | 0 de 480.000 | 0, exacto |
| mix | desfase de arranque | 0 muestras | 0, exacto |
| envelopes | error de envolvente | 0,0049 | 0,05 |
| envelopes | error de posición del seek | 1,0 ms | 5,0 ms |
| routing | error de nivel, send a main | 0,0087 y 0,0245 | 0,05 |
| routing | error de nivel, send a FX | 0,0043 y 0,0143 | 0,05 |
| video | pan aplicado | 0,00058 y 0,0000201 | 0,05 |
| load | bloques secos | 0 | 0, exacto |
| load | reinicios | 0 | 0, exacto |
| streaming | tramos secos, región de 35 s | 0 | 0, exacto |
| streaming | holgura de prefetch | 492,0 ms | 200 ms |
| load | pico de bus | 0,1193 | 1,0 |

#### El pan de vídeo, cerrado con número

El defecto que abrió esta sesión —el pan de una cue de vídeo no sonaba en la cadena nueva— se lee
como la distancia entre el nivel que conserva la pasada panoramizada en contra y el que el pan pide.
Un pan que no llega a nada da 0,8; medido, **0,00058 y 0,0000201**. La lectura no necesita
instrumento estéreo: la misma cue suena dos veces dentro del tramo, panoramizada a un lado y al
otro, y el tap escribe el canal 0.

El pan es de 0,8 y no de 1,0 a propósito: un pan duro vacía el canal, y un tramo vacío no es una
segunda pasada — no se distingue de una cue que no sonó.

#### La región que no cabe en el lector, medida sin la toma vieja

`take_loop_region.py` daba una cosa que ningún escenario daba: una región de 35 s, mayor que los ~30
que un lector sostiene, donde cada vuelta es una carrera real contra el disco. Antes de s121 secaba
un bloque por vuelta. El escenario `streaming` la mide sobre un tono de 90 s: **0 tramos secos** y
**492,0 ms** de holgura en el peor momento, contra los 484,0 de s121. Con eso la toma sale del árbol,
archivada en `.archive/take_loop_region-2026-08-21.py`.

#### Cuatro defectos del instrumento, los cuatro encontrados usándolo

- **La mezcla comparaba también la cola posterior al fin de las cues**: 159.958 muestras
  discrepantes sobre la misma toma que, recortada a las cinco vueltas pedidas, da **0 de 480.000**.
  `read_criteria` sí recortaba; el escenario no lo copió.
- **Dos buses cuyos nombres solo difieren en mayúsculas comparten archivo en Windows.** El escenario
  pidió un bus `fx` cuando el show ya traía `FX`, se creó un duplicado, y los dos taps abrieron la
  misma ruta con `"wb"`: el bus sin cues escribió silencio encima del que sonaba, y el criterio leyó
  un pico de cero. El corredor compara nombres sin distinguir caso y, si dos buses caen en una ruta,
  da sus criterios por no medidos en vez de leer un archivo pisado. El nombrado del tap no lo evita.
- **La ventana del escenario se cerraba antes de que la cue terminara de hablar.** La holgura de
  prefetch se escribe al parar la cue, no antes, y el corredor sellaba el fin de la ventana en
  cuanto `panic` devolvía. La línea de la pasada de streaming cayó 400 ms fuera: el criterio salió
  "no medido" con el número en el log. Ahora la ventana se cierra después del desmontaje y de un
  asiento.
- **Un umbral por debajo de la resolución del instrumento.** El plan pedía el periodo con medio
  milisegundo de tolerancia; `derived_marks` avanza de 48 en 48 muestras y una concatenación exacta
  por construcción ya lee 2001,0 en su primer periodo. Un tope de 0,5 ms habría fallado contra el
  instrumento, no contra el producto.

Y un cuarto del plan, corregido antes de medir: C2 se juzgaba como "periodo por debajo de 2000,5
ms", que da por bueno el 1963 del camino viejo. Se juzga la distancia al periodo pedido, en los dos
sentidos.

#### Lo que esta suite no mide

- **El desfase entre el audio de una cue de vídeo y el de una de audio.** Colocar los dos en el
  tiempo exige tener los dos materiales como archivos que el analizador pueda restar, y lo que el
  clip lleva es AAC a 44100 que OBS remuestrea al entrar. Una extracción propia sería un segundo
  remuestreador, y su desacuerdo con el primero se leería como un desfase que el producto no tiene.
  Lo cerraría un clip cuyo audio sea el material marcado del banco, muxeado a la tasa de mezcla.
- **La holgura de prefetch bajo carga.** El plugin la reporta por cue y contesta n/a cuando el bucle
  se sirvió entero de RAM, que es el caso de las ocho cues de esa pasada: sus regiones son de uno a
  dos segundos y medio y un lector sostiene treinta. La holgura se mide en el escenario del bucle y
  en el de streaming, donde el lector sí va a disco.

#### Límites de esta tanda

- Una máquina, una versión de OBS, una tasa de mezcla.
- Las dos primeras tandas corrieron con la máquina reproduciendo vídeo. Los criterios de muestras no
  se ven afectados —la derivación se toma antes del mezclador y del dispositivo—; los de plazo sí, y
  la holgura de la tercera (973,3 ms) es de hecho la peor de las tres.
- Los umbrales salen de estas tomas con holgura explícita, no clavados a lo medido. El del búfer se
  fijó dos veces: 100 ms dejaba un margen de 36 sobre una cantidad que se movió entre 0 y 64 en una
  hora, y un umbral que parpadea entre tandas sobre el mismo código es un umbral que se ignora.

### Duodécima tanda, s124: la suite sobre su propio show

OBS 32.2.2, dll del 2026-08-21 01:13, `DESKTOP-O01O7CH`. Show generado por tanda en
`%TEMP%/audio-suite-<fecha>/suite.spectra`, con los tres buses y las 19 cues declaradas. Tres
tandas enteras y dos pasadas de un solo escenario.

**Primera tanda: los diecinueve criterios en verde, 299,1 s** contra los 298,4 de s123. Comparada
con el informe de s123 (`--compare`), catorce criterios dan el mismo margen **al bit** y cinco se
mueven poco y en las dos direcciones:

| Criterio | s123 | s124, primera tanda | Lectura |
|---|---|---|---|
| buffer C5 | 0 ms | 42 ms | 21 de `Spectra Bus: Monitor` + 21 de `Spectra Bus: Main`, leídos del log |
| envelopes, error de envolvente | 0,02833 | 0,02471 | mejor |
| routing, nivel a main | 0,02859 | 0,02448 | mejor |
| routing, nivel a fx | 0,00432 | 0,01431 | peor, a un tercio del tope |
| video, pan aplicado | 0,00083 | 0,00299 | peor; la segunda cue entra en frío, previsto en el spec |

**El bus de monitorización llegó a existir**, que es lo que este trabajo tenía que asegurar: el log
de OBS atribuye 21 ms de búfer a `Spectra Bus: Monitor` y otros 21 a `Spectra Bus: Main`, y las tres
fuentes `Spectra Bus: Main/FX/Monitor` aparecen en el volcado de escena de las dos sesiones. Sin
declararlo, C5 habría leído la mitad sin ponerse rojo.

**Segunda tanda: la sesión compartida se atascó** durante `envelopes`, justo tras su `pause_cue`. El
log del plugin acaba en `cue_paused` y el de OBS en una ráfaga de once eventos de búfer en el mismo
milisegundo hasta `Max audio buffering reached!` y 960 ms, sin cierre limpio. El corredor mató OBS y
los cinco escenarios siguientes salieron "no medido".

**Tercera tanda: 18 de 19, con `envelopes / error de posición del seek` en 84 ms contra un tope de
5.** El resto de números, idénticos al bit a los de la primera.

**Qué es ese 84 ms, medido sobre los artefactos que la tanda roja conservó** (`audio-suite-20260821-202534`):

- El seek **no cayó mal**: el audio posterior al resume encaja en el material a **985 ms**, con los
  900 pedidos más la marca de cabecera.
- Lo que falla es que tras el resume suenan **418 ms y el tramo se queda mudo 11,5 s**, mientras la
  cue sigue viva hasta que la para el `panic` 8,6 s después. En las dos pasadas del escenario en
  solitario, la misma cue emite `cue_finished` **4103 ms** tras el resume, que es exactamente
  5000 − 900.
- Es decir: un lector que entrega una ráfaga corta tras el seek y se seca. Encaja con el atasco de
  la segunda tanda, en el mismo punto del mismo escenario.

**Intermitente y dependiente del contexto de la tanda**: en solitario, `--only envelopes` da 1 ms
dos veces seguidas y el mismo error de envolvente al bit. En tanda entera dio 1 ms en la primera y
84 ms en la tercera.

**Hipótesis descartada con evidencia**: no es el búfer global. La sesión compartida de la tercera
tanda registró **cero** eventos de búfer y aun así falló el criterio.

**Un hueco del banco, encontrado de paso**: cuando el corredor tiene que matar OBS, el arranque
siguiente queda bloqueado por el diálogo de cierre sucio, y el corredor solo dice
`timed out waiting for the bridge; OBS may be showing a dialog`. Hubo que cerrarlo a mano.

### Decimotercera tanda (s128, 2026-08-22, DESKTOP-O01O7CH) — el audio contra la imagen

OBS 32.2.2, dll del 2026-08-22 12:07 (sin C++ tocado en toda la sesión). Instrumentos nuevos:
`tools/audio_bench/av_offset.py` (desfase entre dos cues, sobre la derivación) y
`tools/audio_bench/av_picture.py` + `tools/debug/probe_av_sync.py` (audio contra imagen, sobre una
grabación del programa).

**Desfase entre el audio de una cue de vídeo y el de una de audio: 0 muestras.** Hueco declarado
desde s123 y cerrado aquí. Las dos cues, hijas de un grupo timeline, arrancan en la **misma muestra
de salida**; los cuatro ataques de la tanda vuelven exactamente a 48000 muestras unos de otros, así
que la deriva sobre dos segundos es **0** y no 0 redondeado.

**El audio de una cue de vídeo vuelve a nivel unidad**: pico 20000, el mismo que el de la cue de
audio. Era un desconocido declarado en `scenarios/video_sync.py` — de él dependía que `locate_mix`
no sirviera para esta pregunta.

**Audio contra imagen: mediana +15,0 ms, con el audio detrás.** Nueve tomas comparables (una décima
descartada por la propia sonda: su sesión había buffereado, y el búfer global retrasa la mezcla
contra la imagen justo lo que retiene, que es el mismo eje):

| toma | 1 | 2 | 3 | 4 | 6 | 7 | 8 | 9 | 10 |
|---|---|---|---|---|---|---|---|---|---|
| ms | +10,2 | +55,1 | +20,0 | +6,0 | −8,2 | +9,8 | +15,0 | +15,6 | +42,7 |

Mediana **+15,0**, media +18,5, recorrido **de −8,2 a +55,1**. La dispersión *dentro* de cada toma
fue **27,3 ms en las diez**, que es el periodo de fotograma del lienzo a 30 fps: eso es la
cuantización del instrumento, no del producto, y es lo que los diez eventos existen para promediar.

**Lo que varía no es el instrumento: es el producto.** El recorrido entre tomas (63 ms) es casi el
doble del periodo de fotograma y triple del bloque del motor. Una hipótesis quedó **refutada** por
las tomas: que el desfase fuese medio bloque de anillo (10,7 ms), lo que habría dado un recorrido de
0 a 21,3.

**El búfer global, atribuido por fin a quien lo causa.** `C5` sumaba todas las líneas
`adding N milliseconds` del log sin mirar la fuente. Con la atribución puesta, sobre 17 arranques
del día:

- **nuestros buses: 2 eventos.** 85 ms (21 + 64) en `Spectra Bus: Monitor` durante la creación de
  los buses y antes de disparar ninguna cue, y 42 ms en otra toma. Las cantidades son número entero
  de bloques —21 = 1 tick, 64 = 3, 42 = 2— y el **primer** evento es exactamente **un** tick, que es
  la firma de entregar con ventaja cero;
- **ajenos: 1 evento**, 42 ms de `spectra-poc-loopback`, una captura WASAPI vieja de la colección de
  escenas que buffereaba al inicializar su dispositivo, antes de que el plugin creara un solo bus.
  Ese número se estaba leyendo como nuestro. **Retirada por el usuario antes de las diez tomas de la
  sonda**, que por tanto están limpias de ella: los 42 ms de la toma 5 son de nuestros buses.

**Decisión: la ventaja de un bloque en el ancla NO entra.** El coste, que era la única incógnita,
está medido: desplazaría todo el reparto 21,3 ms más tarde, dejando la mediana en +36 y la cola en
+76 ms, fuera de lo que recomienda la EBU R37 (+40/−60). El beneficio es un bloque de un evento que
ocurre en ~1 de cada 8 arranques y del que el resto se queda. La cifra de la que venía el frente
—«unos 150 ms»— era 85 en la única toma que lo reprodujo, y parte de lo que se le atribuía era de
otra fuente.

**Validación de los instrumentos, antes de creerles nada.** `av_offset` contra tomas sintéticas con
la respuesta puesta por construcción, incluida una de 1024 muestras exactas, y con el nivel del
miembro de vídeo a un quinto para comprobar que la lectura no depende de él. `av_picture` contra
clips con retardo metido: +21 ms leídos como 21,0 ± 3 y −40 como −40 ± 4; el material real se
autocomprueba en **+0,17 ms**.

**Un defecto del generador, encontrado por su propio test**: la primera versión del material de
ataques rampaba desde cero (seno), y un miembro a un quinto de nivel cruzaba el suelo **6 muestras
tarde**. O sea que el instrumento sí dependía del nivel, que es justo lo que se afirmaba que no.
Arreglado en el material —coseno, la ráfaga empieza a plena amplitud— y no en la afirmación.

### Decimocuarta tanda (s129, 2026-08-22, DESKTOP-O01O7CH) — de dónde viene el recorrido

OBS 32.2.2, dll del 2026-08-22 (tres despliegues, el último a las 17:08). 44 tomas de
`tools/debug/probe_av_sync.py`, que estrena cuatro modos: `--control` (el sonido lo pone una cue de
audio), `--twice` (dos grabaciones en un arranque), `--twofires` (dos disparos en una grabación) y
`--reference` (una fuente normal de OBS toca el mismo clip antes que la cue, en la misma grabación).
Instrumentos nuevos en el producto: la deuda del anillo ajeno y la ventaja del bus.

**El camino ajeno empalma silencio, y el decodificador de OBS no lo dispara.** El drenaje toma
`min(disponible, un bloque)` y rellena el resto con silencio, así que un periodo que llegó corto mete
ese silencio DENTRO del flujo y lo de detrás sale más tarde para siempre; el periodo que llega largo
no lo recupera, porque el drenaje está topado a un bloque. Reproducido offline con 20 entregas de
media exactamente 1024: **724 muestras en 3 huecos, 15,1 ms**. En el producto, **0 muestras
empalmadas** en todas las tomas donde se midió. Queda como test invertido (`[!shouldfail]`) en
`test_audio_clock.cpp`, y con él el otro medio mecanismo, que no deja huella de empalme: un miembro
que entrega cuatro bloques de golpe se queda **3072 muestras (64 ms) tarde** sin reportar un solo
hueco. El `held_max` real del `ffmpeg_source` es de 3072-4096 muestras en cada toma.

**Refutada la causa por el camino del audio, con control.** Cambiar quién pone el sonido —miembro que
libobs decodifica contra voz que lee la app, hermanos en un grupo timeline— deja el recorrido igual:
**35,7 ms en modo normal y 35,8 en control**, seis tomas cada uno.

**Los diez eventos de una toma se desplazan rígidamente.** Sobre 21 tomas, el desplazamiento por
evento contra la primera tiene `min == max` dentro de 0,1 ms. Lo que se mueve entre tomas no es la
rejilla de fotogramas de la imagen —eso saltaría un fotograma entero por evento y deformaría el
patrón— sino la colocación del audio, de forma continua.

**Descomposición de la varianza** (cinco arranques, dos grabaciones cada uno, dos disparos cada una):

| nivel | variación |
|---|---|
| entre disparos de una misma grabación | 14,7 ms, y es artefacto |
| entre grabaciones de un mismo arranque | 0 · 1,3 · 1,4 · 6,0 ms (25,3 en el arranque que buffeó) |
| entre arranques | +0,7 a +78,1 ms |

El 14,7 sale **idéntico en 7 de 10 grabaciones**: es la cuantización de partir veinte eventos en dos
mitades cuyas fases no están repartidas igual, no una deriva. El desfase es, por tanto,
prácticamente **una constante del arranque**.

**La referencia fuera del camino, que es lo que faltaba.** Con una fuente normal de OBS tocando el
mismo clip antes que la cue en la misma grabación, se cancela todo lo común —fichero, sesión,
encoders, arranque de las dos pistas, y hasta el camino de imagen, porque la imagen de una cue de
vídeo también es un `ffmpeg_source`—. En las tres tomas limpias de seis:

| | referencia de OBS | nuestra cue contra ella |
|---|---|---|
| | +35,2 | −22,1 |
| | +35,5 | +8,9 |
| | +31,5 | −11,9 |
| recorrido | **4 ms** | **31 ms** |

**El arnés es estable y el bamboleo es nuestro.** Y el nivel absoluto no lo es: una fuente que no toca
una línea de este código sale también con el audio **+33 ms detrás de su imagen**, así que los
números absolutos de la decimotercera tanda llevaban ese sesgo dentro. Contra la referencia, nuestra
cue va **por delante** de una fuente de OBS unos 10-20 ms.

**La ventaja del bus, medida por primera vez.** Cada bloque, el sello que le ponemos contra
`os_gettime_ns()` en el momento de entregarlo a libobs:

- **nunca es positiva**: entre −0,3 y −106,7 ms sobre 44 tomas. Sellamos siempre en el pasado;
- **puede desplomarse y no recuperarse**: dos tomas dieron mínima −103,3 / máxima −51,9 y mínima
  −75,0 / máxima −50,5. Que el **máximo** sea −52 significa que la rejilla se quedó medio bloque
  largo por detrás del reloj de pared y ya nunca volvió;
- **las sesiones que buffean son esas.** Las tres tomas con ventaja peor que −70 buffearon 64, 42 y
  106 ms. Es la condición de `obs-audio.c:673-675`.

Correlación entre ventaja mínima y desfase sobre 17 tomas limpias: **r = −0,861**, pero **r = −0,31**
al quitar los tres arranques de ventaja extrema. La relación la sostienen los extremos, no la nube.

**Defectos del arnés encontrados usándolo**: la sonda leía el log **antes** de cerrar OBS, y el bus
reporta al destruirse, así que la ventaja nunca habría aparecido; y la regla que descarta las tomas
que buffean afirma un signo que los datos no sostienen —42 ms de búfer dieron −28 y −35, y 21 ms
dieron +39,6—.

**Un error de método, mío**: edité la expresión regular de la sonda con una tanda corriendo, y las
tomas 5 a 10 de esa tanda quedaron **sin medir la deuda** por esperar un formato que el dll de
entonces no emitía.

### Decimoquinta tanda (s130, 2026-08-22, DESKTOP-O01O7CH) — el reloj no perdía tiempo, lo empezaba a deber

OBS 32.2.2, dos despliegues del dll (22:51 y 23:12). 20 arranques del escenario `buffer` de la suite,
más un test nuevo que mide la rejilla del reloj sin OBS (`host/tests/test_audio_clock_grid.cpp`).

**La ventaja no puede derivar: solo puede tener un origen desplazado.** El bucle de `AudioClock::start`
usa una rejilla absoluta (`next += period`), así que un despertar tarde se paga en la vuelta siguiente.
Escrito entero: `lead_k = (A − T0) − jitter_k − render_k`, sin ningún término que dependa de `k`.
`A` es el ancla y `T0` la referencia que toma el hilo. Descartada la otra fuente posible de deriva:
`os_gettime_ns()` es `QueryPerformanceCounter` (`libobs/util/platform-windows.c:391-396`) y el
`steady_clock` de MSVC también, así que las dos rejillas no derivan entre sí. Queda el truncamiento
entero del periodo (21333333 en vez de 21333333,33 ns): **+0,33 ns por bloque, +0,9 ms por hora, y de
signo positivo**.

**El hueco estaba entre el ancla y el hilo.** `set_anchor(os_gettime_ns())` lo llamaba el motor y
después venían `prefetch_.start()` y la creación del `std::thread`; `T0` se tomaba al otro lado de
todo eso. Medido offline con el ancla puesta 50 ms en el pasado: el mejor bloque de la tanda cae
**−50,40 ms** y la cola de la tanda **−50,51**, o sea íntegro y para siempre. Con el ancla tomada por
el propio hilo, el mismo caso da **−0,07 ms**.

**Y el hueco era grande e irregular**: crear el hilo costó entre **2 y 66 ms** en esta máquina, lo que
hizo inservible la primera versión del test (comparaba dos tandas y el ruido del arranque tapaba los
50 ms inyectados). Es el tamaño exacto del agujero que el producto dejaba abierto, y encaja con los
máximos de −51,9 y −50,5 de las dos tomas malas de la decimocuarta tanda.

**Diez arranques con el arreglo**, tres buses cada uno: ventaja **máxima entre −0,4 y −0,0 en los 30
buses**, mínima entre −29,4 y −94,1, y `C5 buffering (buses)` **0 en los diez**. En la decimocuarta
tanda, dos tomas tenían máxima −51,9 y −50,5.

**Diez arranques más, con el bloque del mínimo anotado.** El instrumento del bus guarda ahora en qué
bloque cayó la peor lectura:

| dónde cae el peor bloque | arranques | ejemplos |
|---|---|---|
| primeros ~25 bloques (el show abriéndose) | 4 | −120,7@23/463 · −34,1@3/450 · −24,8@10/455 · −6,3@13/457 |
| últimos ~30 bloques (OBS cerrándose) | 6 | −51,2@476/484 · −26,0@455/461 · −9,0@453/459 · −4,6@450/457 |
| entre el bloque 30 y el 427 (régimen) | **0** | — |

**Con eso, la ventaja de un bloque en el ancla se descarta por tercera vez y por el motivo bueno**: en
régimen no hay deuda que cubrir, la ventaja ya es ~0. s128 la descartó por coste; s129 porque 21,3 ms
no cubrían una deriva de 100; esa deriva no existía, y los picos de −120 que sí existen son de la
apertura y del cierre, donde no está sonando nada, y tampoco los cubriría.

#### Límites de esta tanda

- **Diez arranques no distinguen arreglado de afortunado por recuento.** El defecto salía 2 de 44
  (≈5%): no verlo en diez tiene un 60% de probabilidad aunque no se hubiera tocado nada. Lo que
  decide aquí es el mecanismo, medido offline; el recuento solo acompaña.
- **El peor lead de régimen no tiene número propio**, solo cota: en los 30 buses fue menor que el peor
  de borde de su arranque. Haría falta un mínimo que ignore los primeros y los últimos bloques.
- La suite lee el log **antes** de cerrar OBS y el bus reporta al destruirse, así que estas lecturas
  se sacaron del archivo de log después del cierre, no del informe de la suite. El defecto del arnés
  que anotó s129 sigue ahí.

## Mecanismos verificados en código propio

- Dock: `obs_frontend_add_dock_by_id("spectra_poc_dock", ...)` en `obs_module_post_load`
- CEF: header `browser-panel.hpp` vendoreado; `cef->init_browser()` + `wait_for_browser_init()` antes de `create_widget()`; URL `file:///` vía `QUrl::fromLocalFile`
- Audio: `obs_source_create("ffmpeg_source")` + `obs_source_set_hidden` + `obs_set_output_source(62, ...)`; retrigger con `obs_source_media_restart`
- Imagen: ídem con `image_source` en canal 61; toggle asignando/quitando el source del canal
- JS→C++: HTTP con header `Access-Control-Allow-Origin: *` (necesario: la página es origen `file://`)

## Notas de iteración

- Plugin instalado en `%ProgramData%\obs-studio\plugins\spectra-poc\` (bin\64bit + data) — OBS de Steam lo carga sin tocar su carpeta
- El dll queda bloqueado mientras OBS corre: cerrar OBS antes de recopiar
- Matar el proceso obs64 provoca el diálogo "unclean shutdown" al arrancar (elegir "Iniciar normalmente"; Safe Mode desactiva plugins de terceros): cerrar OBS por vía normal
- Aviso benigno en log: "Failed to load 'en-US' text" (locale vacío)

## Pendiente (no probado)

- Drag & drop de archivos del explorador al panel CEF (mitigado: el diálogo nativo cubre la carga de archivos)
