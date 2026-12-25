---
archived: 2026-08-16 (sesión 112)
source: state.md, sección TODO, triaje de s112
---

# TODOs archivados en el triaje de la sesión 112

Texto literal, extraído por script y sin editar. Motivo de cada cierre: decisión del usuario en
s112 sobre la propuesta de triaje.

## Cerrado: clicks de monitoring (investigación concluida; el resto accionable es B2 de la ronda 5)

- [ ] **Clicks de monitoring: NO es un defecto de Spectra** (s104, investigado a fondo). Se deja
  anotado porque afecta al uso principal —directo, donde el monitoring es la salida— y porque el
  descarte costó una sesión entera. Una fuente de medios estándar de OBS clickea igual y `ffplay`
  por el mismo dispositivo va limpio: es el hilo de monitoring de OBS quedándose sin CPU en un
  i5-6500 de 4 hilos. **Mitigación medida**: prioridad de proceso `High` baja de 9 y 7 clicks por
  30 s a 1, 2 y 2 — ACTA [15], porque OBS ignora su propio `ProcessPriority`. Menos
  monitorizaciones simultáneas también baja. **Queda un residuo de 1-2 por cada 30 s**, que para un
  espectáculo no es cero; si hace falta garantía, la salida no debería depender del monitoring de
  OBS. Sin probar: Game Bar/Game DVR apagados, y hardware de audio dedicado.
  **Reforzado en s105 midiendo por fin el camino propio de Spectra** (cue → bus → monitor,
  `probe_cue_clicks.py`): 2, 3 y 2 por 30 s con prioridad **Normal**, contra 9 y 7 de la fuente
  estándar en esa misma prioridad. El residuo es del monitoring de OBS, no del plugin

## Cerrado: búfer global monótono (regla ya en el plan de la ronda 5 y en run_take.ps1; argumento registrado en el orden de s112)

- [ ] **El búfer de audio global de OBS es monótono, y eso invalida el log como criterio** (s108,
  leído en 31.1.1 y reverificado en 32.1.1). `total_buffering_ticks` **no se asigna a 0 en ningún
  punto de `libobs/`**: solo `buffering_wait_ticks` decrece (`obs-audio.c:623`). Dos consecuencias:
  **un solo pico de retraso de cualquier fuente deja su latencia puesta para el resto de la sesión**
  —medido en s108: 384 ms tras un pico a los 111 s, y siguen ahí al cerrar—; y con el tope
  alcanzado, `add_audio_buffering` retorna sin registrar nada (`:371`), así que **la ausencia de
  líneas en el log no prueba que nada vaya retrasado**.
  Afecta a cómo se monta cualquier medición de audio a partir de ahora: OBS relanzado limpio por
  toma, y comprobar que no hay líneas `adding N milliseconds` desde el arranque antes de empezar.
  No es API: `total_buffering_ticks` es interno de `obs_core_audio` y no se puede leer.
  Refuerza el argumento de C2 (salida propia al dispositivo), que hoy está fuera de alcance

## Cerrado: búsqueda por escritura del Dropdown (limitación aceptada al migrar en s81; se cierra por decisión)

- [ ] **El `Dropdown` no tiene búsqueda por escritura** (teclear "n" para saltar a la primera opción que
  empiece por n), única capacidad del `<select>` nativo que la migración de s81 no replica. Afecta sobre
  todo a las listas largas: cues (`cueOptions`) y objetos de OBS. Límite conocido y aceptado al migrar;
  retomar si estorba en uso real

## Condensado: el TODO del bucle (el detalle es historia medida; queda un TODO de 3 líneas en state.md)

- [ ] **Cada salto de bucle hace que libobs reinicie el audio de la fuente** (s105). El log de OBS
  guarda `Source <n> audio is lagging (over by N ms) at max audio buffering. Restarting source
  audio` sobre `spectra_audio` y sobre `Spectra Bus: Main`. **Sobrevive al arreglo del giro del
  motor** y a las duraciones ya correctas: 34 parejas en una sesión de 15 corridas más la del
  medidor de CPU, que **coincide en número con los saltos de bucle**, con N entre 345 y 440 ms
  (mediana 414). Lo provoca el `pause`/`seek`/`resume` de `seek_file`, no la falta de CPU: la cola
  larga que veía s104 (1432, 2329, 2425 ms) sí era la inanición y ha desaparecido. No afecta ya a la
  duración.
  **Medido en s107: SÍ suena.** Tono de 480 Hz (100 muestras por ciclo a 48 kHz) con región interior
  de 1000-3000 ms, grabando la mezcla: **13 transitorios en ~14 s**, contra 2-3 por 30 s de una cue
  sin bucle en s105. Son periódicos con la vuelta (periodo 1,963 s) y vienen de **tres en tres**: dos
  pegados en la costura (0 y +0,085 s) y uno a +0,89 s. Residuos de 1.900, 290 y hasta **5.757 sobre
  un suelo de 32**. Uno de ellos trae `signal 2477` con el tono a 8.000: **es una caída de nivel, no
  un click**, que es la firma del `Restarting source audio` y no la de un empalme de fase.
  **Los tres quedan atribuidos en s107**, cruzando el log de `SPECTRA_LOOP_DEBUG` con los tiempos de
  los transitorios (el disparo cae en 3,925 s de la grabación, y con ese origen las cinco vueltas
  cuadran al milisegundo):
  1. **el propio `seek_file`**, en el instante del comando;
  2. **el aterrizaje del seek, ~85 ms después** (`stale:begin` → `stale:end`), con el reloj del medio
     congelado en medio: ahí es donde el nivel se cae a `signal 90` sobre 8000;
  3. **el reinicio de libobs, ~910 ms después**, que no tiene evento nuestro y sí lo tiene el log de
     OBS: `adding 960 milliseconds of audio buffering (source: spectra_audio)` y luego
     `audio is lagging (over by 910.17 ms) ... Restarting source audio`, espaciados 1,962/1,964/1,961
     s, o sea el periodo del bucle. **910 ms es exactamente el desfase medido del tercer
     transitorio.** La primera vuelta ya lleva el búfer al tope de 960 ms de golpe.
  Cadena completa, nuestra en origen aunque el último eslabón lo ejecute libobs: `pause`/`seek`/
  `resume` → discontinuidad de marca de tiempo → libobs la lee como retraso y bufferea al máximo →
  reinicia el audio de la fuente.
  **Y sale un defecto estructural aparte, que no estaba en ningún TODO: el bucle no reproduce la
  región que se le pide.** Con `ls=1000 le=3000`, el log da `crossing pos=3048` (detecta el final 48
  ms tarde) y `stale:end pos=1170` (el seek aterriza 170 ms pasado el objetivo). Toca **1170→3048**,
  no 1000→3000. Los 1,963 s de periodo son 1878 ms de medio más los 85 de seek en vuelo. Para un
  bucle musical, 170 ms de error en el punto de entrada no es cosmético
  La instrumentación de s104 (`SPECTRA_LOOP_DEBUG=<ruta>`, `media_playback.h`) **se deja puesta**
  mientras esto siga abierto; está gateada, sin la variable no abre archivo. Retirarla al cerrar.
  **Los cuatro caminos de s107, resueltos o reordenados en s108 leyendo las fuentes de OBS**
  (31.1.1 en `poc/.deps`, reverificado contra 32.1.1 — ver A0):
  1. **Respondido, y no sirve.** La pausa **no** hace falta para que el seek se honre:
     `mp_media_thread` atiende la rama `if (seek)` (`media.c:797`) **antes** del `if (pause)`
     (`:807`). Lo único que compra la pausa es suprimir el detector de EOF durante la preparación
     de frames (`:266`, `actively_seeking = m->seek_next_ts && m->pause`). Y **quitarla no quita la
     discontinuidad, la mueve**: `mp_media_play_pause` pone `reset_ts = !pause`, y `reset_ts()`
     (`:725`) reancla `base_ts`/`play_sys_ts` al reloj de pared. Sin ese reanclaje las marcas de
     salida saltarían atrás la longitud de la región y lo absorbería `handle_ts_jump` →
     `reset_audio_data`, o sea un hueco en vez de un reinicio. **No hubo que compilar nada.**
  2. **Corregir solo los tiempos**: sigue vivo como vía A. Techo de decenas de ms y no determinista
  3. **No seekear, dos instancias**: sigue vivo como vía B. No compra precisión: el punto de entrada
     sale del mismo seek en ms
  4. **Disuelto.** La contradicción era aparente: el `buffering: disabled` del log es el modo
     unbuffered de la fuente asíncrona, y los 960 ms son el **búfer global del núcleo de audio**
     (`obs-audio.c` `add_audio_buffering`; tope por defecto 45 ticks x 1024 a 48 kHz, `obs.c`). No
     hay ajuste de fuente que tocar
  **Vía elegida: C, decodificar nosotros el audio**, por ser la única que responde a "lo más precisa
  posible" en vez de acercarse. El techo de las otras dos es de la API: la posición de la fuente de
  medios se pide y se lee **en milisegundos** (`obs-ffmpeg-source.c:737` y `:730`; 1 ms son 48
  muestras a 48 kHz), y además lo que se lee deriva de `next_pts`, o sea del frame decodificado por
  adelantado y no del que suena.
  **PoC de la vía C terminado y en verde (s109)**: spec
  `docs/superpowers/specs/2026-08-15-spectra-own-audio-decoder-poc-design.md`, plan
  `docs/superpowers/plans/2026-08-15-own-audio-decoder-poc.md`, resultados en
  `docs/archive/poc-resultados.md` (cuarta ronda). Los seis supuestos medidos: **A2 da 1 transitorio en
  44,69 s y está en t=0**, con 22 costuras limpias, contra 3 por vuelta del camino actual; **A3b da
  21 intervalos de 2000,0 ms sin deriva**, contra 1963 ms y 170 ms de error de entrada del camino
  actual; A3a exacto a nivel de muestra. **La cifra de A4 queda retirada**: sus 0,9 puntos sobre un
  `ffmpeg_source` no se reproducen, y s111 midió 8 puntos sobre reposo para una instancia, en cinco
  ventanas y con el mismo reposo (22,1%). **Lo que queda no es medir, es decidir cómo se lleva C1 al
  producto.**
  **Reproducir el caso**: `tools/debug/probe_loop_seam_audible.py 5` con OBS relanzado con la
  variable de entorno puesta; el log y los transitorios se cruzan alineando el disparo (en s107 cayó
  en 3,925 s de la grabación)
  **Prior art recogido en s110**: `docs/prior-art-audio-obs.md`. Lo que decide: nadie en OBS
  decodifica su propio audio de archivo (los dos plugins equivalentes envuelven `ffmpeg_source`), el
  reloj del PoC es práctica establecida, el defecto del bucle está abierto y sin atender aguas
  arriba, y la deriva de reloj es requisito de C2 y no de C1.
