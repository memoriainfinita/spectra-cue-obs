# plugin spectra v0 — History archivado (sesión 133, 2026-09-01)

Movido desde state.md el 2026-09-01 (mantenimiento animus, sesión 134). Copiada tal cual por
concatenación y verificada con diff contra el original antes de retirarla. En `state.md` queda solo
la entrada de la sesión en curso.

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
