---
created: 2026-08-16
origen: sesión 110
relacionado: superpowers/specs/2026-08-15-spectra-own-audio-decoder-poc-design.md, archive/poc-resultados.md
---

# Prior art: audio propio dentro de OBS

Qué han hecho otros con el problema que la vía C ataca. Recogido antes de escribir el spec de C1.

## Método

- Búsqueda de código en GitHub de `obs_source_output_audio`: **848** resultados, dominados por forks
  de libobs. Acotada a `path:src` para quedarse con plugins de terceros: **89**
- Lectura del código de los cuatro plugins relevantes, y de los hilos y issues citados

## Dentro de OBS

### Nadie decodifica su propio audio de archivo para reproducir cues

Los dos plugins que hacen lo que Spectra hace conservan `ffmpeg_source` como decodificador.

| Plugin | Cómo reproduce |
|---|---|
| [`cg2121/obs-soundboard`](https://github.com/cg2121/obs-soundboard) (98 estrellas, autor contribuidor del core de OBS) | Crea un `ffmpeg_source` (`src/Soundboard.cpp:150`), lo pone en el **canal de salida 63** (`:156`) y retriggerea con `obs_source_media_restart` (`:325`). No decodifica nada propio |
| [`CodeYan01/media-playlist-source`](https://github.com/CodeYan01/media-playlist-source) | Crea un `ffmpeg_source` **privado** como decodificador (`src/media-playlist-source.c:768`) y reemite su audio con `obs_source_output_audio` (`:880`), drenando una cola de frames y timestamps capturados. Tiene además un `audio_render` que copia con `obs_source_get_audio_mix` y pasa el `source_ts` del hijo |

El canal 63 de `obs-soundboard` es la misma solución que la primera ronda del PoC (canal 62): la
arquitectura de partida de Spectra era el estándar del ecosistema, con sus límites.

**`media-playlist-source` reemite desde `mps_video_tick`**, o sea a cadencia de gráficos.

### Lo que sí es práctica establecida

| Plugin | Qué aporta |
|---|---|
| [`fzwoch/obs-gstreamer`](https://github.com/fzwoch/obs-gstreamer) | El timestamp de audio es el PTS del buffer de GStreamer, o `audio_count++ * GST_SECOND * (frames/rate)` si no se usan los PTS. Ancla más número de bloque: la pieza 3 del PoC |
| [`atkAudio/PluginForObsRelease`](https://github.com/atkAudio/PluginForObsRelease) | "Audio Source Mixer" mezcla fuentes de OBS en una fuente de audio nueva. Declara "sample rate converting and drift compensating internal buffering". DeviceIo por ASIO, CoreAudio y WASAPI |
| [`norihiro/obs-async-audio-filter`](https://github.com/norihiro/obs-async-audio-filter) | Existe porque las fuentes asíncronas derivan contra el reloj de OBS por "a few parts per million". Hace conversión asíncrona de tasa, y la compensación tarda varios minutos para no ser audible. Asume que el timestamp de la fuente sale de `os_gettime_ns` |

## Aguas arriba, en OBS

- [PR #3863](https://github.com/obsproject/obs-studio/pull/3863) (marcan), mergeado el 2021-02-02 por
  jp9000: aísla las fuentes retrasadas descartando su audio cuando el búfer global está al tope, para
  que el retraso no propague al mezclador entero. En la discusión **jp9000 lamenta el diseño de búfer
  dinámico y dice que una latencia fija habría sido preferible**. No hay discusión sobre
  `total_buffering_ticks` sin reinicio, que es el TODO abierto de s108
- [Issue #12028](https://github.com/obsproject/obs-studio/issues/12028) (2025-04-03): un mp3 en bucle
  mete ~medio segundo muerto donde el wav equivalente no. **Abierto, sin respuesta de mantenedores**
- [Issue #6715](https://github.com/obsproject/obs-studio/issues/6715): el media source no puede hacer
  bucle de `.aac`
- Hilos del foro sobre `Restarting source audio`: el bucle por sí solo no dispara el max buffering;
  **reiniciar la fuente sí**
  ([hilo](https://obsproject.com/forum/threads/rapidly-playing-a-sound-via-media-source-is-overloading-the-buffer.188778/))

## Fuera de OBS

- La [documentación de QLab para directo](https://qlab.app/docs/v4/tutorials/how-to-live-stream-with-qlab/)
  enruta su audio a OBS por **dispositivo virtual** (Soundflower), no por media source
- **Compresión**: el mp3 no tiene forma estándar de declarar retardo de codificador y relleno (en la
  práctica, la etiqueta LAME/Xing); el AAC necesita `iTunSMPB` o `edts`. FFmpeg lo transporta como
  `AV_PKT_DATA_SKIP_SAMPLES`. Retardos típicos: 1024 muestras (aac de ffmpeg), 2048 (fdk-aac), 2112
  (el clásico)
  ([Vimeo Engineering](https://medium.com/vimeo-engineering-blog/a-brief-history-of-gapless-audio-and-what-you-can-do-about-it-ea9e1c343215),
  [Apple TN2258](https://developer.apple.com/library/ios/technotes/tn2258/_index.html))
- La **vía B** —dos decodificadores alternándose en la costura, uno arrancando el punto de entrada
  antes de que el otro llegue al final— está documentada como técnica conocida en literatura de
  patentes
- Petición abierta en
  [ideas.obsproject.com](https://ideas.obsproject.com/posts/3026/cues-list-interface-qlab), "Cues List
  Interface - QLab" (octubre 2025), sin nada que la sirva
- **"OBS Cue Stack" no existe.** Aparece en un listicle SEO y no está ni en el directorio de plugins
  de OBS ni en GitHub

## Consecuencias para C1

Derivadas de lo anterior, no leídas.

| # | Consecuencia |
|---|---|
| 1 | El reloj del PoC es práctica establecida, no invención nuestra (obs-gstreamer) |
| 2 | No emitir desde el tick de gráficos, como hace `media-playlist-source` |
| 3 | C1 debe declarar política de metadatos gapless. A5 con desplazamiento 0 en las 20 vueltas es coherente con que FFmpeg ya aplica el recorte de forma constante |
| 4 | La deriva no es problema en C1 —nuestro reloj y el de OBS salen los dos del reloj del SO, medido en A1— y es requisito en C2 por el cristal del dispositivo. Dos plugins independientes la implementan |
| 5 | Esperar arreglo aguas arriba no es plan: el defecto del bucle está abierto y sin atender, y el búfer dinámico es deuda reconocida por su autor |
| 6 | El único hueco medible que queda del PoC al producto es el streaming desde disco; A4 está declarado suelo en el spec del PoC |
