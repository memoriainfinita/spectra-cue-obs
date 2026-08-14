# Multi-selección fase 3: el inspector multi-cue — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Que el inspector edite las N cues seleccionadas en un solo undo, enseñando explícitamente qué campos tienen valores distintos entre ellas en vez de mostrar el de una y aplicarlo en silencio a las demás.

**Architecture:** El bridge aprende `params_patch` / `params_unset` en `edit_cues`, que es fusión por clave **dentro** de `params` — lo que `commitParam` hace hoy en singular. La decisión de qué valor enseñar (común o mixto) y la construcción del cuerpo del comando viven en un módulo puro nuevo, `multi_edit.mjs`, con tests de Node; `inspector.js` solo pinta. Los 7 sitios que hoy saltan el embudo `commit` se canalizan primero, sin cambio de comportamiento, para que el paso a plural sea un cambio en un solo sitio.

**Tech Stack:** C++17 + nlohmann/json + Catch2 en el host; Preact + htm por CDN local y módulos ES nativos en el panel; `node --test` para los módulos puros; sondas CDP en Python contra `dev_server.py`.

## Global Constraints

- Spec: `docs/superpowers/specs/2026-08-09-spectra-multi-selection-design.md` (v3). Esta fase ejecuta
  su sección **Inspector** y las decisiones 6, 7, 8, 9, 16 y 21.
- Fase 1 (`a607823`…`eab496b`) dejó `edit_cues { cue_ids, patch, unset }` en el bridge con validación
  todo-o-nada, y `dev_server.py` lo replica. Fase 2 (`4612017`…`a7030c6`) dejó `uiState.selection` y
  `selectedIds(st)`, que ya llega al `Inspector` como prop.
- Build de tests del host: `cmake -S host -B host/build` + `cmake --build host/build --config Debug`.
  Ejecutar `host\build\Debug\spectra-host-tests.exe`. CMake no está en el PATH: anteponer
  `C:\Program Files\CMake\bin`.
- Baseline del host: **2290 assertions en 497 test cases**.
- Tests de UI: `cd host/data/ui` + `node --test *.test.mjs`. **Pasarle el directorio en vez del glob
  falla.** Baseline: **248 tests en 31 archivos**.
- **Una coma dentro del nombre de un `TEST_CASE` parte el filtro de Catch2**: no usar comas en los
  nombres nuevos.
- Sondas: una cada vez, nunca encadenadas en un solo comando (carrera por el puerto `:9333`). El
  `dev_server` escucha en **`:8765`**; `:9333` es el puerto CDP. Toda sonda arranca su propio
  `dev_server` (regla de s85).
- `tools/debug/negcheck.py <sha> <sonda> [rutas]` para la comprobación en negativo; se niega a
  arrancar si la ruta a retroceder tiene cambios sin commitear.
- **`inspector.js` no es importable con `node --test`**: importa `/vendor/preact.mjs` por URL
  absoluta, que Node resuelve fuera del repo (misma trampa que `plugin_api.js`, s88). Por eso toda la
  lógica de esta fase vive en `multi_edit.mjs` y el pintado lo cubre la sonda.
- Sin colores ni variables CSS nuevas: hay deuda abierta de hexes fuera del sistema de variables y
  este trabajo no la engorda. El marcador de mixto usa `var(--dim)`, que ya existe (`styles.css:4`).
- Comentarios de código en inglés y sin nombres de producto de terceros.
- Commits en inglés, uno por task.

## Decisiones de esta fase (confirmadas por el usuario antes de escribir el plan)

| # | Decisión | Razón |
|---|---|---|
| A | `edit_cues` gana `params_patch` y `params_unset` | Sin ellos la sección de tipo queda fuera del multi-edit, que es donde está el multi-edit cotidiano (nivel, rate, bus de N cues de audio). Un `patch.params` entero copiaría el `file` del ancla a las demás |
| B | Campo mixto: vacío con marcador `—`, y **no comitea** mientras no se toque | Un blur sobre un campo mixto sin tocar no debe escribir nada |
| C | Cabecera del inspector con N seleccionadas: `N cues selected` | La cabecera actual (`número · nombre`) afirmaría que se edita una |
| D | Número por `edit_cue` sobre el ancla; nombre por `edit_cues` restringido al ancla | `Cue::number` es único por show y `edit_cues` lo rechaza por diseño (`bridge_commands.cpp:360`) |
| E | Sección de tipo solo con tipos homogéneos | `desc.properties` es por tipo (`inspector.js:515,536`) |

## Huecos encontrados antes de ejecutar (gap-hunt, 8)

Segunda pasada por escenarios, no por líneas, con el código delante. Los ocho están ya arreglados en
las tasks de abajo; se anotan porque tres de ellos son trampas que este proyecto ya ha pisado.

| # | Hueco | Dónde se arregla |
|---|---|---|
| 1 | El conjunto se buscaba solo en la lista activa, y la cue de un Action Button *owned* no está en ninguna lista: el inspector se habría pintado **entero en blanco** con un botón seleccionado | Task 4 |
| 2 | **Bug preexistente (s92)**: `ColorField` recibe `selectedIds` sin condicionar, así que con un Action Button seleccionado el swatch colorea las cues de la lista y no la del botón | Task 0, commit propio (decisión 17 del spec) |
| 3 | `EditCuesCommand::label()` da `"Edit 1 cues"`, y ese texto es el `title` del botón Undo (`bridge_snapshot.cpp:76` → `app.js:439`): al pasar toda edición por el comando plural, editar una cue mostraría el plural | Task 1 |
| 4 | `showFades` se decidía con el ancla: un conjunto con una cue `control` o un grupo habría ofrecido fades que no les tocan | Task 5 |
| 5 | `edit_cues` es todo o nada y rechaza el lote entero si un id ya no existe (`need_cue_ids:33`), mientras `commit` ignora la respuesta: **fallo total y silencioso**, y con dos paneles no es teórico | Task 4 |
| 6 | El negcheck retrocedía solo `host/data/ui`, pero `dev_server.py` es el sustituto offline del producto y lleva la mitad de la Task 1 — **el defecto exacto de s89** | Task 7 |
| 7 | En el fixture, `c1`, `g1a` y `g1b` comparten `target` (`audio/loop.wav`), `volume` (1.0) y `armed: true`: tres comprobaciones habrían **pasado midiendo nada** | Task 6 |
| 8 | Un campo mixto no puede expresar "vacía esto en todas": la guarda de no-comitear-en-blanco lo impide por diseño. Correcto, pero no estaba escrito | Task 8 |

## Estructura de archivos

| Archivo | Responsabilidad |
|---|---|
| `core/include/spectra/commands.h` | Etiqueta de undo de `EditCuesCommand` en singular cuando es una |
| `core/tests/test_plural_commands.cpp` | El test de esa etiqueta |
| `host/src/bridge_commands.cpp` | `edit_cues` aprende `params_patch` / `params_unset` |
| `host/tests/test_bridge_commands.cpp` | Sus tests |
| `host/data/ui/app.js` | Registra el reportero de fallos del inspector |
| `host/tools/dev_server.py` | Espejo offline de lo anterior, o la sonda mide un decorado |
| `host/data/ui/multi_edit.mjs` **(nuevo)** | Valor común vs mixto, tipo homogéneo, cuerpo de `edit_cues`. Puro |
| `host/data/ui/multi_edit.test.mjs` **(nuevo)** | Sus tests |
| `host/data/ui/inspector.js` | Embudo `commit`, conjunto de cues, estado mixto en los campos |
| `host/data/ui/strings.json` | Cadenas nuevas |
| `host/data/ui/styles.css` | Marcador de mixto |
| `tools/debug/probe_multiedit.py` **(nuevo)** | Sonda CDP offline |
| `documentation/manual/04-working-with-cues.md` | Multi-edit para el usuario |
| `documentation/control-api.md` | `params_patch` / `params_unset` en la referencia del bridge |

---

### Task 0: bug preexistente — el color de un Action Button pinta las cues de la lista

**Files:**
- Modify: `host/data/ui/inspector.js:86-89,502-532`

**El fallo, leído del código y a reproducir antes de tocar nada.** `app.js:857` pasa
`selectedIds=${selectedIds(st)}` al `Inspector` sin condicionar, y el `Inspector` se lo pasa a
`IdentityFields` → `ColorField` (`:112`). Pero cuando hay un Action Button seleccionado, la cue que el
inspector muestra es la del botón (`:504-508`), no la de la lista. `ColorField` hace
`ids = selectedIds.length ? selectedIds : [cue.id]` (`:89`), así que pulsar un swatch **colorea las
cues seleccionadas en la lista y no la que se está viendo**. Viene de la fase 2 (s92-s93) y es
independiente de esta fase: commit propio y antes, por la decisión 17 del spec.

- [ ] **Step 1: Reproducirlo antes de arreglarlo**

Arrancar el `dev_server` y un Chrome contra él, seleccionar una fila de la lista, luego seleccionar un
Action Button que apunte a otra cue, y pulsar un swatch de color. Afirmar en la consola que el POST
que sale lleva el id **de la fila** y no el del botón:

```js
JSON.parse(window.__posts[window.__posts.length - 1].body || "{}").cue_ids
```

Escribir el id observado en el mensaje del commit. Sin esta reproducción el arreglo es una conjetura.

- [ ] **Step 2: Arreglarlo**

En `Inspector`, la prop que baja a `IdentityFields` deja de ser la selección cruda:

```js
  // With an Action Button selected the inspector shows that button's cue, which
  // is not the list selection: colouring must follow what is on screen.
  const colorIds = slot ? [cue.id] : (selectedIds && selectedIds.length ? selectedIds : [cue.id]);
```

y `IdentityFields` / `ColorField` reciben `colorIds` en vez de `selectedIds`. `ColorField` se
simplifica, porque ya no tiene que decidir:

```js
function ColorField({ cue, colorIds }) {
  const set = (color) => postCmd("color_cue", { cue_ids: colorIds, color });
```

- [ ] **Step 3: Verificar el arreglo con el mismo gesto**

Repetir el Step 1. Esperado: el POST lleva ahora el id de la cue del botón. Y sin botón seleccionado,
sigue llevando los ids de la selección de lista.

- [ ] **Step 4: Commit**

```bash
git add host/data/ui/inspector.js
git commit -m "fix(ui): colour follows the cue the inspector is showing"
```

---

### Task 1: `edit_cues` aprende `params_patch` y `params_unset`

**Files:**
- Modify: `host/src/bridge_commands.cpp:332-366`
- Modify: `core/include/spectra/commands.h:150-152`
- Modify: `host/tools/dev_server.py:928-938`
- Test: `host/tests/test_bridge_commands.cpp` (junto a los `edit_cues` existentes, tras la línea 1040)
- Test: `core/tests/test_plural_commands.cpp`

**Interfaces:**
- Consumes: `edit_cues { cue_ids, patch, unset }` de la fase 1.
- Produces: `edit_cues { cue_ids, patch, unset, params_patch, params_unset }`.
  - `params_patch`: objeto. Sus claves se fusionan **dentro** del `params` de cada cue; las que no
    nombra se conservan.
  - `params_unset`: array de nombres de clave a quitar de `params`.
  - Errores nuevos, textuales: `"params_patch must be an object"` y
    `"params and params_patch are exclusive"`. El de tipos mixtos sigue siendo
    `"params patch across mixed cue types"` y ahora cubre también los dos campos nuevos.

- [ ] **Step 1: Escribir los tests que fallan**

Añadir a `host/tests/test_bridge_commands.cpp`, después del `TEST_CASE` de la línea 1040:

```cpp
TEST_CASE("edit_cues params_patch keeps the keys it does not name") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    f.engine.show().find_cue("c1")->params = {{"file", "a.wav"}, {"volume", 0.5}};
    f.engine.show().find_cue("c2")->params = {{"file", "b.wav"}, {"volume", 0.9}};

    CommandResult r = apply_command(f.ctx, {{"cmd", "edit_cues"},
                                            {"cue_ids", {"c1", "c2"}},
                                            {"params_patch", {{"volume", 0.25}}}});
    REQUIRE(r.ok);
    // The point of the whole task: the per-cue key survives the shared edit.
    REQUIRE(f.engine.show().find_cue("c1")->params["file"] == "a.wav");
    REQUIRE(f.engine.show().find_cue("c2")->params["file"] == "b.wav");
    REQUIRE(f.engine.show().find_cue("c1")->params["volume"] == 0.25);
    REQUIRE(f.engine.show().find_cue("c2")->params["volume"] == 0.25);

    REQUIRE(f.engine.undo());   // one entry for the pair
    REQUIRE(f.engine.show().find_cue("c2")->params["volume"] == 0.9);
}

TEST_CASE("edit_cues params_unset removes one key and leaves the rest") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    f.engine.show().find_cue("c1")->params = {{"file", "a.wav"}, {"rate", 2.0}};

    CommandResult r = apply_command(f.ctx, {{"cmd", "edit_cues"},
                                            {"cue_ids", {"c1"}},
                                            {"params_unset", {"rate"}}});
    REQUIRE(r.ok);
    REQUIRE_FALSE(f.engine.show().find_cue("c1")->params.contains("rate"));
    REQUIRE(f.engine.show().find_cue("c1")->params["file"] == "a.wav");
}

TEST_CASE("edit_cues refuses params and params_patch in the same body") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    CommandResult r = apply_command(f.ctx, {{"cmd", "edit_cues"},
                                            {"cue_ids", {"c1"}},
                                            {"patch", {{"params", {{"file", "x.wav"}}}}},
                                            {"params_patch", {{"volume", 0.1}}}});
    REQUIRE_FALSE(r.ok);
    // Rejected for this reason: an unknown command also answers ok == false.
    REQUIRE(r.error == "params and params_patch are exclusive");
}

TEST_CASE("edit_cues refuses a params_patch across different cue types") {
    EngineFixture f;
    Show s = two_cue_show();
    s.lists[0].cues[1].type = "group";
    s.lists[0].cues[1].group_mode = GroupMode::timeline;
    f.engine.load_show(s);

    CommandResult r = apply_command(f.ctx, {{"cmd", "edit_cues"},
                                            {"cue_ids", {"c1", "c2"}},
                                            {"params_patch", {{"volume", 0.1}}}});
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == "params patch across mixed cue types");
}
```

Y en `core/tests/test_plural_commands.cpp`, la etiqueta de undo. A partir de la Task 4 **toda**
edición del inspector pasa por este comando, incluida la de una sola cue, y la etiqueta es el `title`
del botón Undo (`bridge_snapshot.cpp:76` → `app.js:439`):

```cpp
TEST_CASE("EditCuesCommand labels one cue in the singular") {
    Cue a = Cue::make("1", "audio"); a.id = "c1";
    Cue b = a; b.pre_wait = Ms{500};
    EditCuesCommand one({{a, b}});
    REQUIRE(one.label() == "Edit cue 1");

    Cue c = Cue::make("2", "audio"); c.id = "c2";
    Cue d = c; d.pre_wait = Ms{500};
    EditCuesCommand two({{a, b}, {c, d}});
    REQUIRE(two.label() == "Edit 2 cues");
}
```

- [ ] **Step 2: Ejecutar los tests y verlos fallar**

```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe "edit_cues params_patch keeps the keys it does not name"
"C:\Program Files\CMake\bin\cmake.exe" --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe "EditCuesCommand labels one cue in the singular"
```

Esperado: FAIL. El primero falla en `params["file"] == "a.wav"` porque hoy `params_patch` se ignora y
`volume` no cambia; el de exclusión falla porque `r.ok` es hoy `true`; el de la etiqueta falla con
`"Edit 1 cues" != "Edit cue 1"`.

- [ ] **Step 3: Implementar en el bridge**

En `host/src/bridge_commands.cpp`, dentro de `if (cmd == "edit_cues")`, sustituir el bloque de
validación de `params` (hoy líneas 341-346) por:

```cpp
            const nlohmann::json params_patch =
                body.value("params_patch", nlohmann::json::object());
            if (!params_patch.is_object()) return {false, "params_patch must be an object"};
            const bool has_params_unset =
                body.contains("params_unset") && body["params_unset"].is_array();

            // Whole-params and per-key params in one body would both write the
            // same section with no defined order between them.
            if (patch.contains("params") && (!params_patch.empty() || has_params_unset))
                return {false, "params and params_patch are exclusive"};

            // params is an opaque per-type section: one body applied across
            // mixed types leaves cues no cue-type knows how to read.
            if (patch.contains("params") || !params_patch.empty() || has_params_unset) {
                const std::string t = engine.show().find_cue((*ids)[0])->type;
                for (const auto& id : *ids)
                    if (engine.show().find_cue(id)->type != t)
                        return {false, "params patch across mixed cue types"};
            }
```

Y en el bucle por cue, justo después del bucle de `unset` (hoy líneas 353-354) y **antes** de
`spectra::Cue after = spectra::cue_from_json(j);`, insertar:

```cpp
                // Per-key merge inside params: what commitParam does for one cue
                // in the panel, so a shared edit cannot copy the anchor's file
                // path over every other cue in the block.
                if (!params_patch.empty() || has_params_unset) {
                    nlohmann::json p = j.value("params", nlohmann::json::object());
                    if (!p.is_object()) p = nlohmann::json::object();
                    for (auto it = params_patch.begin(); it != params_patch.end(); ++it)
                        p[it.key()] = it.value();
                    if (has_params_unset)
                        for (const auto& k : body["params_unset"])
                            p.erase(k.get<std::string>());
                    j["params"] = std::move(p);
                }
```

- [ ] **Step 3b: Arreglar la etiqueta de undo**

En `core/include/spectra/commands.h:150-152`:

```cpp
    std::string label() const override {
        // Every inspector edit goes through this command now, one cue included.
        if (pairs_.size() == 1) return "Edit cue " + pairs_[0].second.number.str();
        return "Edit " + std::to_string(pairs_.size()) + " cues";
    }
```

- [ ] **Step 4: Ejecutar los tests y verlos pasar**

```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe
"C:\Program Files\CMake\bin\cmake.exe" --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe
```

Esperado: PASS, con el host por encima de la baseline de 2290/497 y el core por encima de 949/255.

- [ ] **Step 5: Espejar en `dev_server.py`**

En `host/tools/dev_server.py`, sustituir la rama `edit_cues` (líneas 928-938) por:

```python
            elif cmd.get("cmd") == "edit_cues":
                patch = cmd.get("patch") or {}
                unset = cmd.get("unset") or []
                params_patch = cmd.get("params_patch") or {}
                params_unset = cmd.get("params_unset") or []
                if "params" in patch and (params_patch or params_unset):
                    resp["ok"] = False
                    resp["error"] = "params and params_patch are exclusive"
                else:
                    for cid in _normalize_ids(cmd.get("cue_ids", [])):
                        c = _find_cue(_active_cues(), cid)
                        if c is None:
                            continue
                        c.update(patch)
                        for k in unset:
                            c.pop(k, None)
                        if params_patch or params_unset:
                            p = dict(c.get("params") or {})
                            p.update(params_patch)
                            for k in params_unset:
                                p.pop(k, None)
                            c["params"] = p
                    GENERATION += 1
```

- [ ] **Step 6: Commit**

```bash
git add host/src/bridge_commands.cpp host/tests/test_bridge_commands.cpp host/tools/dev_server.py \
        core/include/spectra/commands.h core/tests/test_plural_commands.cpp
git commit -m "feat(bridge): edit_cues merges params per key"
```

---

### Task 2: `multi_edit.mjs` — valor común, mixto y cuerpo del comando

**Files:**
- Create: `host/data/ui/multi_edit.mjs`
- Test: `host/data/ui/multi_edit.test.mjs`

**Interfaces:**
- Produces:
  - `MIXED` — sentinela exportada (`Symbol`), lo que devuelve una lectura sin valor común.
  - `commonValue(values)` → el valor si todos son iguales, `MIXED` si no. Array vacío → `undefined`.
    Compara por `JSON.stringify` para que dos objetos de fade iguales cuenten como iguales.
  - `commonOf(cues, get)` → `commonValue(cues.map(get))`.
  - `commonParam(cues, key)` → `commonOf(cues, (c) => (c.params || {})[key])`.
  - `homogeneousType(cues)` → el `type` si todas coinciden, `null` si no. `[]` → `null`.
  - `isMixed(v)` → `v === MIXED`.
  - `editBody(ids, { patch, unset, paramsPatch, paramsUnset })` → cuerpo de `edit_cues`, omitiendo
    las claves vacías. `cue_ids` siempre presente.

- [ ] **Step 1: Escribir los tests que fallan**

Crear `host/data/ui/multi_edit.test.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { MIXED, isMixed, commonValue, commonOf, commonParam,
         homogeneousType, editBody } from "./multi_edit.mjs";

const CUES = [
  { id: "c1", type: "audio", pre_wait_ms: 500, params: { file: "a.wav", volume: 0.5 } },
  { id: "c2", type: "audio", pre_wait_ms: 500, params: { file: "b.wav", volume: 0.5 } },
];

test("one value shared by all is the common value", () => {
  assert.equal(commonValue([3, 3, 3]), 3);
});

test("differing values read as mixed", () => {
  assert.equal(commonValue([3, 4]), MIXED);
  assert.ok(isMixed(commonValue([3, 4])));
});

test("no values at all is undefined and not mixed", () => {
  assert.equal(commonValue([]), undefined);
  assert.equal(isMixed(commonValue([])), false);
});

test("equal objects count as equal", () => {
  assert.deepEqual(commonValue([{ duration_ms: 200 }, { duration_ms: 200 }]), { duration_ms: 200 });
  assert.equal(commonValue([{ duration_ms: 200 }, { duration_ms: 300 }]), MIXED);
});

test("undefined on one side is a difference and not a coincidence", () => {
  // A cue with no fade and a cue with a fade must not read as agreeing.
  assert.equal(commonValue([undefined, { duration_ms: 200 }]), MIXED);
});

test("commonOf reads a top-level field across the set", () => {
  assert.equal(commonOf(CUES, (c) => c.pre_wait_ms), 500);
  assert.equal(commonOf(CUES, (c) => c.id), MIXED);
});

test("commonParam reads inside params and survives a cue with none", () => {
  assert.equal(commonParam(CUES, "volume"), 0.5);
  assert.equal(commonParam(CUES, "file"), MIXED);
  assert.equal(commonParam([{ id: "x" }], "volume"), undefined);
});

test("homogeneousType answers only when every cue agrees", () => {
  assert.equal(homogeneousType(CUES), "audio");
  assert.equal(homogeneousType([...CUES, { id: "c3", type: "video" }]), null);
  assert.equal(homogeneousType([]), null);
});

test("editBody carries only the sections it was given", () => {
  assert.deepEqual(editBody(["c1", "c2"], { patch: { pre_wait_ms: 0 } }),
                   { cue_ids: ["c1", "c2"], patch: { pre_wait_ms: 0 } });
});

test("editBody names the keys to delete", () => {
  assert.deepEqual(editBody(["c1"], { unset: ["duration_ms"] }),
                   { cue_ids: ["c1"], unset: ["duration_ms"] });
});

test("editBody passes a params merge through untouched", () => {
  assert.deepEqual(editBody(["c1"], { paramsPatch: { volume: 0.2 }, paramsUnset: ["rate"] }),
                   { cue_ids: ["c1"], params_patch: { volume: 0.2 }, params_unset: ["rate"] });
});

test("editBody with nothing to say still names the cues", () => {
  assert.deepEqual(editBody(["c1"], {}), { cue_ids: ["c1"] });
});
```

- [ ] **Step 2: Ejecutar los tests y verlos fallar**

```
cd host/data/ui && node --test multi_edit.test.mjs
```

Esperado: FAIL, `Cannot find module ... multi_edit.mjs`.

- [ ] **Step 3: Implementar el módulo**

Crear `host/data/ui/multi_edit.mjs`:

```js
// SPDX-License-Identifier: GPL-3.0
// Pure multi-edit model: no Preact, no DOM, no knowledge of the panel state.
// The caller passes the cue objects it already holds; this file only decides
// what a set of cues agrees on and what the plural command body looks like.

export const MIXED = Symbol("mixed");

export function isMixed(v) { return v === MIXED; }

// Equality by serialisation: fades, sends and osc args are plain objects and
// arrays, and two equal ones must read as agreeing. undefined serialises to
// undefined, so a cue without the field never matches a cue with it.
function same(a, b) { return JSON.stringify(a) === JSON.stringify(b); }

export function commonValue(values) {
  if (values.length === 0) return undefined;
  const first = values[0];
  return values.every((v) => same(v, first)) ? first : MIXED;
}

export function commonOf(cues, get) {
  return commonValue(cues.map(get));
}

export function commonParam(cues, key) {
  return commonOf(cues, (c) => (c.params || {})[key]);
}

export function homogeneousType(cues) {
  if (cues.length === 0) return null;
  const t = cues[0].type;
  return cues.every((c) => c.type === t) ? t : null;
}

// The body of edit_cues. Sections it was not given are omitted rather than sent
// empty: the host reads "contains" to decide whether params is being touched at
// all, and an empty params_patch would still be a params edit for that check.
export function editBody(ids, { patch, unset, paramsPatch, paramsUnset } = {}) {
  const body = { cue_ids: ids };
  if (patch && Object.keys(patch).length) body.patch = patch;
  if (unset && unset.length) body.unset = unset;
  if (paramsPatch && Object.keys(paramsPatch).length) body.params_patch = paramsPatch;
  if (paramsUnset && paramsUnset.length) body.params_unset = paramsUnset;
  return body;
}
```

- [ ] **Step 4: Ejecutar los tests y verlos pasar**

```
cd host/data/ui && node --test multi_edit.test.mjs
```

Esperado: PASS, 12 tests. Después, la suite entera: `node --test *.test.mjs` → **260 en 32 archivos**.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/multi_edit.mjs host/data/ui/multi_edit.test.mjs
git commit -m "feat(ui): pure model for common and mixed field values"
```

---

### Task 3: canalizar por `commit` los 7 sitios que lo saltan

**Files:**
- Modify: `host/data/ui/inspector.js:37-42,122-128,132-162,312-321,489-500`

**Interfaces:**
- Produces:
  - `commit(cue, patch, unset)` — `unset` es un array de claves de primer nivel a quitar; por defecto
    vacío. Sigue posteando `edit_cue`.
  - `commitParams(cue, obj)` — fusiona `obj` dentro de `cue.params`. Sustituye a `commitParam`.

**Refactor sin cambio de comportamiento.** `inspector.js` no es testeable con `node --test` (ver
Global Constraints), así que la red aquí es que el comando que sale por el cable sea el mismo: cada
sitio migrado sigue produciendo un `edit_cue` con la cue entera. El cambio de verdad es la Task 4.

- [ ] **Step 1: Reescribir el embudo**

Sustituir `inspector.js:37-42` por:

```js
// The single funnel every field edit goes through. unset names top-level keys
// to remove: an absent key is how the model says "no duration of its own", and
// a merge cannot express a deletion.
function commit(cue, patch, unset = []) {
  const next = { ...cue, ...patch };
  for (const k of unset) delete next[k];
  postCmd("edit_cue", { cue: next });
}
function commitParams(cue, obj) {
  commit(cue, { params: { ...cue.params, ...obj } });
}
```

- [ ] **Step 2: Migrar los 7 sitios**

Cada uno pierde su `postCmd("edit_cue", ...)` y su copia manual de la cue:

1. Duración en `TimingFields` (hoy 124-128):

```js
      onCommit=${(ms) => ms == null ? commit(cue, {}, ["duration_ms"])
                                    : commit(cue, { duration_ms: ms })} /></label>
```

2. Fade-in en `TimingFields` (hoy 135-142):

```js
        onCommit=${(ms) => (ms != null && ms > 0)
          ? commit(cue, { fade_in: { duration_ms: ms,
              ...(cue.fade_in?.curve ? { curve: cue.fade_in.curve } : {}) } })
          : commit(cue, {}, ["fade_in"])} /></label>
```

3. Curva de fade-in (hoy 146-147):

```js
          onChange=${(shape) => commit(cue, {
            fade_in: { duration_ms: cue.fade_in.duration_ms, curve: shape } })} /></label>
```

4. Fade-out (hoy 150-157), idéntico al 2 con `fade_out`:

```js
        onCommit=${(ms) => (ms != null && ms > 0)
          ? commit(cue, { fade_out: { duration_ms: ms,
              ...(cue.fade_out?.curve ? { curve: cue.fade_out.curve } : {}) } })
          : commit(cue, {}, ["fade_out"])} /></label>
```

5. Curva de fade-out (hoy 161-162):

```js
          onChange=${(shape) => commit(cue, {
            fade_out: { duration_ms: cue.fade_out.duration_ms, curve: shape } })} /></label>
```

6. `case "duration"` en `TypeField` (hoy 317-321):

```js
        onCommit=${(ms) => ms == null ? commit(cue, {}, ["duration_ms"])
                                      : commit(cue, { duration_ms: ms })} /></label>`;
```

7. `MediaOutField` (hoy 495-499):

```js
    valueMs=${out} onCommit=${(ms) => {
      if (ms == null) return;
      const dur = Math.max(100, Math.round((ms - mediaIn) / rate));
      commit(cue, { duration_ms: dur });
    }} /></label>`;
```

Y en `TypeField`, la línea 241 pasa de `commitParam(cue, prop.key, v)` a
`commitParams(cue, { [prop.key]: v })`.

- [ ] **Step 3: Verificar que no queda ningún `edit_cue` fuera del embudo**

```
cd host/data/ui && grep -n "edit_cue" inspector.js
```

Esperado: **una sola línea de código**, la del `postCmd` dentro de `commit`. Cualquier otra
aparición debe ser un comentario.

- [ ] **Step 4: Ejecutar la suite de UI**

```
cd host/data/ui && node --test *.test.mjs
```

Esperado: PASS, **260 en 32 archivos**, sin cambio respecto a la Task 2 (este refactor no toca
módulos puros).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/inspector.js
git commit -m "refactor(ui): every inspector edit goes through commit"
```

---

### Task 4: `commit` pasa a plural y el inspector conoce el conjunto

**Files:**
- Modify: `host/data/ui/inspector.js:19-42,86-114,502-553`
- Modify: `host/data/ui/strings.json`

**Interfaces:**
- Consumes: `editBody`, `homogeneousType` de `multi_edit.mjs`; la prop `selectedIds` que
  `app.js:857` ya pasa.
- Produces: dentro de `inspector.js`, un estado de módulo `TARGETS` (array de ids) que `commit` usa
  como destino, puesto una vez por render desde `Inspector`.

`commit` se llama desde componentes que solo tienen la cue del ancla, así que pasarles el conjunto
por props obligaría a tocar la firma de los diez componentes de campo. El conjunto se guarda en el
módulo, como ya se hace con `S` (`inspector.js:19`), y se reescribe en cada render antes de pintar.

- [ ] **Step 1: Cadenas nuevas**

Añadir a `host/data/ui/strings.json`, junto a `no_selection` (línea 69):

```json
  "insp_multi": "{n} cues selected",
  "insp_mixed": "—",
  "insp_mixed_title": "Values differ across the selected cues",
  "insp_type_mixed": "Different cue types selected",
  "edit_failed": "The edit was rejected. A selected cue may no longer exist.",
```

- [ ] **Step 2: `commit` manda `edit_cues`**

Sustituir el embudo de la Task 3 por:

```js
// Ids the funnel writes to: the whole selected set, or just the anchor when the
// field is per-cue. Module state and not a prop, because commit is called from
// ten field components that only ever hold the anchor cue.
let TARGETS = [];
function setTargets(ids) { TARGETS = ids; }

// edit_cues is all-or-nothing and refuses the whole batch if one id is already
// gone (need_cue_ids), which is exactly what the other panel deleting a cue
// looks like. Without this the edit would fail in total silence.
let NOTIFY = () => {};
export function setNotifier(fn) { NOTIFY = fn; }

async function send(ids, sections) {
  const r = await postCmd("edit_cues", editBody(ids, sections));
  if (!r.ok) NOTIFY(S.edit_failed || "Edit failed", "error");
  return r;
}

function commit(cue, patch, unset = []) {
  send(TARGETS.length ? TARGETS : [cue.id], { patch, unset });
}
function commitParams(cue, obj) {
  send(TARGETS.length ? TARGETS : [cue.id], { paramsPatch: obj });
}
// Number is unique per show, so it stays a one-cue edit: edit_cues rejects it
// outright and edit_cue is where the duplicate check lives.
function commitNumber(cue, number) {
  postCmd("edit_cue", { cue: { ...cue, number } });
}
```

Y en el import de la cabecera del archivo:

```js
import { isMixed, commonOf, commonParam, homogeneousType, editBody } from "/multi_edit.mjs";
```

- [ ] **Step 3: Número y nombre al ancla**

En `IdentityFields`, el número pasa por `commitNumber` y el nombre se queda en el ancla enviando el
conjunto de un elemento:

```js
    <label>${S.f_number}<${Field} id=${cue.id + ":number"} value=${cue.number}
      onCommit=${(v) => commitNumber(cue, v)} /></label>
    <label>${S.f_name}<${Field} id=${cue.id + ":name"} value=${cue.name}
      onCommit=${(v) => send([cue.id], { patch: { name: v } })} /></label>
```

- [ ] **Step 4: El `Inspector` resuelve el conjunto y la cabecera**

En `Inspector` (hoy 502-553), tras resolver `cue` y antes del `return`:

```js
  // The set only exists for a plain cue selection: with an Action Button
  // selected the inspector is showing that button's cue, not the list's.
  const list = st.show && st.show.lists.find((l) => l.id === st.activeListId);
  const ids = (!slot && selectedIds && selectedIds.length > 1) ? selectedIds : [cue.id];
  // Fall back to the cue in hand: a button's owned cue lives in no list at all,
  // so a lookup restricted to the active list would come back empty and blank
  // out every field on screen.
  const found = ids.map((id) => (list ? findCue(list.cues, id) : null)).filter(Boolean);
  const cues = found.length ? found : [cue];
  setTargets(cues.map((c) => c.id));
  const multi = cues.length > 1;
  const commonType = homogeneousType(cues);
```

La cabecera y la condición de la sección de tipo pasan a:

```js
    <div class="insp-header">${multi
      ? (S.insp_multi || "{n} cues selected").replace("{n}", cues.length)
      : cue.number + " · " + (cue.name || cue.type)}</div>
```

```js
    ${!isGroup && desc && commonType ? html`<${Section} id="type" title=${cue.type}
```

Y, cuando hay varias cues de tipos distintos, en lugar de la sección se pinta el motivo:

```js
    ${multi && !commonType ? html`<div class="insp-type-mixed">${S.insp_type_mixed}</div>` : null}
```

- [ ] **Step 5: Enganchar el aviso de fallo y comprobar el color**

En `app.js`, junto a `setInspectorStrings(S)` (`:1133`), registrar el reportero:

```js
  setInspectorNotifier((msg, sev) => store.setNotice(msg, sev));
```

con `setNotifier as setInspectorNotifier` añadido al import de `/inspector.js` (`app.js:6`). Es la
misma superficie que ya usan los errores de importación de media (`inspector.js:308`).

`ColorField` no cambia en esta task: la Task 0 ya le dio `colorIds`, que es el conjunto correcto en
los dos casos (con y sin Action Button). Verificar por lectura que `colorIds` sigue calculándose
antes del `return` del `Inspector` y que no se ha reintroducido `selectedIds` en su lugar.

- [ ] **Step 6: Comprobar la suite de UI**

```
cd host/data/ui && node --test *.test.mjs
```

Esperado: PASS, **260 en 32 archivos**.

- [ ] **Step 7: Commit**

```bash
git add host/data/ui/inspector.js host/data/ui/strings.json host/data/ui/app.js
git commit -m "feat(ui): the inspector edits the whole selected set"
```

---

### Task 5: estado mixto en los campos

**Files:**
- Modify: `host/data/ui/inspector.js:46-53,62-65,104-211,237-482`
- Modify: `host/data/ui/styles.css` (junto a `.insp-fields`, línea 175)

**Interfaces:**
- Consumes: `MIXED`, `isMixed`, `commonOf`, `commonParam` de `multi_edit.mjs`; `setTargets` y `cues`
  de la Task 4.
- Produces: `Field` y `TimeField` ganan la prop `mixed`; `mixedProps(v)` como helper local.

**Regla de commit de un campo mixto** (decisión B): un campo mixto arranca vacío y **no comitea
mientras siga vacío**. Sin esa guarda, pinchar en el campo y salir escribiría `""` — y en pre-wait,
`parseTime("")` es `null`, que el sitio convierte en `0`: borrar el pre-wait de N cues sin haber
tecleado nada.

- [ ] **Step 1: `Field` y `TimeField` aprenden mixto**

```js
function Field({ id, value, onCommit, type = "text", extra, mixed }) {
  const ex = extra || {};   // a null extra (descriptor with no constraints) must not throw
  return html`<input key=${id + ":" + String(mixed ? "~" : value)} type=${type}
    class=${mixed ? "mixed" : null}
    placeholder=${mixed ? (S.insp_mixed || "—") : null}
    title=${mixed ? S.insp_mixed_title : null}
    defaultValue=${mixed || value == null ? "" : value}
    min=${ex.min} max=${ex.max} step="any"
    onBlur=${(e) => {
      // An untouched mixed field must write nothing: blurring it would
      // otherwise clear the value on every cue in the set.
      if (mixed && e.target.value === "") return;
      onCommit(e.target.value);
    }}
    onKeyDown=${(e) => { if (e.key === "Enter") e.target.blur(); }} />`;
}
```

```js
function TimeField({ id, valueMs, onCommit, mixed }) {
  return html`<${Field} id=${id} value=${formatMs(valueMs)} mixed=${mixed}
    onCommit=${(v) => onCommit(parseTime(v))} />`;
}
```

- [ ] **Step 2: `TimingFields` lee del conjunto**

`TimingFields` pasa a recibir `cues` y a derivar cada valor. La forma, repetida por campo:

```js
function TimingFields({ cue, cues }) {
  // Every cue in the set has to admit fades, not just the anchor: a set holding
  // a group or a control cue would otherwise be offered fields that do not
  // apply to all of them, and the shared commit would write them anyway.
  const showFades = cues.every(
    (c) => (!c.group_mode || c.group_mode === "none") && c.type !== "control");
  const pre = commonOf(cues, (c) => c.pre_wait_ms);
  const dur = commonOf(cues, (c) => c.duration_ms);
  const post = commonOf(cues, (c) => c.post_wait_ms);
  const fin = commonOf(cues, (c) => c.fade_in);
  const fout = commonOf(cues, (c) => c.fade_out);
  return html`<div class="insp-fields">
    <label>${S.f_prewait}<${TimeField} id=${cue.id + ":pre"}
      valueMs=${isMixed(pre) ? null : pre} mixed=${isMixed(pre)}
      onCommit=${(ms) => commit(cue, { pre_wait_ms: ms == null ? 0 : ms })} /></label>
```

Los demás campos siguen el mismo patrón: `valueMs=${isMixed(x) ? null : x}` y `mixed=${isMixed(x)}`.
Las dos curvas de fade solo se pintan cuando `fin` / `fout` **no** son mixtos y tienen duración > 0:
una curva mixta sobre duraciones distintas no tiene valor que enseñar.

- [ ] **Step 3: `BehaviorFields` lee del conjunto**

Los `Dropdown` en mixto reciben `value=${undefined}` y `placeholder=${S.insp_mixed}`: `Dropdown` ya
pinta el placeholder cuando ningún `option.value` coincide (`dropdown.js:49-52`), así que no hay que
tocarlo.

```js
function BehaviorFields({ cue, cues, st }) {
  const next = commonOf(cues, (c) => c.next_action);
  const rt = commonOf(cues, (c) => c.retrigger || "restart");
  const armed = commonOf(cues, (c) => c.armed !== false);
  return html`<div class="insp-fields">
    <label>${S.f_next}<${Dropdown} id=${cue.id + ":next"}
      value=${isMixed(next) ? undefined : next} placeholder=${S.insp_mixed}
      options=${["do_nothing", "trigger_after_postwait", "trigger_after_end"].map((v) =>
        ({ value: v, label: S["na_" + v] || v.replaceAll("_", " ") }))}
      onChange=${(v) => commit(cue, { next_action: v })} /></label>
    <label>${S.f_retrigger}<${Dropdown} id=${cue.id + ":retrigger"}
      value=${isMixed(rt) ? undefined : rt} placeholder=${S.insp_mixed}
      options=${["restart", "new_instance", "ignore"].map((v) =>
        ({ value: v, label: S["rt_" + v] || v }))}
      onChange=${(v) => commit(cue, { retrigger: v })} /></label>
    <label>${S.f_armed}<input type="checkbox" checked=${armed === true}
      ref=${(el) => { if (el) el.indeterminate = isMixed(armed); }}
      onChange=${(e) => commit(cue, { armed: e.target.checked })} /></label>
```

El `indeterminate` se pone por `ref` y no por prop: es una propiedad del DOM sin atributo
equivalente, y fiarlo a que Preact la asigne sería una suposición que ningún test de este proyecto
cubre.

`ChokeField`, `group_mode` y los dos checkbox de playlist siguen el mismo patrón. `ChokeField` pasa a
recibir `cues` y su valor mixto es `isMixed(commonOf(cues, (c) => c.choke_group || 0))`.
`group_mode` y los de playlist se pintan igual que hoy, condicionados a la cue del ancla.

- [ ] **Step 4: `TypeField` lee del conjunto**

`TypeField` recibe `cues` y su `value` pasa a derivarse:

```js
function TypeField({ cue, cues, prop, buses, st, store }) {
  // Conventions: kind "file" on key "file" and kind "cue" both edit cue.target.
  const isTarget = prop.key === "file" || prop.kind === "cue";
  const value = isTarget ? commonOf(cues, (c) => c.target) : commonParam(cues, prop.key);
  const mixed = isMixed(value);
  const set = (v) => isTarget ? commit(cue, { target: v }) : commitParams(cue, { [prop.key]: v });
```

Por `kind`:

- `number` y `string` y `file`: `value=${mixed ? null : value}` y `mixed=${mixed}`. En `number`, el
  `clamp(num(v, value))` pasa a `clamp(num(v, 0))` cuando es mixto, porque `value` no es un número.
- `enum` y las siete variantes de `Dropdown` (`cue`, `bus`, `obs_*`, `*_destination`):
  `value=${mixed ? undefined : (value || "")}` y `placeholder=${mixed ? S.insp_mixed : <el de hoy>}`.
  En `enum`, el `value || values[0]` solo se aplica cuando no es mixto.
- `bool`: `checked=${value === true}` más el `ref` de `indeterminate`, igual que `armed`.
- `fader`: el deslizador no puede estar en blanco, así que se queda en la posición del ancla y lo que
  dice mixto es la lectura en dB: `${mixed ? S.insp_mixed : toDb(v)}`. Mover el deslizador comitea a
  todas.
- `duration`: `valueMs` de `commonOf(cues, (c) => c.duration_ms)`, con `mixed`.
- `sends`, `osc_args`, `http_headers`, `midi_messages`, `text`: son editores de estructura, no de un
  valor. Cuando el conjunto no coincide, se pinta el editor del ancla y la **etiqueta** lleva el
  marcador, porque editar cualquier fila sustituye la estructura entera en todas las cues. La forma,
  aplicada a los cinco:

```js
      return html`<label>${prop.label}${mixed ? html`<span class="mixed-tag"
        title=${S.insp_mixed_title}>${S.insp_mixed}</span>` : null}
```

- `default` (kind desconocido): sin cambios, sigue mostrando el JSON del ancla.

`MediaOutField` recibe `cues` y su `out` se calcula sobre el ancla; es mixto si lo es
`commonOf(cues, (c) => c.duration_ms)`.

- [ ] **Step 5: Pasar `cues` desde el `Inspector`**

Las cinco llamadas de `Inspector` (hoy 532, 537, 546, 549 y la de `MediaOutField` en 540) ganan
`cues=${cues}`. `IdentityFields` gana `cues` y su campo de notas lo usa:

```js
    <label>${S.f_notes}<${Field} id=${cue.id + ":notes"}
      value=${isMixed(notes) ? null : notes} mixed=${isMixed(notes)}
      onCommit=${(v) => commit(cue, { notes: v })} /></label>
```

con `const notes = commonOf(cues, (c) => c.notes);` al principio del componente.

- [ ] **Step 6: CSS del marcador**

Añadir a `host/data/ui/styles.css`, junto a `.insp-fields`:

```css
/* Mixed marker: --dim is the variable the inspector already uses for secondary
   text, so this adds no hex outside the variable system. */
.insp-fields input.mixed::placeholder { color: var(--dim); }
.mixed-tag { color: var(--dim); margin-left: 6px; }
.insp-type-mixed { color: var(--dim); margin: 6px 0; }
```

- [ ] **Step 7: Ejecutar la suite de UI**

```
cd host/data/ui && node --test *.test.mjs
```

Esperado: PASS, **260 en 32 archivos**.

- [ ] **Step 8: Commit**

```bash
git add host/data/ui/inspector.js host/data/ui/styles.css
git commit -m "feat(ui): inspector fields say when the selected cues disagree"
```

---

### Task 6: sonda CDP `probe_multiedit.py`

**Files:**
- Create: `tools/debug/probe_multiedit.py`

**Interfaces:**
- Consumes: `tools/debug/probe.py` como referencia de arranque (arranca su propio `dev_server` en
  `:8765`, Chrome headless en `:9333` con `--window-size 1400,1400`).

**Trampas a respetar, todas verificadas en sesiones anteriores** y anotadas en la cabecera del
archivo:

- El valor de `Runtime.evaluate` llega en `msg.result.result.value`; usar `awaitPromise:true` +
  `returnByValue:true`, y `timeout: 8000`.
- Toda lectura de `window.__loQueSea` con `|| 0` o `|| ""`: sin valor por defecto, la comprobación en
  negativo muere con `TypeError` en vez de listar los FAIL.
- **Behavior arranca plegada** (`layout.mjs:13`): desplegar la sección antes de tocar sus campos, y
  **afirmar `document.activeElement`** tras cada `focus()`.
- Afirmar **estado que solo el producto puede haber puesto**, nunca un global del propio fixture.
- Afirmar el **valor exacto** de una propiedad computada, no su mera presencia.

**Preparación obligatoria del fixture, y la razón.** Las tres cues de audio del `dev_server`
(`c1`, `g1a`, `g1b`) comparten `target` (`audio/loop.wav`), `volume` (1.0) y `armed: true`
(`dev_server.py:392-414`). Afirmar sobre ese estado que "cada cue conservó su `file`" o que "el
checkbox está indeterminado" **pasa midiendo nada**. Antes de medir, la sonda diferencia por
`edit_cue` singular:

```python
# Distinct params per cue, or check 11 asserts that three identical values
# stayed identical -- which the old code passes too.
POST("edit_cue", {"cue": {**cue_of("g1a"), "params": {**params_of("g1a"), "file": "a.wav"}}})
POST("edit_cue", {"cue": {**cue_of("g1b"), "params": {**params_of("g1b"), "file": "b.wav"}}})
POST("edit_cue", {"cue": {**cue_of("g1b"), "armed": False}})
```

y **afirma que la diferencia existe** (comprobación 0) antes de seguir: si `file` de `g1a` y `g1b`
sale igual tras la preparación, la sonda para y lo dice, en vez de dar verdes que no significan nada.

Las 15 comprobaciones:

| # | Qué afirma |
|---|---|
| 0 | La preparación funcionó: `g1a.params.file != g1b.params.file` y `g1b.armed == false`. Sin esto, 9, 10 y 11 no miden nada |
| 1 | Con una sola cue seleccionada, la cabecera sigue siendo `número · nombre` |
| 2 | Con tres seleccionadas, la cabecera dice exactamente `3 cues selected` |
| 3 | Un campo con el mismo valor en las tres enseña ese valor y **no** el marcador (`placeholder` vacío) |
| 4 | Un campo con valores distintos enseña `value === ""` y `placeholder === "—"` |
| 5 | Escribir en el campo mixto de pre-wait y salir manda **un solo** `edit_cues` con los tres ids |
| 6 | Tras ese comando, las tres cues del snapshot tienen el pre-wait nuevo |
| 7 | Enfocar el campo mixto y salir **sin escribir** no manda ningún comando (contador de POST igual) |
| 8 | El `Dropdown` de Continue en mixto pinta el marcador; elegir una opción la aplica a las tres |
| 9 | El checkbox de Armed en mixto tiene `indeterminate === true` |
| 10 | Editar un parámetro de tipo manda `params_patch` y **no** `patch.params` (leído del cuerpo POST) |
| 11 | Tras ese comando, el `file` de cada cue **sigue siendo el suyo** — el corazón de la Task 1 |
| 12 | Con tipos distintos seleccionados no hay sección de tipo y sí el aviso `insp-type-mixed` |
| 13 | El número editado con tres seleccionadas manda `edit_cue` y cambia **solo** el ancla |
| 14 | Deshacer una vez revierte la edición de las tres |

- [ ] **Step 1: Escribir la sonda**

Copiar la estructura de arranque de `tools/debug/probe_multiselect.py` (fase 2), que ya arranca su
`dev_server`, abre Chrome contra `:9333` y espera a `.transport .go`. Instrumentar los POST
interceptando `window.fetch` en la página para acumular los cuerpos:

```python
INSTRUMENT = """
window.__posts = [];
const _f = window.fetch;
window.fetch = function (url, opts) {
  if (opts && opts.method === "POST" && String(url).indexOf("/api/cmd") >= 0) {
    try { window.__posts.push(JSON.parse(opts.body)); } catch (e) { window.__posts.push({}); }
  }
  return _f.apply(this, arguments);
};
"""
```

Toda lectura posterior con valor por defecto: `(window.__posts || []).length`.

- [ ] **Step 2: Ejecutarla**

```
python tools/debug/probe_multiedit.py
```

Esperado: 15/15. Si alguna falla, arreglar el producto o la sonda según lo que diga el fallo, no
según cuál sea más fácil.

- [ ] **Step 3: Commit**

```bash
git add tools/debug/probe_multiedit.py
git commit -m "test(probe): multi-cue inspector probe"
```

---

### Task 7: comprobación en negativo y baselines

**Files:** ninguno nuevo. Esta task es verificación.

- [ ] **Step 1: Comprobación en negativo**

Con el árbol limpio (`negcheck` se niega a arrancar si no lo está), retroceder el panel al commit
anterior a la Task 4:

```
python tools/debug/negcheck.py <sha-antes-de-la-task-4> tools/debug/probe_multiedit.py \
  host/data/ui host/tools/dev_server.py
```

**`dev_server.py` entra en las rutas a retroceder, y no es opcional.** Offline es el sustituto del
producto (regla de s89) y lleva la mitad de la Task 1: sin retrocederlo, la comprobación 10 correría
contra un servidor que ya entiende `params_patch` y mediría de menos. Lo que **no** se retrocede es
`host/tools/fixtures/`, que es instrumento de la sonda (trampa de s81).

**Predicción a escribir antes de ejecutar**, y a comparar después: caen las comprobaciones 2, 4, 5,
7, 8, 9, 10, 11, 12 y 13. Deberían sobrevivir la 0 (es la guarda de la propia sonda y no afirma nada
del producto, igual que la de paridad en la sonda de la fase 2), la 1 (cabecera de una sola cue, que
no cambia), la 3 (un valor común se enseñaba igual antes), la 6 y la 14 (`edit_cue` singular sobre el
ancla también las hacía pasar si la sonda no mira los tres ids — si la 6 no cae, **la comprobación
está midiendo de menos** y hay que afirmar las tres cues, no una).

Cualquier comprobación que no caiga y que la predicción decía que caería es una comprobación que pasa
en vacío: arreglarla antes de seguir.

- [ ] **Step 2: Baselines**

```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe
cd host/data/ui && node --test *.test.mjs
```

Anotar los recuentos. Esperado: host por encima de 2290/497 (Task 1 añade 4 test cases); UI **260 en
32 archivos**.

- [ ] **Step 3: Compilar el plugin**

```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```

- [ ] **Step 4: Desplegar dll + UI**

Cerrar OBS antes de copiar (el dll queda bloqueado mientras corre). Copiar
`host/build-plugin/RelWithDebInfo/spectra-obs.dll` a
`%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\` y los archivos de `host/data/ui` a
`...\data\`. **Comprobar la fecha del dll instalado contra la del último commit de C++** antes del
smoke: en s93 el dll instalado era de cuatro días antes y el smoke midió código viejo.

---

### Task 8: documentación

**Files:**
- Modify: `documentation/manual/04-working-with-cues.md`
- Modify: `documentation/control-api.md`

- [ ] **Step 1: Manual**

En `04-working-with-cues.md`, tras la sección del inspector, añadir el multi-edit: qué campos se
editan en bloque, qué significa el guion (`—`) en un campo, que un campo con guion no escribe nada
mientras no se toque, que número y nombre editan solo la cue ancla, y que con tipos distintos no hay
sección de tipo. Verificar cada afirmación contra el código antes de escribirla.

**Dos límites que hay que escribir, porque son consecuencia del diseño y no descuidos:**

1. **Un campo mixto no puede vaciarse en bloque.** La guarda que impide que un blur accidental borre
   el valor de N cues impide también el borrado deliberado: para quitar la duración propia a varias
   cues hay que hacerlo cue a cue. Es el precio de la decisión B y se paga a conciencia.
2. **El fader en mixto se queda en la posición del ancla**, porque un deslizador no puede estar en
   blanco; lo que dice mixto es la lectura en dB. Moverlo aplica el valor a todas.

- [ ] **Step 2: Referencia de la API**

En `documentation/control-api.md`, en la entrada de `edit_cues`, documentar `params_patch` y
`params_unset` con los tres errores textuales de la Task 1, y decir explícitamente que `patch.params`
sustituye la sección entera mientras `params_patch` fusiona por clave.

- [ ] **Step 3: Commit**

```bash
git add documentation/manual/04-working-with-cues.md documentation/control-api.md
git commit -m "docs: multi-cue editing and the params merge"
```

---

## Fuera de alcance de esta fase

- Copiar, cortar, pegar y duplicar: son la fase 4.
- Subir, bajar, indentar y sacar desde la toolbar, que siguen operando sobre el ancla (límite escrito
  al cerrar la fase 2).
- Multi-selección en Action Buttons (fuera de alcance del spec).
- Smoke en vivo: se hace al cerrar la fase, con dos paneles, y no es una task porque depende del
  usuario. La comprobación central es que editar N cues en un panel se refleje en el otro y que el
  undo sea uno solo.
