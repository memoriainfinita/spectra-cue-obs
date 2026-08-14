# Multi-selección fase 4: el portapapeles — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Copiar, cortar, pegar y duplicar cues —una o un bloque— con las referencias resueltas al pegar y un solo undo por operación.

**Architecture:** La re-acuñación (ids nuevos, numeración del lote, remapeo de referencias) vive en un módulo puro nuevo, `cue_clone.mjs`, con tests de Node; `app.js` guarda el portapapeles en `uiState` y traduce las cuatro teclas. El comando `add_cues` de la fase 1 ya existe y devuelve los ids creados; esta fase le añade la validación de números y la revalidación de lo insertado.

**Tech Stack:** C++17 + nlohmann/json + Catch2 en el host; Preact + htm y módulos ES nativos en el panel; `node --test` para los módulos puros; sondas CDP en Python contra `dev_server.py`.

## Global Constraints

- Spec: `docs/superpowers/specs/2026-08-09-spectra-multi-selection-design.md` (v3), decisiones 13, 14,
  15, 19, 20, 22, 23 y 24.
- Fase 1 dejó `AddCuesCommand` y `add_cues { cues, location } → { cue_ids }`, que **rechaza un id que
  ya esté en el show** (`bridge_commands.cpp:312`) y cuyo `cues_removed_on_revert()` ya reporta la
  descendencia (`commands.h`, decisión 23 satisfecha: no hay nada que hacer ahí).
- Fase 3 dejó `multi_edit.mjs`, `edit_cues` con `params_patch`, y el inspector multi-cue.
- Build y tests: host `cmake -S host -B host/build` (baseline **2304 assertions / 501 test cases**);
  core `core/build` (baseline **951 / 256**); UI `cd host/data/ui && node --test *.test.mjs`
  (baseline **260 tests en 32 archivos**). CMake no está en el PATH: anteponer
  `C:\Program Files\CMake\bin`.
- **Sin comas en los nombres de `TEST_CASE`**: parten el filtro de Catch2.
- Sondas: una cada vez (`:9333` es CDP, `:8765` el `dev_server`), cada una arranca su propio servidor.
- `negcheck.py <sha> <sonda> host/data/ui host/tools/dev_server.py` — `dev_server.py` **entra** en las
  rutas a retroceder (es el sustituto offline del producto); `host/tools/fixtures/` **no** (instrumento).
- Comentarios de código en inglés y sin nombres de producto de terceros. Commits en inglés, uno por task.

## Huecos encontrados antes de escribir código (gap-hunt, 6)

| # | Hueco | Dónde se arregla |
|---|---|---|
| 1 | **`add_cues` no valida números.** Valida ids, pero no que `number` sea único, mientras `edit_cue` y `edit_cues` sí lo exigen. Pegar dejaría números duplicados **en silencio** | Task 1 |
| 2 | **`crypto.randomUUID` no existe en el panel de LAN.** Es API de contexto seguro y la LAN se sirve por HTTP plano. Los ids se acuñan con `getRandomValues`, que no lo es y que `api.js:11` ya usa en producción | Task 2 |
| 3 | **La sonda offline no puede responder la decisión 18** (portapapeles del sistema): `127.0.0.1` es un *potentially trustworthy origin* por definición, así que allí `navigator.clipboard` **existe** y una comprobación offline daría un falso positivo sobre la LAN. Va al smoke, y el diseño no depende de ello | Task 5, y anotado en la cabecera de la sonda |
| 4 | **Los hijos de un grupo pegado chocarían de número.** Un grupo con hijos `3.1`/`3.2` pegado junto al original repite esos números. Los hijos se renumeran desde el número **nuevo** del padre, con el mismo esquema que `renumber_children` (`commands.cpp:189`, sufijos de `child_suffix`, `cue_number.cpp:96`) | Task 2 |
| 5 | **La decisión 20 no es entregable como está escrita.** Dice conservar el id muerto de un destino y marcar la cue rota, pero `revalidate_cue` (`engine.cpp:1038`) solo consulta el show para el tipo `control`; para osc/midi/http llama a `type->validate(cue)`, que **no ve el show** y solo exige destino no vacío (`osc_cue.cpp:59`, `midi_cue.cpp:64`). Un id muerto pasaría por bueno. **Corrección: el destino irresoluble se vacía**, con lo que `validate` falla solo y la cue queda rota con el icono y el Log existentes — y un destino vacío no puede mandar nada al aparato equivocado, que es lo que la decisión protege | Task 2, y `add_cues` revalida en la Task 1 |
| 6 | **Nada revalida lo insertado.** `edit_cues` llama a `revalidate_cue` por cue (`bridge_commands.cpp:388`); `add_cues` no, así que una cue pegada rota no se marcaría hasta la siguiente edición | Task 1 |

### Segunda pasada (8 más, tres de ellas hechos falsos de la primera versión de este plan)

| # | Hueco | Dónde se arregla |
|---|---|---|
| 7 | **`for_each_cue` es método de `Show`** (`show.h:190`), no función libre. `spectra::for_each_cue(engine.show(), ...)` no compila | Task 1 |
| 8 | **`EngineSnapshot::broken` es un `std::vector<std::string>`** (`engine.h:44`), no un set: `.count()` no existe | Task 1 |
| 9 | **`collect_cue_ids` está en `bridge_commands.cpp:74`** y toma `(const std::vector<Cue>&, std::vector<std::string>&)`. La línea 43 que citaba la primera versión es el final de `need_cue_ids` | Task 1 |
| 10 | **Faltaba el paso central de la decisión 20: emparejar por nombre.** La regla es id → **nombre** → roto, y pegar en **otra obra** es justo donde ese paso trabaja: allí el bus "FX" existe con otro id. Obliga a un cambio de formato del portapapeles, porque la cue solo guarda el id: hay que llevarse los **nombres** de lo referenciado en el momento de copiar | Tasks 2 y 3 |
| 11 | **Ordenar la copia por `visibleIds` pierde las cues de un grupo plegado**: `indexOf` devuelve −1 y el bloque se copia en un orden que no es el del documento. `allCueIds` (`app.js:975`) recorre en orden de documento incluidos los hijos | Task 3 |
| 12 | **`"warning"` no es una severidad.** `setNotice` (`store.js:48`) solo distingue `error` —que espera a ser descartada— del resto, que se borra a los 3 s. Un aviso de referencia perdida que se evapora es la trampa de s84 | Task 3 |
| 13 | **`makeIdMinter` se quedaba sin probar**, porque los tests inyectan `newId`. Node trae `crypto.getRandomValues` global, y ese es el punto exacto donde el panel de LAN se rompería | Task 2 |
| 14 | **`cutCues` deja el portapapeles cargado aunque se cancele el confirm** de cue sonando. Es el comportamiento defendible, pero sin escribirlo es una sorpresa | Task 3 y documentación |

## Estructura de archivos

| Archivo | Responsabilidad |
|---|---|
| `host/src/bridge_commands.cpp` | `add_cues` valida números y revalida lo insertado |
| `host/tests/test_bridge_commands.cpp` | Sus tests |
| `host/tools/dev_server.py` | Espejo offline |
| `host/data/ui/cue_clone.mjs` **(nuevo)** | Re-acuñación: ids, números del lote, referencias. Puro |
| `host/data/ui/cue_clone.test.mjs` **(nuevo)** | Sus tests |
| `host/data/ui/app.js` | `uiState.clipboard`, los cuatro verbos, las cuatro teclas |
| `host/data/ui/strings.json` | Cadenas nuevas |
| `tools/debug/probe_clipboard.py` **(nuevo)** | Sonda CDP offline |
| `documentation/manual/04-working-with-cues.md`, `documentation/control-api.md` | Documentación |

---

### Task 1: `add_cues` valida números y revalida lo insertado

**Files:**
- Modify: `host/src/bridge_commands.cpp` (rama `add_cues`)
- Modify: `host/tools/dev_server.py` (rama `add_cues`)
- Test: `host/tests/test_bridge_commands.cpp`

**Interfaces:**
- Produces: `add_cues` rechaza con `"cue number missing or already in the show"` si algún `number`
  (de la cue o de cualquier descendiente) ya existe en el show o viene vacío, y llama a
  `revalidate_cue` sobre cada cue insertada y su descendencia.

- [ ] **Step 1: Escribir los tests que fallan**

```cpp
TEST_CASE("add_cues refuses a number already in the show") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    nlohmann::json c = {{"id", "new1"}, {"number", "1"}, {"type", "audio"}};
    CommandResult r = apply_command(f.ctx, {{"cmd", "add_cues"}, {"cues", {c}}});
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == "cue number missing or already in the show");
    REQUIRE(f.engine.show().active_list()->cues.size() == 2);   // nothing inserted
}

TEST_CASE("add_cues refuses a duplicate number among the children it carries") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    nlohmann::json child = {{"id", "k1"}, {"number", "2"}, {"type", "audio"}};
    nlohmann::json grp = {{"id", "gnew"}, {"number", "9"}, {"type", "group"},
                          {"group_mode", "timeline"}, {"children", {child}}};
    CommandResult r = apply_command(f.ctx, {{"cmd", "add_cues"}, {"cues", {grp}}});
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == "cue number missing or already in the show");
}

TEST_CASE("add_cues marks a pasted control cue broken when its target is gone") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    nlohmann::json c = {{"id", "ctl"}, {"number", "9"}, {"type", "control"},
                        {"target", "nothing-here"}};
    CommandResult r = apply_command(f.ctx, {{"cmd", "add_cues"}, {"cues", {c}}});
    REQUIRE(r.ok);
    // Without the revalidate call this stays unflagged until the next edit.
    // broken is a vector, not a set: there is no count().
    const auto broken = f.engine.snapshot().broken;
    REQUIRE(std::find(broken.begin(), broken.end(), "ctl") != broken.end());
}
```

- [ ] **Step 2: Ejecutar y verlos fallar**

```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe "add_cues refuses a number already in the show"
```

Esperado: FAIL, `r.ok` es hoy `true` y la cue entra con el número repetido.

- [ ] **Step 3: Implementar**

En la rama `add_cues`, junto a la comprobación de id que ya existe, recoger los números del show una
vez y comprobar cada cue **y su descendencia**; y tras ejecutar el comando, revalidar:

```cpp
            // Numbers are unique per show and edit_cue enforces that, so paste
            // must not be the one door that lets a duplicate in.
            // for_each_cue is a member of Show, not a free function.
            std::set<std::string> taken;
            engine.show().for_each_cue([&](const spectra::Cue& c) {
                taken.insert(c.number.str());
            });
            std::function<bool(const spectra::Cue&)> numbers_free =
                [&](const spectra::Cue& c) -> bool {
                    if (c.number.str().empty() || !taken.insert(c.number.str()).second)
                        return false;
                    for (const spectra::Cue& ch : c.children)
                        if (!numbers_free(ch)) return false;
                    return true;
                };
```

llamado por cada cue del cuerpo antes de insertar nada (devolviendo
`{false, "cue number missing or already in the show"}`), y después de
`engine.execute_command(...)`:

```cpp
            // Same courtesy edit_cues does: a pasted cue whose target did not
            // travel with it has to show as broken now, not at the next edit.
            for (const spectra::Cue& c : inserted_ids_subtrees) engine.revalidate_cue(c);
```

usando `collect_cue_ids` (`bridge_commands.cpp:74`, firma
`(const std::vector<Cue>&, std::vector<std::string>&)`) sobre las cues que se insertaron, para obtener
la lista de ids incluida la descendencia.

- [ ] **Step 4: Ejecutar y verlos pasar**

```
"C:\Program Files\CMake\bin\cmake.exe" --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe
```

Esperado: PASS, por encima de 2304/501.

- [ ] **Step 5: Espejar en `dev_server.py`**

La rama `add_cues` recoge los números existentes con un recorrido recursivo y rechaza igual, con el
mismo texto de error, antes de insertar nada.

- [ ] **Step 6: Commit**

```bash
git add host/src/bridge_commands.cpp host/tests/test_bridge_commands.cpp host/tools/dev_server.py
git commit -m "feat(bridge): add_cues rejects duplicate numbers and revalidates"
```

---

### Task 2: `cue_clone.mjs` — la re-acuñación

**Files:**
- Create: `host/data/ui/cue_clone.mjs`
- Test: `host/data/ui/cue_clone.test.mjs`

**Interfaces:**
- Produces:
  - `makeIdMinter()` → función `() => "cue-<16 hex>-<n>"`, con la forma que acuña el core
    (`cue.h:45`). Usa `crypto.getRandomValues`, **no** `randomUUID`: esta última es API de contexto
    seguro y el panel de LAN se sirve por HTTP plano, donde no existe.
  - `childSuffix(k, n)` → el sufijo de numeración de hijos, espejo de `child_suffix`
    (`core/src/cue_number.cpp:96`).
  - `maxCueNumber(show)` → mayor parte entera de todos los números del show.
  - `collectRefNames(cues, show, descriptors)` → `{ [id]: name }` para los buses y destinos que el
    bloque referencia. Se llama **al copiar**, no al pegar: la cue solo guarda ids, y el nombre es lo
    único que sobrevive al viaje a otra obra.
  - `cloneBlock(cues, { newId, startNumber, show, descriptors, refNames })` →
    `{ cues, idMap, notes }`. `notes` lista las referencias que no se pudieron conservar, para que la
    llamada pueda avisar.

**Reglas de referencia, una por caso** (decisión 20, con la corrección del hueco 5):

| Referencia | Dentro del bloque | El id existe | No existe, pero hay uno del mismo tipo con el mismo **nombre** | Ninguna |
|---|---|---|---|---|
| `target` de una cue `control` | se remapea a la copia | se conserva | — (las cues se emparejan por id, no por nombre) | **se vacía** → rota por `revalidate_cue` |
| Bus en `params.sends[].bus` | — | se conserva | se remapea a ese id | **al bus por defecto** (`main`, `show.h:14`), que ya es el destino de reasignación del proyecto |
| Destino osc/midi/http en `params.destination` | — | se conserva | se remapea a ese id | **se vacía** → `validate` falla por destino vacío y la cue queda rota |

**El paso por nombre es el que hace útil pegar en otra obra** (decisión 13): allí el bus "FX" existe
con otro id, y sin este paso todos los envíos caerían al bus por defecto. Las cues **no** se emparejan
por nombre: los nombres de cue no son únicos y acertar por casualidad sería peor que quedar roto.

El tipo de cada referencia se descubre por el **descriptor** (`kind` `cue`, `sends`,
`osc_destination`, `midi_destination`, `http_destination`), no por una lista de claves a mano: es como
lo hace el inspector y no se desincroniza al añadir un tipo de cue.

No viajan triggers, feedback ni `ButtonSlot::cue_ref`: se copia la cue, no su cableado externo.

- [ ] **Step 1: Escribir los tests que fallan**

```js
// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { childSuffix, maxCueNumber, cloneBlock,
         collectRefNames, makeIdMinter } from "./cue_clone.mjs";

// A deterministic minter: the ids only have to be new and stable for the test.
const minter = () => { let n = 0; return () => "new-" + (++n); };

const DESCRIPTORS = {
  control: { properties: [{ key: "target_cue", kind: "cue" }] },
  audio: { properties: [{ key: "sends", kind: "sends" }] },
  osc: { properties: [{ key: "destination", kind: "osc_destination" }] },
};

const SHOW = {
  buses: [{ id: "main", name: "Main" }, { id: "fx", name: "FX" }],
  osc_destinations: [{ id: "d1", name: "Lights" }],
  lists: [{ id: "L", cues: [
    { id: "c1", number: "1", type: "audio", children: [] },
    { id: "c9", number: "9", type: "audio", children: [] },
  ] }],
};

test("child suffixes match the numbering the core produces", () => {
  assert.equal(childSuffix(1, 2), "1");
  assert.equal(childSuffix(9, 9), "9");
  assert.equal(childSuffix(10, 12), "11");
  assert.equal(childSuffix(1, 12), "01");
});

test("the batch starts after the highest number in the show", () => {
  assert.equal(maxCueNumber(SHOW), 9);
});

test("every cue in the block gets a fresh id including children", () => {
  const block = [{ id: "g", number: "3", type: "group", group_mode: "timeline",
                   children: [{ id: "g1", number: "3.1", type: "audio", children: [] }] }];
  const out = cloneBlock(block, { newId: minter(), startNumber: 10, show: SHOW,
                                  descriptors: DESCRIPTORS });
  assert.equal(out.cues[0].id, "new-1");
  assert.equal(out.cues[0].children[0].id, "new-2");
  assert.notEqual(out.cues[0].children[0].id, "g1");
});

test("numbers are minted for the batch and children hang off the new parent", () => {
  const block = [
    { id: "g", number: "3", type: "group", group_mode: "timeline",
      children: [{ id: "g1", number: "3.1", type: "audio", children: [] },
                 { id: "g2", number: "3.2", type: "audio", children: [] }] },
    { id: "x", number: "4", type: "audio", children: [] },
  ];
  const out = cloneBlock(block, { newId: minter(), startNumber: 10, show: SHOW,
                                  descriptors: DESCRIPTORS });
  assert.equal(out.cues[0].number, "10");
  // Children renumber off the new parent, or pasting beside the original
  // repeats 3.1 and 3.2 and the show has two cues with one number.
  assert.deepEqual(out.cues[0].children.map((c) => c.number), ["10.1", "10.2"]);
  assert.equal(out.cues[1].number, "11");
});

test("a reference inside the block follows the copy", () => {
  const block = [
    { id: "a", number: "1", type: "audio", children: [] },
    { id: "b", number: "2", type: "control", target: "a", children: [] },
  ];
  const out = cloneBlock(block, { newId: minter(), startNumber: 10, show: SHOW,
                                  descriptors: DESCRIPTORS });
  assert.equal(out.cues[1].target, out.cues[0].id);
  assert.notEqual(out.cues[1].target, "a");
});

test("a reference outside the block is kept when it still exists", () => {
  const block = [{ id: "b", number: "2", type: "control", target: "c1", children: [] }];
  const out = cloneBlock(block, { newId: minter(), startNumber: 10, show: SHOW,
                                  descriptors: DESCRIPTORS });
  assert.equal(out.cues[0].target, "c1");
  assert.deepEqual(out.notes, []);
});

test("a target that no longer exists is cleared so the cue reads as broken", () => {
  const block = [{ id: "b", number: "2", type: "control", target: "ghost", children: [] }];
  const out = cloneBlock(block, { newId: minter(), startNumber: 10, show: SHOW,
                                  descriptors: DESCRIPTORS });
  assert.equal(out.cues[0].target, "");
  assert.equal(out.notes.length, 1);
});

test("a bus that is gone falls back to the default bus", () => {
  const block = [{ id: "a", number: "1", type: "audio", children: [],
                   params: { sends: [{ bus: "ghost", level: 1 }, { bus: "fx", level: 0.5 }] } }];
  const out = cloneBlock(block, { newId: minter(), startNumber: 10, show: SHOW,
                                  descriptors: DESCRIPTORS });
  assert.deepEqual(out.cues[0].params.sends.map((s) => s.bus), ["main", "fx"]);
  assert.equal(out.notes.length, 1);
});

test("a destination that is gone is emptied rather than left pointing nowhere", () => {
  // Emptied, not kept: an id that names nothing still passes the cue-type's
  // validate (it only checks non-empty), so the cue would never read as broken.
  const block = [{ id: "o", number: "2", type: "osc", children: [],
                   params: { destination: "ghost", address: "/go" } }];
  const out = cloneBlock(block, { newId: minter(), startNumber: 10, show: SHOW,
                                  descriptors: DESCRIPTORS });
  assert.equal(out.cues[0].params.destination, "");
  assert.equal(out.notes.length, 1);
});

test("a destination that is still there is kept", () => {
  const block = [{ id: "o", number: "2", type: "osc", children: [],
                   params: { destination: "d1", address: "/go" } }];
  const out = cloneBlock(block, { newId: minter(), startNumber: 10, show: SHOW,
                                  descriptors: DESCRIPTORS });
  assert.equal(out.cues[0].params.destination, "d1");
});

test("a bus that is gone is matched by name in the new show", () => {
  // The point of the name step: pasting into another show, where the bus the
  // block used exists under a different id.
  const other = { buses: [{ id: "bus-77", name: "FX" }, { id: "main", name: "Main" }],
                  osc_destinations: [], lists: [{ id: "L", cues: [] }] };
  const block = [{ id: "a", number: "1", type: "audio", children: [],
                   params: { sends: [{ bus: "fx", level: 0.5 }] } }];
  const out = cloneBlock(block, { newId: minter(), startNumber: 10, show: other,
                                  descriptors: DESCRIPTORS, refNames: { fx: "FX" } });
  assert.equal(out.cues[0].params.sends[0].bus, "bus-77");
  assert.deepEqual(out.notes, []);
});

test("a destination is matched by name too", () => {
  const other = { buses: [{ id: "main", name: "Main" }],
                  osc_destinations: [{ id: "zz", name: "Lights" }],
                  lists: [{ id: "L", cues: [] }] };
  const block = [{ id: "o", number: "2", type: "osc", children: [],
                   params: { destination: "d1", address: "/go" } }];
  const out = cloneBlock(block, { newId: minter(), startNumber: 10, show: other,
                                  descriptors: DESCRIPTORS, refNames: { d1: "Lights" } });
  assert.equal(out.cues[0].params.destination, "zz");
});

test("collectRefNames records the names the ids stand for", () => {
  const block = [{ id: "a", number: "1", type: "audio", children: [],
                   params: { sends: [{ bus: "fx", level: 1 }] } }];
  assert.deepEqual(collectRefNames(block, SHOW, DESCRIPTORS), { fx: "FX" });
});

test("the minter makes distinct ids shaped like the core's", () => {
  // Exercised for real: the tests above inject newId, and this is the one line
  // that would fail on the LAN panel if it ever reached for randomUUID.
  const mint = makeIdMinter();
  const a = mint(), b = mint();
  assert.notEqual(a, b);
  assert.match(a, /^cue-[0-9a-f]{16}-[0-9a-f]+$/);
});

test("the source block is not modified", () => {
  const block = [{ id: "a", number: "1", type: "audio", children: [],
                   params: { sends: [{ bus: "main", level: 1 }] } }];
  const before = JSON.stringify(block);
  cloneBlock(block, { newId: minter(), startNumber: 10, show: SHOW, descriptors: DESCRIPTORS });
  assert.equal(JSON.stringify(block), before);
});
```

- [ ] **Step 2: Ejecutar y verlos fallar**

```
cd host/data/ui && node --test cue_clone.test.mjs
```

Esperado: FAIL, `Cannot find module ... cue_clone.mjs`.

- [ ] **Step 3: Implementar el módulo**

`cloneBlock` recorre el bloque en dos pasadas: la primera acuña ids y números y construye `idMap`, la
segunda resuelve las referencias con el mapa ya completo (una referencia puede apuntar hacia delante).
Trabaja sobre una copia profunda (`JSON.parse(JSON.stringify(...))`), nunca sobre el original.

`makeIdMinter` acuña 8 bytes con `crypto.getRandomValues` y los formatea como el core:

```js
// getRandomValues, not randomUUID: randomUUID is secure-context only and the
// LAN panel is served over plain HTTP, where it does not exist. Same call
// api.js already uses for the client id, which is proven on the LAN panel.
export function makeIdMinter() {
  const seed = Array.from(crypto.getRandomValues(new Uint8Array(8)),
                          (b) => b.toString(16).padStart(2, "0")).join("");
  let n = 0;
  return () => "cue-" + seed + "-" + (++n).toString(16);
}
```

- [ ] **Step 4: Ejecutar y verlos pasar**

```
cd host/data/ui && node --test cue_clone.test.mjs
cd host/data/ui && node --test *.test.mjs
```

Esperado: PASS, 15 tests nuevos; la suite completa en **275 en 33 archivos**.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/cue_clone.mjs host/data/ui/cue_clone.test.mjs
git commit -m "feat(ui): pure re-minting of a block of cues"
```

---

### Task 3: los cuatro verbos en el panel

**Files:**
- Modify: `host/data/ui/app.js`
- Modify: `host/data/ui/strings.json`

**Interfaces:**
- Consumes: `cloneBlock`, `makeIdMinter`, `maxCueNumber` de `cue_clone.mjs`; `selectedIds(st)` y
  `visibleIds(st)` de la fase 2.
- Produces: `copyCues()`, `cutCues()`, `pasteCues()`, `duplicateCues()` en `app.js`.

- [ ] **Step 1: Cadenas nuevas**

```json
  "clip_copied": "{n} cues copied",
  "clip_empty": "Nothing to paste",
  "clip_too_big": "That is too much to paste at once.",
  "clip_relinked": "{n} references could not be kept and were cleared.",
```

- [ ] **Step 2: El portapapeles y los verbos**

`uiState.clipboard` arranca en `null` y **no** se vacía en `show_loaded` (decisión 13: pegar en otra
obra tiene que funcionar). Guarda los objetos de cue tal cual vienen del snapshot, que es el formato
del propio show (decisión 14).

```js
// The clipboard lives in the panel, not the show: two panels are two operators
// and one shared clipboard would have them overwriting each other. It survives
// show_loaded on purpose, so a block can be carried into another show.
function copyCues() {
  const st = store.getState();
  const ids = selectedIds(st);
  if (!ids.length) return;
  // Document order, not visible order: a cue inside a collapsed group is not in
  // visibleIds, so indexOf answers -1 and the block copies out of order.
  const order = allCueIds(st);
  const sorted = ids.slice().sort((a, b) => order.indexOf(a) - order.indexOf(b));
  const cues = sorted.map((id) => findCue(st.show, id)).filter(Boolean);
  uiState.clipboard = {
    cues,
    // The names the referenced ids stand for, captured now: a cue carries only
    // ids, and the name is the only thing that survives into another show.
    refNames: collectRefNames(cues, st.show, st.descriptors),
  };
  store.setNotice((S.clip_copied || "{n} cues copied").replace("{n}", cues.length));
}
```

`cutCues()` es `copyCues()` seguido de `deleteCues(st, ids)`, que ya existe y ya pregunta si alguna
está sonando. **Si el operador cancela ese confirm, el portapapeles queda cargado igualmente**: se ha
copiado, y sólo el borrado se ha cancelado. Es el comportamiento deliberado y va escrito en el manual.

`pasteCues()` y `duplicateCues()` comparten un helper que re-acuña e inserta:

```js
async function insertClone(block, location) {
  const st = store.getState();
  const out = cloneBlock(block.cues, { newId: makeIdMinter(),
                                       startNumber: maxCueNumber(st.show) + 1,
                                       show: st.show, descriptors: st.descriptors,
                                       refNames: block.refNames });
  const body = { cues: out.cues, ...(location ? { location } : {}) };
  // Measure before sending: past the bridge's cap the connection is cut
  // mid-upload and fetch reports a broken socket without ever reading the
  // status, so the named error has to come from this side (s88).
  if (JSON.stringify(body).length > 900000) {
    store.setNotice(S.clip_too_big, "error");
    return;
  }
  const r = await postCmd("add_cues", body);
  if (!r.ok) { store.setNotice(S.clip_too_big, "error"); return; }
  // "error" and not a plain notice: an info toast clears itself after 3 s
  // (store.js), and a reference dropped on the way in is exactly what must not
  // scroll past unseen. The broken badge on the cue is the durable half.
  if (out.notes.length)
    store.setNotice((S.clip_relinked || "").replace("{n}", out.notes.length), "error");
  // The selection is applied AFTER the resync: setting it now would be wiped by
  // the reconciliation, which intersects against the snapshot it already has.
  pendingSelect = r.data && r.data.cue_ids;
}
```

`pendingSelect` se consume en `applySnapshot` (donde ya corre `reconcile`, `app.js:1083`), fijando
`uiState.selection` a esos ids con el ancla en el primero y posteando `select` con el ancla.

**Dónde cae lo pegado**: detrás de la última cue de la selección en su mismo nivel, o al final de la
lista activa si no hay selección — exactamente la regla que `addCueOfType` (`app.js:298-311`) ya
implementa. Extraer ese cálculo a una función `insertLocation(st)` y usarla en los dos sitios, en vez
de copiarla.

`duplicateCues()` llama al helper con la selección actual —envuelta en la misma forma
`{ cues, refNames }` que produce `copyCues`— y **no toca el portapapeles**.

- [ ] **Step 3: Verificar en vivo con `dev_server`**

Arrancar el servidor, copiar una cue, pegar, y afirmar que el `add_cues` que sale lleva un id que no
estaba en el show y un número que tampoco.

- [ ] **Step 4: Commit**

```bash
git add host/data/ui/app.js host/data/ui/strings.json
git commit -m "feat(ui): copy, cut, paste and duplicate cues"
```

---

### Task 4: las cuatro teclas

**Files:**
- Modify: `host/data/ui/app.js` (el `keydown` de documento)

- [ ] **Step 1: Enganchar las teclas**

Junto al `Ctrl+Z` y el `Ctrl+A` que ya están, y **después** del `classifyKey` que ya inhibe campos de
texto y diálogos abiertos:

```js
  if ((e.ctrlKey || e.metaKey) && e.code === "KeyC") { e.preventDefault(); copyCues(); return; }
  if ((e.ctrlKey || e.metaKey) && e.code === "KeyX") { e.preventDefault(); cutCues(); return; }
  if ((e.ctrlKey || e.metaKey) && e.code === "KeyV") { e.preventDefault(); pasteCues(); return; }
  if ((e.ctrlKey || e.metaKey) && e.code === "KeyD") { e.preventDefault(); duplicateCues(); return; }
```

`preventDefault` en Ctrl+D es obligatorio: sin él el navegador abre el diálogo de marcadores.

- [ ] **Step 2: Comprobar la inhibición**

Con el foco en un campo de texto del inspector, Ctrl+C debe copiar **el texto**, no las cues.
`classifyKey` (`key_gate.mjs`) ya devuelve `ignore` ahí; verificar que la rama nueva queda detrás de
esa guarda y no delante.

- [ ] **Step 3: Commit**

```bash
git add host/data/ui/app.js
git commit -m "feat(ui): clipboard keys for the cue list"
```

---

### Task 5: sonda `probe_clipboard.py`

**Files:**
- Create: `tools/debug/probe_clipboard.py`

**En la cabecera, lo que no puede medir y por qué**: la decisión 18 (portapapeles del sistema) es
**inalcanzable offline**, porque `127.0.0.1` es un origen confiable por definición y `navigator.clipboard`
existe allí; medirlo aquí daría un verde que no dice nada sobre el panel de LAN, que se sirve por HTTP
plano. Va al smoke en vivo. Tampoco mide el undo (el de `dev_server` está enlatado, s86/fase 3).

Comprobaciones:

| # | Qué afirma |
|---|---|
| 0 | Guarda: el show de partida tiene los ids y números que las demás comprobaciones suponen |
| 1 | Ctrl+C con una cue marcada no cambia el show (copiar no edita) |
| 2 | Ctrl+V inserta una cue **más** en la lista |
| 3 | La pegada tiene un id que **no** estaba en el show |
| 4 | Y un número que tampoco: cero números repetidos en todo el show |
| 5 | Cae **detrás** de la selección, no al final de la lista |
| 6 | Queda seleccionada, con el ancla en la primera |
| 7 | Ctrl+D duplica sin tocar el portapapeles: pegar después sigue dando la cue copiada, no la duplicada |
| 8 | Copiar un grupo y pegar trae los hijos, con ids nuevos y números colgando del padre nuevo |
| 9 | Una cue `control` que apunta a otra **dentro** del bloque copiado apunta, en la copia, a la copia |
| 10 | Una cue `control` que apunta **fuera** del bloque conserva el id original |
| 11 | Ctrl+X borra el original y deja el portapapeles cargado |
| 12 | Ctrl+C con el foco en un campo de texto **no** copia cues |
| 13 | Pegar sin nada en el portapapeles no manda ningún comando |
| 14 | Copiar dos hijos de un grupo **plegado** los copia en orden de documento (el hueco 11) |
| 15 | Un envío a un bus que no existe cae al bus por defecto y **avisa**, en vez de callar |

- [ ] **Step 2: Ejecutar hasta 15/15**

```
python tools/debug/probe_clipboard.py
```

- [ ] **Step 3: Commit**

```bash
git add tools/debug/probe_clipboard.py
git commit -m "test(probe): clipboard probe"
```

---

### Task 6: comprobación en negativo, baselines y despliegue

- [ ] **Step 1: Predicción escrita antes de ejecutar**

Anotar, antes de correr nada, qué comprobaciones deben caer contra el commit anterior a la Task 3.
Esperado: caen de la 2 a la 11, la 13, la 14 y la 15; sobreviven la 0 (guarda), la 1 (copiar no edita: cierto también
sin portapapeles) y la 12 (la inhibición ya existía). **Si la 1 o la 12 caen, la sonda mide otra cosa.**

- [ ] **Step 2: Ejecutar**

```
python tools/debug/negcheck.py <sha-antes-de-la-task-3> tools/debug/probe_clipboard.py \
  host/data/ui host/tools/dev_server.py
```

- [ ] **Step 3: Baselines y build**

Las tres suites, y `cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs`.

- [ ] **Step 4: Desplegar dll + panel**

Cerrar OBS antes de copiar. **Comprobar la fecha del dll instalado contra el último commit de C++**
(lección de s93). Archivar lo sustituido en `.archive/deploy-backups/`.

---

### Task 7: documentación

- [ ] **Step 1: Manual**

En `04-working-with-cues.md`, tras "Editing several cues at once": los cuatro verbos con sus teclas,
que el portapapeles es **de este panel** y sobrevive a abrir otra obra, que lo pegado se renumera, y
qué pasa con las referencias al pegar (dentro del bloque siguen a la copia; fuera se conservan si el
destino existe y si no se limpian y la cue queda marcada como rota).

- [ ] **Step 2: Referencia de la API**

En `control-api.md`, en la fila de `add_cues`, el rechazo por número duplicado con su texto exacto y
que las cues insertadas se revalidan.

- [ ] **Step 3: Commit**

```bash
git add documentation/
git commit -m "docs: the cue clipboard"
```

## Fuera de alcance

- Portapapeles del sistema (decisión 18): el diseño no depende de él y su disponibilidad se comprueba
  en el smoke, en el panel de LAN.
- Pegar en una lista distinta de la activa.
- Arrastrar con Ctrl para duplicar.
