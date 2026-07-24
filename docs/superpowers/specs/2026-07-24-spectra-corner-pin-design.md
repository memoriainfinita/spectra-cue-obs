---
created: 2026-07-24
status: diseño
responde-a: plan de trabajo sesión 62, punto 4 (corner-pin / keystone)
origen: investigacion-hallazgos-3.md §C/D + exploración del código (geometry seam) + decisiones del usuario en la sesión 65
---

# Corner-pin / keystone — diseño

## Objetivo

Warp proyectivo de las 4 esquinas de una superficie de vídeo, para proyectar sobre
superficies no perpendiculares al proyector. Una cue = un source con su warp
(`investigacion-hallazgos-3.md` §D). No toca el modelo de cue ni añade cue-type.

## Alcance

Dentro:
- Corner-pin de 4 esquinas por cue de vídeo e imagen.
- Editor interactivo en el panel (arrastrar esquinas) con preview en vivo en el program de OBS.
- Filtro shader autocontenido enviado con el plugin (sin dependencia de StreamFX ni obs-shaderfilter).

Fuera:
- Bézier / mesh warp para superficies curvas (`investigacion-hallazgos-3.md` §C: difícil, aparcado).
- Edge blending, masking, multi-surface, multi-device (mismo doc §C/D).
- Corner-pin en la OBS cue (controla objetos de OBS, no source visual propio) ni en audio.

## Decisiones del usuario (sesión 65)

- Flujo: ajuste en vivo arrastrando las esquinas (no valores fijos por cue).
- Preview: botón "Preview on output" en el editor que rutea el source de la cue al program
  para calibrar; no depende de que la cue esté reproduciéndose.
- Shader propio dentro del plugin (decisión técnica presentada y validada): nada de pedir
  instalar un plugin externo.

## Modelo de datos

Corner-pin como parte de la geometría de la cue visual. Se añade a `GeometryParams`
(`host/include/spectra_host/obs_backend.h`) cuatro esquinas en coordenadas normalizadas
(fracciones 0..1 del cuadro del source), independientes de la resolución del canvas y del
fill mode.

- Estructura `CornerPin { Point tl, tr, br, bl; }` con `Point { double x, y; }` en host
  (`obs_backend.h`, junto a `GeometryParams`).
- Default = identidad: `tl(0,0) tr(1,0) br(1,1) bl(0,1)` → sin warp, comportamiento actual intacto.
- Persistencia en `cue.params` (JSON libre de la cue, misma sede que x/y/scale/rotation).
  Forma: clave `corners` = `[[x,y],[x,y],[x,y],[x,y]]` en orden `tl, tr, br, bl`.
  `geometry_params_from_cue` (`host/src/geometry_params.cpp`) parsea `corners`; ausente = identidad.
- El inspector escribe la clave `corners` solo si difiere de la identidad (shows viejos cargan sin
  warp, sin migración de esquema).
- Los `corners` viajan en el snapshot (van dentro de `cue.params`, ya serializado por `show_to_json`),
  así el editor inicializa desde el warp guardado de la cue.
- Aplica a cues de vídeo e imagen.

## Homografía

Función pura en el host (`host/.../corner_pin.h` + `corner_pin.cpp`): 4 esquinas normalizadas →
matriz homográfica 3x3 (mapea el cuadro unidad a las 4 esquinas). Matemática testeable en
aislamiento, sin OBS ni GPU. El shader recibe la matriz ya resuelta.

Casos límite: identidad → matriz identidad; configuración degenerada (esquinas colineales o
cruzadas) → no crash (la matriz resultante puede colapsar la imagen, aceptado; el editor limita
el arrastre a lo razonable con clamp, no impone convexidad en v1).

Limitación v1 — esquinas dentro de `[0,1]`: el render target del filtro es del tamaño del source,
así que empujar una esquina fuera del cuadro la recortaría. Keystone se corrige moviendo esquinas
hacia dentro (trapecio inverso), que es el caso común; para agrandar la superficie se combina el
warp hacia dentro con el `scale` del transform afín. El editor clampea el arrastre a `[0,1]`.

## Shader y seam de backend

- Filtro shader `spectra_cornerpin`: `obs_source_info` de tipo filtro de vídeo con su `.effect`,
  registrado por el plugin. Muestreo perspectiva-correcto (`w`-divide por píxel); clamp fuera del
  cuadro a transparente (sin bordes repetidos).
- Se añade al source interno dentro del wrapper `Visual` que ya existe
  (`host/src/real_obs_backend.cpp`), junto al `color_filter_v2` de opacidad.
- Orden de composición: el filtro warpea en el espacio del source primero; después el scene item
  aplica el transform afín existente (escala/rotación/anchor/bounds/posición). El filtro corre
  antes que el transform del scene item, así que el orden es natural.

Seam nuevo en `ObsBackend`:

- `set_corner_pin(SourceHandle, const CornerPin&)` — crea el filtro perezosamente (como
  `set_geometry` crea la scene) y le pasa la homografía. Idempotente. Esquinas en identidad =
  filtro desactivado (coste cero cuando no se usa).
- `FakeObsBackend` registra las llamadas para los tests (sin GPU).

`set_geometry` **no** aplica el warp aunque `CornerPin` viva dentro de `GeometryParams` (cohesión de
"todo es geometría"): el warp pasa siempre por `set_corner_pin`. Así el arranque de la cue y la
edición en vivo comparten un único camino, y arrastrar no re-ejecuta el transform afín completo.

Hilo y empaquetado: `set_corner_pin` corre en el hilo del engine (arranque de cue + edición en
vivo), igual que `set_geometry` ya crea el `color_filter_v2` y llama `obs_source_filter_add` desde
ahí — no necesita el marshalling al hilo de UI de la OBS cue. El `.effect` se envía en el `data/`
del plugin (añadir a la lista de instalación de `state.md`), cargado con `obs_module_file` +
`gs_effect_create_from_file`.

La cue visual llama a `set_corner_pin` al arrancar, junto a `set_geometry` (mismo punto de
`video_cue.cpp` / `image_cue.cpp`).

## Frontera core/host para la edición en vivo

`CueInstance` vive en core (`core/include/spectra/cue_type.h`) y no puede referenciar el tipo
`CornerPin` de host. La edición en vivo cruza la frontera en coordenadas crudas de core, igual
que `seek(Ms)`:

- Virtual nuevo en `CueInstance`: `virtual void set_corner_pin(const std::array<double,8>& corners) {}`
  (orden `tl.x,tl.y, tr.x,tr.y, br.x,br.y, bl.x,bl.y`), default no-op. Metadata-only e instantáneas
  lo ignoran; solo las impl de vídeo/imagen lo implementan, traduciendo a `CornerPin` de host y
  llamando `obs_.set_corner_pin`.
- `Engine::set_corner_pin(const std::string& cue_id, const std::array<double,8>&)` aplica el virtual
  a la instancia de preview (si activa para esa cue) y a **todas** las de `live_of(cue_id)` (si la cue
  está viva con varias instancias por retrigger, todas reciben el mismo warp). Patrón de
  `Engine::seek`/`devamp`.
- El comando `set_corner_pin_live` corre en el hilo del engine por el camino existente
  (`apply_command` dentro de `EngineThread::post`, `bridge_server.cpp:163`), igual que `seek_cue`.
  Sin diseño de hilos nuevo.

## Preview y edición en vivo

Editor (UI pura, patrón del editor de onda): pestaña nueva del panel inferior, junto a
Inspector | Timeline | Buses, visible solo con una cue de vídeo/imagen seleccionada.

- Punto de extensión: `resolveBottomTab` (`host/data/ui/layout.mjs:59`) gana un arg `canWarp`
  (cue seleccionada de vídeo/imagen); `if (chosen === "warp") return canWarp ? "warp" : "inspector"`.
- Canvas con el cuadro unidad del source (sin thumbnail del medio — los thumbnails de vídeo son un
  pendiente aparte del grupo C; el aspecto del cuadro es cosmético porque las esquinas son
  normalizadas, se dibuja en la caja disponible del panel, con diagonales de referencia) y 4 handles
  de esquina arrastrables (hit-testing y clamp a `[0,1]` en módulo puro `corner_pin_editor.mjs` con
  tests node).
- Lectura numérica de las 4 esquinas (solo lectura en v1; el arrastre es la entrada) + botón Reset
  (vuelve a identidad, commitea al momento).
- Toggle "Preview on output".

Preview como slot dedicado del engine, aislado de la reproducción:

- El engine guarda una instancia `preview_` **fuera de `live_`**: no entra en el snapshot ni en
  Active Cues, no cuenta para choke, auto-follow ni `live_count`. Es un artefacto de calibración,
  no una reproducción.
- `preview_corner_pin{cue_id, on}` — `on:true` instancia esa cue visual sobre un canal del
  `ChannelPool` con el audio suprimido (calibrar warp no debe sonar: no se enganchan sends/buses);
  vídeo congelado en su in-point (start + pause del backing), imagen mostrada (estática). `on:false`
  = teardown del `preview_` y liberación del canal. Si `pool_.acquire()` falla (pool agotado), el
  preview no arranca: se reporta el fallo al panel y el toggle queda en off (sin crash, como una cue
  que se rompe por pool agotado).
- Si la cue ya está viva (reproduciéndose de verdad), no se crea preview: la edición en vivo se
  aplica a esa instancia (ver `Engine::set_corner_pin`).
- Teardown del `preview_` también al cambiar la cue seleccionada, cerrar la pestaña warp, o
  descargar/cargar otro show. Disparar la cue de verdad (GO) mientras hay preview no lo cancela
  (instancias independientes; aceptado).

Comandos de bridge:

- `set_corner_pin_live{cue_id, corners}` — mientras se arrastra, aplica las esquinas vía
  `Engine::set_corner_pin` sin commitear al show (feedback inmediato en el program). El panel throttlea
  los envíos (last-write-wins por frame) para no inundar el bridge, como el scrub de timeline/onda.
- Al soltar el handle, el panel commitea las esquinas a la cue por el camino normal `edit_cue`
  (persiste, marca dirty).

Separa "ver el warp mientras calibras" (efímero) de "guardar el warp en la cue" (al soltar),
igual que el scrub del timeline commitea al soltar.

## Testing

- Host C++ puro: `corner_pin.cpp` (esquinas → homografía): identidad → identidad, esquinas
  conocidas → puntos conocidos, degenerado → sin crash.
- Engine/backend: `FakeObsBackend` registra `set_corner_pin`; tests de que la cue visual pasa las
  esquinas al backend al arrancar; del preview (instancia sobre canal, vídeo congelado en in-point,
  audio suprimido, teardown en off) y de que el `preview_` **no** aparece en el snapshot / Active
  Cues ni cuenta para `live_count`/choke; de `Engine::set_corner_pin` aplicado a la instancia viva y
  al preview sin tocar el show.
- UI pura: `corner_pin_editor.mjs` con tests node: hit-testing de handles, clamp, arrastrar →
  nuevas esquinas, reset a identidad, serialización a/desde `corners`. `layout.mjs`: `resolveBottomTab`
  con `canWarp` (warp con cue visual, cae a inspector sin ella).
- Sonda CDP offline contra `dev_server` (`probe_corner_pin.py`): el editor renderiza, arrastrar un
  handle emite `set_corner_pin_live`, soltar emite `edit_cue`, el toggle emite `preview_corner_pin`.

No cubrible offline (patrón "offline pasa, real falla"): que el shader deforme los píxeles en el
CEF/GPU de OBS. Smoke del usuario en OBS real: preview on → arrastrar → ver warp → soltar → persistir.
