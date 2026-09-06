# plugin spectra v0 — History archivado (sesiones 133-134, 2026-09-01)

Movido desde state.md el 2026-09-01 (mantenimiento animus, sesión 134) y el 2026-09-05 (sesión
135). Cada entrada copiada tal cual por concatenación y verificada con diff contra el original
antes de retirarla. En `state.md` queda solo la entrada de la sesión en curso.

### 2026-09-01 — Sesión 133: el frente que s132 hizo y no contó

Petición: leer state; al aparecer código sin commitear que state.md no mencionaba, revisar si la
sesión anterior se quedó a medias, probarlo y cerrarlo.

- **s132 siguió trabajando después de su propio cierre y no lo registró.** Su último commit es de
  las 18:47; los seis archivos modificados son de las 19:22 a las 19:32, y son el frente del
  multi-edit por intersección **entero**: `commonProperties` (`multi_edit.mjs`), la sección de tipo
  del inspector, `shared_param_keys` (`bridge_commands.cpp`), tests en los dos lados y la sonda.
  Los mtimes van test antes que implementación en ambos lados. Se cortó al terminar de editar la
  sonda, sin correrla y sin desplegar.
- **Todo lo que dejó escrito estaba bien.** UI 295/295 (`multi_edit` 17/17); host 656 casos y 3257
  assertions en verde; y la sonda offline `probe_multiedit.py` **PASS 27/27 a la primera**, con sus
  tres checks nuevos (13, 13b, 13c) acertando las listas exactas de campos que nadie había ejecutado.
- **Los 17 rojos de la primera pasada del host eran el arnés, no el código**: `ffmpeg_audio_source`
  (11), `peaks_service` (6) y `audio_clock` (1), todos con `open` devolviendo null porque faltaba el
  `bin` de obs-deps en el PATH (nota de s119 en `build-notes.md`). Con el PATH puesto, cero.
- **Smoke en vivo nuevo**, `tools/debug/smoke_multiedit_live.py`: 11 checks dentro de OBS contra el
  `CueTypeRegistry` real, que es lo que la sonda offline no alcanza (mide los descriptores del
  dev_server). PASS. Clave compartida aceptada y aplicada a los dos tipos, clave de un solo tipo
  rechazada sin tocar nada, `params` entero aún rechazado en mezcla, `params_unset` bajo la misma
  regla, y la selección homogénea intacta.
- **Las claves compartidas por audio y vídeo son siete, no ocho.** El TODO contaba `file` entre
  ellas; la regla la deja fuera **a propósito**, porque su `extra` difiere (`*.wav *.mp3 *.flac
  *.ogg *.m4a` contra `*.mp4 *.mkv *.mov *.webm`) y un solo selector ofrecería vídeo a una cue de
  audio. Medido sobre `/api/descriptors` en vivo, no leído de los `.cpp`. Vídeo e imagen comparten
  las siete de geometría (`x`, `y`, `scale`, `rotation`, `opacity`, `anchor`, `fill`).
- **Desplegado**: dll compilada hoy a las 20:54 y copiada con md5 idéntico, más `inspector.js` y
  `multi_edit.mjs`. `.bak` de los tres con sufijo `2026-09-01-s133`.
- **Queda en la máquina**: OBS cerrado, dll del 1-sep 20:54 desplegada. El `.autosave` que el smoke
  apartó está en `.archive/autosave-asides/`.
- **Observación, sin tocar**: `bin/64bit/` de la instalación acumula 31 `.bak` de dll y un
  `.pdb` de 163 MB. La nota de `build-notes.md` dice moverlos a `.archive/deploy-backups/`
  cuando estorben.
- **Sin hacer**: la batida de comentarios de `host`, único frente activo que queda. El usuario
  avisa al cerrar de que su recuento de s99 está caducado y de que la próxima sesión tiene que
  medir el alcance de nuevo antes de leer nada.

### 2026-09-01 — Sesión 134: el alcance real de la batida, y `host/include` leído

Petición: leer state; medir de nuevo el alcance de la batida de comentarios (el recuento de s99
estaba caducado) y empezar a leer.

- **El alcance se midió con un clasificador línea a línea** (bloques `/* */`, `//`, `#`,
  `<!-- -->`), no con grep. Cifras por directorio en el TODO. Aproximación conocida: no distingue
  un `//` dentro de una cadena.
- **`tools/debug` aparentaba 248 archivos y son 80.** Los otros 168 son perfiles de Chrome de las
  sondas CDP (extensiones de Google bajo `cdp_profile*/Default/`), ya en `.gitignore` y sin trackear.
  Contarlos habría metido 822 líneas de comentario ajeno en el presupuesto de la batida.
- **`core/tests` no se leyó nunca**: los "23 archivos" que s99 registró son exactamente `core/src`
  (9) + `core/include` (14). Quedan sus 40 archivos. De `core/src`+`core/include`, desde el commit
  del corte de s99 (`29b74c2`) solo han cambiado `engine_thread.h` y `engine_thread.cpp`.
- **Tanda 1 hecha: `host/include` entero**, 72 archivos y 985 líneas de comentario leídas. 12 cortes
  en 11 archivos. **Relleno: cero** — igual que en `core`. El daño de este código es otro:
- **Tres afirmaciones que hoy son falsas, las tres verificadas contra el código**, no supuestas:
  `audio_routing.h` decía que el mixer toma `bus_mx_` dentro del callback de audio, y
  `real_obs_backend.cpp:427` dice literalmente que el callback ya no toma el lock;
  `inbound_message.h` daba `value` como reservado "for future continuous actions" cuando
  `trigger_dispatch.cpp:55-56` ya lo usa para el flanco de subida del CC; `bridge_commands.h` decía
  "Guards land in Task 9" con el guard ya puesto en la propia función que encabeza
  (`bridge_commands.cpp:976`, `unsaved_changes`).
- **Ninguna de las tres deja huella léxica**: están bien escritas y solo aparecen yendo al sitio que
  el comentario nombra. Confirma la lección de s97 por otra vía.
- **`Task N` no es una referencia utilizable**: el número existe en diez planes distintos de
  `docs/superpowers/plans/`, así que solo no identifica ninguno. Se dejó el hecho y se quitó el
  número (2 sitios; queda uno igual en `host/tests/test_media_playback.cpp:352`). Lo mismo con
  `C1` en `cue_voice.h`, sin referente en el árbol.
- **Dos bloques colgaban del símbolo que no describen**: en `derivation_tap.h` el comentario de la
  clase estaba fundido con el de los helpers de nombre y todo pegado a la función; en
  `audio_reader.h`, dos comentarios sobre una sola declaración, cada uno del método equivocado.
- **Verde**: build de `host` exit 0 sin líneas `: error`, y la suite en **656 casos / 3257
  assertions**, con el único rojo el test invertido del empalme de silencio de s129. Igual que s133.
- **Sin hacer**: las tandas 2-5 de la batida (`host/data/ui`, `host/src`, `tools/debug`+`examples`,
  `host/tests`+`core/tests`). No se tocó el plugin desplegado: los cambios son solo de comentario
  en cabeceras, no se recompiló la dll ni se desplegó nada.
