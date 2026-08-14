---
created: 2026-07-08
slice: 3c-1
---

# Spectra 3c-1: gestión de media (copiar-al-importar) — diseño

## Contexto

Slice de 3c, elegido primero de la troceada 3c (relink → cart → timeline).

El relink por cue ya existe: el inspector tiene un campo `file` con Browse (`pick_file` →
fija `cue.target`). La detección de broken existe: `validate_all` marca la cue si `target`
no existe (`engine.cpp:670`, `audio_cue.cpp:102`). La resolución relativa↔absoluta contra
la carpeta del show existe (`show_io.cpp:130` `resolve_media`, `:115` `relativize_media`).

Hueco real: nada copia la media a la carpeta del show. Si eliges un archivo de otra carpeta,
el `target` queda absoluto externo y el show no es portable. `diseno.md:123` asume media en
la carpeta del show pero nunca dice cómo llega ahí.

Decisión del usuario: copiar-al-importar por defecto, avisando. Reemplaza al "relink por
carpeta" que planeaba `diseno.md:138`.

## Alcance

Entra:

- Browse de un campo de archivo de media = importar: copia a `<show>/media/`, deja el
  `target` resuelto y el show portable.
- Show sin guardar → pedir guardar antes de importar.
- Archivo ya dentro de la carpeta del show → referenciar, no duplicar.
- Colisión de nombre → sufijo único, nunca sobreescribir.
- Aviso transitorio en la UI tras copiar.
- El badge broken se limpia al relinkar (revalidación de la cue en el core al cambiar target).

No entra:

- Relink por cue: ya existe (el Browse actual, ahora importa).
- Relink por carpeta: descartado (copiar-al-importar lo hace innecesario).
- Surface de broken: descartada (badge por fila + relink manual bastan).
- Consolidar en lote la media externa de shows viejos: futuro, otro slice.
- Cart y editor timeline: otros slices de 3c.

## Modelo de rutas

Invariante existente que este slice respeta:

- En memoria, `cue.target` de una cue de media es una ruta **absoluta** (así lo deja
  `resolve_media` al cargar; así la usa `validate` y el arranque de la cue).
- En disco, `save_show` relativiza contra la carpeta del show vía `relativize_media`: lo que
  esté bajo la carpeta se guarda relativo (`media/clip.mp4`), lo de fuera queda absoluto.

Consecuencia para import: `import_media` fija el `target` **absoluto** al archivo ya copiado
(`<show>/media/clip.mp4`), no la ruta relativa. Así la cue reproduce de inmediato (el arranque
hace `filesystem::exists` sobre el absoluto). La portabilidad la da la relativización al
guardar, sin código nuevo.

El badge broken sí requiere un toque en el core: `validate_all()` solo corre al cargar
(`engine.cpp:587`), y ningún camino de edición revalida, así que relinkar una cue rota la
reproduce bien pero deja el badge puesto hasta recargar. Fix (decisión del usuario):

- Nuevo método core `Engine::revalidate_cue(const std::string& id)`: re-corre `validate` sobre
  esa cue y actualiza `broken_` (inserta o borra). No emite eventos.
- El `edit_cue` del bridge lo llama tras aplicar el comando. Ojo al camino real: el bridge no
  usa `update_cue`, usa `EditCueCommand` → `execute_command` (`bridge_commands.cpp:166`,
  `engine.cpp:616`). Así que `revalidate_cue(id)` se invoca desde el handler `edit_cue` del
  bridge después de `execute_command`, no dentro de `update_cue`.
- No hace falta evento nuevo: no existe contraparte de `cue_broken`, y no se necesita.
  `execute_command` ya emite `show_edited` (`engine.cpp:626`), que dispara `resync()` en la UI
  (`app.js:313,298`); el snapshot re-pedido lleva `broken` (`engine.cpp:709`). Todo corre
  síncrono en el hilo del engine, así que `revalidate_cue` actualiza `broken_` antes de que la
  petición posterior de snapshot se sirva.
- Quirúrgico a propósito (una cue, no todo el show): así una cue de audio recién añadida con
  target vacío no parpadea "broken" en cada edición.

Único cambio en el core de este slice.

## Mecanismo (host)

Comando `import_media` en el hilo Qt (como `pick_file`), porque abre diálogo nativo. Nuevo
`BridgeServer::begin_import_media`.

Restricción de hilos (hallazgo del revisor): `session_->show_path` es propiedad del hilo del
engine (escrito/leído solo ahí: `bridge_commands.cpp:211,285,296,302`; ningún `begin_*` lo
toca). Leerlo desde el hilo Qt sería una carrera. Y mover la copia al hilo del engine
bloquearía el tick de audio en archivos grandes. Solución: la carpeta del show la aporta la
UI en el cuerpo del comando (la tiene en `st.showPath`, `store.js`), y `begin_import_media` no
toca estado del engine ni bloquea su hilo.

1. La UI decide "sin guardar" en cliente (`st.showPath` vacío) y muestra el aviso de guardar
   sin round-trip; solo llama a `import_media` cuando hay show guardado, pasando `show_path`
   (la ruta completa del `.spectra`, no la carpeta partida en JS).
2. `begin_import_media` deriva la carpeta con `parent_path()` (robusto en Windows), abre
   `QFileDialog::getOpenFileName` con los filtros recibidos (mismo `extra.filters` del
   descriptor que ya usa `pick_file`).
3. Delega la copia en un helper puro y devuelve `{ok, data:{ target, name, copied }}`. Si la
   copia falla (permisos, disco), devuelve `{false, "copy_failed"}`.

Registrar el comando en la cadena de dispatch (`bridge_server.cpp:146-148`, junto a
`pick_file`): `if (cmd == "import_media") { begin_import_media(...); return; }`.

Helper puro, testeable sin Qt ni OBS (nuevo módulo host `media_import`):

```
struct ImportResult { std::filesystem::path target; std::string name; bool copied; };
ImportResult import_into_show(const std::filesystem::path& src,
                              const std::filesystem::path& show_dir);
```

Reglas del helper:

- Primero comprobar "ya bajo `show_dir`": si `src` ya está dentro, no copiar. `copied=false`,
  `target = src` absoluto, y no se crea `media/`. La detección reusa el mismo idiom que
  `relativize_media` (`show_io.cpp:120-123`): `rel = fs::relative(src, show_dir, ec)`, dentro
  si `!ec && !rel.empty() && rel.native()[0] != '.'`. Así la decisión de import y la de
  relativizar-al-guardar son idénticas por construcción y nunca se contradicen. Limitación
  compartida heredada: comparación sensible a mayúsculas y sin resolver symlinks (igual que el
  save actual).
- Si hay que copiar: crear `show_dir / "media"` si no existe, y nombre destino anticolisión —
  si el nombre existe, probar
  `stem-1.ext`, `stem-2.ext`… hasta uno libre. `copy_file` sin sobreescribir. `copied=true`,
  `target = show_dir/media/<nombre_final>` absoluto.
- Devolver `name` = nombre final del archivo (para el aviso).

El helper no distingue "mismo contenido": nunca sobreescribe, siempre genera nombre libre si
hay colisión de nombre con un archivo distinto. Reimportar exactamente el mismo archivo ya
presente en `media/` cae en la rama "ya está bajo show_dir" y no duplica.

Host + UI, más el único toque de core ya descrito (revalidar la cue al cambiar `target`).

## UI

Inspector, campo de archivo de la cue (`TypeField` kind `file`, `isTarget`):

- El Browse de un campo `isTarget` llama a `import_media` en vez de `pick_file`.
- Éxito → fijar `target` al absoluto devuelto (`commit(cue, { target })`) y disparar aviso
  transitorio: "Copied &lt;name&gt; → media/" si `copied`, o "Linked &lt;name&gt;" si ya estaba
  dentro.
- Show sin guardar (decidido en cliente por `st.showPath` vacío) → confirm modal con botón
  Save que dispara `save_show` (save-as), sin round-trip al host. Tras guardar, el usuario
  vuelve a pulsar Browse. Sin auto-reintento. El `ConfirmModal` de 3b siempre pinta un botón
  Discard; para este flujo sobra, así que se extiende con un flag `discardButton:false`
  (simétrico al `saveButton:false` ya existente). Strings nuevos.
- Respuesta `{false, "copy_failed"}` (o cancelación del diálogo) → aviso de error, sin cambiar
  el `target`.
- Escribir la ruta a mano en el campo sigue siendo referencia cruda (no importa): escape para
  relink/sustitución manual apuntando a media ya existente.

Campos `file` que no sean `isTarget` (hoy no hay ninguno) seguirían usando `pick_file`.

Aviso transitorio: estado nuevo `notice` en el store (mensaje + auto-borrado por timeout),
render no bloqueante en la app. Strings nuevos en `strings.json`.

## Testing

- Helper `import_into_show`: suite host sin OBS/Qt con directorios temporales
  (`std::filesystem`). Casos: crea `media/`; copia archivo externo y devuelve absoluto;
  no duplica archivo ya bajo la carpeta del show (idiom `fs::relative`); colisión de nombre →
  sufijo; no sobreescribe existente.
- `Engine::revalidate_cue`: suite core. Cargar un show con una cue rota (target inexistente),
  fijar un `target` existente y `revalidate_cue` → la cue sale de `broken_`; y a la inversa
  (target válido → inexistente la mete en `broken_`).
- `begin_import_media`, diálogo nativo y flujo "guarda primero": smoke-test manual en OBS
  (no testeable sin Qt), en el checklist del slice.
- UI: aviso y flujo de import validados en el smoke-test (CEF) y, donde aplique, en el
  dev server, que necesita un stub de `import_media` (hoy solo stubbea `pick_file`,
  `dev_server.py:131`) devolviendo `{target, name, copied}`.

## Puntos verificados en código

- `session_->show_path` da la ruta del show, vacía si sin guardar (`bridge_commands.cpp:296`,
  `open_show_on_engine:285`, `new_show` la limpia `:211`).
- Diálogos nativos en el hilo Qt vía `begin_*` (`bridge_server.cpp:146-148`, `begin_pick_file:247`);
  el resto de comandos van al hilo del engine por `apply_command`.
- `resolve_media`/`relativize_media` mantienen el invariante absoluto-en-memoria /
  relativo-en-disco (`show_io.cpp:115,130`; relativize invocado en save).
- Confirm modal disponible en la UI desde 3b (`store.setConfirm`, usado en `app.js`
  `deleteCue`), con `saveButton:false`; el `ConfirmModal` pinta Discard siempre → se añade
  `discardButton:false` para este flujo.
- `session_->show_path` es estado del hilo del engine; ningún `begin_*` lo lee en el hilo Qt.
  Por eso la carpeta del show la aporta la UI (`st.showPath`), no `begin_import_media`.
- `validate_all()` solo se invoca desde `load_show` (`engine.cpp:587`); ningún camino de
  edición revalida hoy — de ahí `revalidate_cue` para limpiar el badge al relinkar.
- El `edit_cue` del bridge aplica un `EditCueCommand` por `execute_command`
  (`bridge_commands.cpp:166`, `engine.cpp:616`), no `update_cue`; `execute_command` emite
  `show_edited` (`:626`).
- No existe evento contrario a `cue_broken` (`events.h`, `store.js:80` solo añade); no hace
  falta: `show_edited` → `resync()` (`app.js:313,298`) re-pide el snapshot, que lleva `broken`
  (`engine.cpp:709`).
- Los tres tipos de media (audio/video/image) exponen un prop `file` con `isTarget`
  (`dev_server.py:36,44,61`; convención `prop.key === "file"` en `inspector.js:88`): import
  aplica a los tres.
- Store sin mecanismo de aviso transitorio previo (`notice` es nuevo); `st.showPath` ya existe.
