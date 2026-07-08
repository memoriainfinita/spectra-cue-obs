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
(`<show>/media/clip.mp4`), no la ruta relativa. Así la cue valida y reproduce de inmediato,
sin esperar a un save+reload. La portabilidad la da la relativización al guardar, sin código
nuevo.

## Mecanismo (host)

Comando `import_media` en el hilo Qt (como `pick_file`), porque abre diálogo nativo. Nuevo
`BridgeServer::begin_import_media`:

1. Si `session_->show_path` está vacía → responder `{false, "unsaved"}` (sin abrir diálogo).
2. Abrir `QFileDialog::getOpenFileName` con los filtros recibidos.
3. Delegar la copia en un helper puro y devolver `{ok, data:{ target, name, copied }}`.

Helper puro, testeable sin Qt ni OBS (nuevo módulo host `media_import`):

```
struct ImportResult { std::filesystem::path target; std::string name; bool copied; };
ImportResult import_into_show(const std::filesystem::path& src,
                              const std::filesystem::path& show_dir);
```

Reglas del helper:

- Directorio destino: `show_dir / "media"`. Crearlo si no existe.
- Si `src` ya está bajo `show_dir` (comparación por rutas normalizadas): no copiar.
  `copied=false`, `target = src` normalizado absoluto.
- Si no: nombre destino anticolisión en `media/` — si el nombre existe, probar
  `stem-1.ext`, `stem-2.ext`… hasta uno libre. `copy_file` sin sobreescribir. `copied=true`,
  `target = show_dir/media/<nombre_final>` absoluto.
- Devolver `name` = nombre final del archivo (para el aviso).

El helper no distingue "mismo contenido": nunca sobreescribe, siempre genera nombre libre si
hay colisión de nombre con un archivo distinto. Reimportar exactamente el mismo archivo ya
presente en `media/` cae en la rama "ya está bajo show_dir" y no duplica.

Toca solo host + UI. El core no cambia.

## UI

Inspector, campo de archivo de la cue (`TypeField` kind `file`, `isTarget`):

- El Browse de un campo `isTarget` llama a `import_media` en vez de `pick_file`.
- Éxito → fijar `target` al absoluto devuelto (`commit(cue, { target })`) y disparar aviso
  transitorio: "Copied &lt;name&gt; → media/" si `copied`, o "Linked &lt;name&gt;" si ya estaba
  dentro.
- Respuesta `{false, "unsaved"}` → confirm modal (infra existente de 3b): mensaje "Save the
  show before importing media" con botón Save que dispara `save_show` (save-as). Tras guardar,
  el usuario vuelve a pulsar Browse. Sin auto-reintento.
- Escribir la ruta a mano en el campo sigue siendo referencia cruda (no importa): escape para
  relink/sustitución manual apuntando a media ya existente.

Campos `file` que no sean `isTarget` (hoy no hay ninguno) seguirían usando `pick_file`.

Aviso transitorio: estado nuevo `notice` en el store (mensaje + auto-borrado por timeout),
render no bloqueante en la app. Strings nuevos en `strings.json`.

## Testing

- Helper `import_into_show`: suite host sin OBS/Qt con directorios temporales
  (`std::filesystem`). Casos: crea `media/`; copia archivo externo y devuelve absoluto;
  no duplica archivo ya bajo la carpeta del show; colisión de nombre → sufijo; no
  sobreescribe existente.
- `begin_import_media`, diálogo nativo y flujo "guarda primero": smoke-test manual en OBS
  (no testeable sin Qt), en el checklist del slice.
- UI: aviso y flujo de import validados en el smoke-test (CEF) y, donde aplique, en el
  dev server.

## Puntos verificados en código

- `session_->show_path` da la ruta del show, vacía si sin guardar (`bridge_commands.cpp:296`,
  `open_show_on_engine:285`, `new_show` la limpia `:211`).
- Diálogos nativos en el hilo Qt vía `begin_*` (`bridge_server.cpp:146-148`, `begin_pick_file:247`);
  el resto de comandos van al hilo del engine por `apply_command`.
- `resolve_media`/`relativize_media` mantienen el invariante absoluto-en-memoria /
  relativo-en-disco (`show_io.cpp:115,130`; relativize invocado en save).
- Confirm modal disponible en la UI desde 3b (`store.setConfirm`, usado en `app.js`
  `deleteCue`).
