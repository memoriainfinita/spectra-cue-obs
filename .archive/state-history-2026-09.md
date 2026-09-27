# plugin spectra v0 — History archivado (sesiones 133-136, 2026-09-01 a 2026-09-06)

Movido desde state.md el 2026-09-01 (mantenimiento animus, sesión 134), el 2026-09-05 (sesión
135), el 2026-09-06 (sesión 136) y el 2026-09-27 (sesión 137). Cada entrada copiada tal cual por concatenación y verificada
con diff contra el original antes de retirarla. En `state.md` queda solo la entrada de la sesión en curso.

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

### 2026-09-05 — Sesión 135: el paquete para otras máquinas

Petición: probar la app en otras máquinas. Dónde está el dll, cómo se instala, cómo llega el
material de prueba a los testers. El OBS de este equipo es el de Steam; los de los testers, no.

- **El paquete existe**: `tools/package_plugin.ps1` saca `dist/spectra-obs-<fecha>.zip` (80
  archivos, 1,74 MB), y aborta si el dll es más viejo que el `.cpp`/`.h` más nuevo. `dist/` a
  `.gitignore`. Antes no había ni target `install` ni script: el despliegue era copia a mano.
- **Lo que el código busca en `data\` son tres cosas, no las cuatro que decía la nota**: `ui\`
  (`bridge_server.cpp:366`), `shaders\corner_pin.effect` (`real_obs_backend.cpp:241`) y
  `locale\en-US.ini` (`plugin_main.cpp:70`). `panel.html`, que la nota nombraba, no existe desde
  que la UI se movió a `ui\`. `audio\`, `image\`, `video\` y los `.spectra` sueltos de la
  instalación eran poso de despliegues viejos: nada del árbol los nombra.
- **OBS no identifica un plugin por el nombre de su carpeta.** Renombré la instalación a
  `spectra-obs.local-s133` para probar el zip al lado, y OBS **cargó las dos**: dos hosts,
  `Source 'spectra_bus' already exists`, el segundo bridge desplazado a puerto efímero porque
  4470 ya estaba tomado, `Dock id 'spectra_dock' already used`. Se colgó y el usuario tuvo que
  cerrarlo. La copia vieja sale **fuera** de `plugins\`, no renombrada dentro. Está en el
  `INSTALL.txt` del paquete y en `build-notes.md`.
- **El zip verificado contra OBS vivo, no leído**: instalación limpia solo desde el zip, carga
  única sin `Duplicate library`, bridge en 4470, y el panel **renderizado** dentro del CEF —
  `#root` con hijos, botón GO con etiqueta `GO`, cuelist pintada, fondo `rgb(22, 24, 29)`, cero
  errores in-page, y el bridge contestando por el camino del token.
- **Los shows de prueba viajan en el mismo zip**, en `example-shows\` al lado de la carpeta del
  plugin y no dentro: un show se edita y se guarda, y bajo `data\` se pierde en la siguiente
  actualización. `examples/shows` ya tenía la forma portable (targets relativos `media/...` y el
  material versionado, 780K).
- **La portabilidad, medida**: extraídos a una raíz ajena al repo y abiertos con `open_show`
  contra el OBS vivo, los **20 targets del tour resolvieron bajo esa raíz**, ninguno bajo el
  repo, y los cinco archivos existían. Lo sostienen `resolve_media` (`show_io.cpp:517`) y
  `relink_missing_media` (:518), que busca por nombre si aun así falta algo.
- **GO sobre la primera cue: viva y completada.** El primer criterio la dio por muerta a 1,5 s;
  el fallo era mío — `tour-audio-plain` es `media/beep.wav`, que dura 0,4 s.
- **No hay generador oficial de instalador.** Leído `Package-Windows.ps1` de
  `obsproject/obs-plugintemplate` en master: solo `Compress-Archive`, sin `iscc` ni `.iss` en el
  árbol. Quien lo tiene se lo monta con Inno Setup y un `installer.iss.in` propio (obs-noise,
  obs-advanced-masks), que detecta OBS por `HKLM\SOFTWARE\OBS Studio` — clave que **existe
  también con el OBS de Steam**, comprobado aquí. La guía oficial prefiere `ProgramData`, que es
  donde ya instalábamos. Descartado por ahora: el zip no pide elevación ni firma.
- **La instalación local pasa a ser la del paquete**, decisión del usuario. La anterior, movida y
  no borrada, en `C:\ProgramData\obs-studio\plugins-archive\spectra-obs.local-s133`: 277 MB, 31
  `.bak` de dll, 18 de UI, el `.pdb` y el material de desarrollo. Los cuatro mp3 que solo vivían
  ahí (`guitar`, `piano`, `violin`, `lullaby`) tienen original con bytes idénticos en
  `OneDrive\Jamming Sound` y `OneDrive\MUSIQUILLA` — buscados por tamaño exacto. `test.spectra` y
  `test2.spectra` son borrador del 8 de julio con las cues sin nombre, superado por
  `examples/shows/01-tour.spectra`. No se rescata nada; lo único irrecuperable de esa carpeta son
  los `.bak` de dll.
- **Una cifra mía salió falsa y se corrigió**: dije 26 `.bak` de dll leyendo una lista que `head`
  había cortado. Son 31.
- **El zip se retiró a petición del usuario**: le daba error al abrirlo. El archivo no estaba
  roto —se listó y se extrajo desde Python y desde .NET, y de él salió el paquete verificado
  contra OBS vivo—, así que **la causa quedó sin identificar** y así consta en `build-notes.md`,
  sin diagnóstico inventado. Hipótesis no confirmada: `dist\` vive en OneDrive y un archivo sin
  sincronizar es un marcador en la nube. El script saca ahora `dist\spectra-obs-<fecha>\` suelta,
  y al repetir el mismo día **renombra** la anterior en vez de pisarla.
- **Sin hacer**: las tandas 2-5 de la batida de comentarios, intactas. El dll se recompiló
  (exit 0, sin `: error`) pero **no se corrió la suite** en esta sesión.
- **Frente nuevo para s136, puesto por el usuario al cerrar**: housekeeping para publicar el repo
  en GitHub, privado por ahora. Sin alcance definido todavía; está en TODO con lo que se verificó
  del terreno (licencia, ausencia de remote, `gh`).

### 2026-09-06 — Sesión 136: el repo sale de esta máquina

Petición: housekeeping para publicar el repo en GitHub, privado por ahora. El alcance lo fijó el
usuario sobre el inventario: el registro interno se queda (`state.md`, `.archive/`,
`docs/superpowers/`, `docs/`), `poc/` se queda, y el historial no se reescribe.

- **Publicado**: `https://github.com/memoriainfinita/spectra-obs`, privado, rama por defecto
  `master`, topics `obs-studio` `obs-plugin` `show-control` `cpp`. `qlab` se dejó fuera a
  propósito: el README ya dice "in the spirit of QLab", y como etiqueta invita a confusión de
  marca. 1064 commits empujados, `HEAD` local idéntico a `origin/master` (`3c537ec`).
- **Las siete sondas no corrían en un clon**: las 5 de `tools/debug` y las 2 de `poc/tools`
  llevaban escrita a mano la ruta absoluta de este checkout, y las de `poc/tools` además metían
  `tools/debug` en `sys.path` por ruta absoluta. Derivan la raíz de `__file__` (`parents[2]`, que
  es la raíz desde las dos ubicaciones); verificado que resuelve al show y a `tools/debug`, y las
  siete compilan. No era solo privacidad: era un defecto.
- **Identidad personal fuera de HEAD**: el email en `poc/buildspec.json` y en la cabecera de
  copyright de `poc/src/plugin-main.cpp` pasa al noreply de GitHub; la ruta absoluta a un mp3
  personal, escrita dos veces en ese mismo archivo, pasa a la constante `kBusMusicFile` con
  placeholder; el fixture `C:/Users/mykl/Videos/...` de `host/tests/test_obs_capability.cpp`, en
  sus dos apariciones, pasa a `C:/recordings/...`. El `website` del buildspec seguía siendo
  `https://example.com`, de la plantilla.
- **Se quedan con rutas personales, por decisión**: los cuatro `.md` de registro — tres de
  `.archive/` y el plan `2026-08-15-own-audio-decoder-poc.md`. Reescribir un registro ya ejecutado
  lo falsea, y no exponen más que el usuario `mykl`, que está en la autoría de los 1063 commits.
- **El primer recuento de finales de línea era falso**: los "177 archivos con CRLF" salieron de un
  `git grep`, que mira el árbol de trabajo y no el índice. Medido con `git ls-files --eol`, el
  índice es **867 LF, 0 CRLF, 0 mixed**, más 17 binarios y 4 vacíos. Por eso el `.gitattributes`
  nuevo (`text=auto`; `.ps1/.bat/.cmd` CRLF; `.sh/.zsh` LF; wav/mp4/png binarios) **no renormalizó
  nada**: `git add --renormalize .` no tocó un solo archivo. Los 3 `mixed` que sí existen
  (`tools/audio_bench/*.py`) lo son solo en el árbol de trabajo.
- **`user.email` del repo** al noreply, para que los commits futuros enlacen con el perfil. Los
  1055 anteriores, como `mykl@scriptorium.local`, se quedan: corregirlos exigía reescribir 1063
  commits y ni así borraba el email del contenido de `poc/`.
- **`poc/.github` (34 archivos) no se ejecuta**: Actions solo lee el `.github/` de la raíz, y en la
  raíz no hay ninguno.
- **La suite entera en verde**, que no se corría desde s134: core 969 assertions / 261 casos, host
  3257 con el único rojo del test invertido del empalme de s129, ui 295, shot-log 6, bench 303.
  `tools/run_tests.ps1`, exit 0.
- **El zip vuelve, y la causa de s135 era ajena al archivo**: el usuario identificó en s136 el
  error al abrirlo como cosa del Explorador de Windows, no del `.zip`. La hipótesis del marcador
  de OneDrive queda descartada. El script deja ahora las dos salidas, carpeta y `.zip` al lado, y
  renombra el zip anterior del mismo día en vez de pisarlo. Verificado sobre el producido: 83
  entradas, una sola raíz `spectra-obs-<fecha>/` con `INSTALL.txt`, `example-shows/` y
  `spectra-obs/` dentro, `testzip` limpio, 1,74 MB.
- **El guardián del dll obsoleto daba falso positivo**: barría `core` y `host` enteros, y `tests/`
  no entra en el dll (`host/CMakeLists.txt:201` lista `src/`, `include/`, `third_party/rtmidi` y
  `spectra-core`). Un cambio en un test bloqueaba el empaquetado con el dll al día, y hoy pasó con
  `test_obs_capability.cpp`. Excluido `	ests\` del cálculo; `third_party` se queda dentro, que
  `RtMidi.cpp` sí entra.
- **Sin hacer**: las tandas 2-5 de la batida de comentarios, intactas.
