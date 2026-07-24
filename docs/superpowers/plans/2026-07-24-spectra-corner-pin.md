# Corner-pin / keystone Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Warp proyectivo de 4 esquinas por cue de vídeo/imagen, con editor interactivo en el panel y preview en vivo en el program de OBS, vía un filtro shader autocontenido.

**Architecture:** `CornerPin` (4 esquinas normalizadas) vive dentro de `GeometryParams`; una función pura calcula la homografía. El warp se aplica por un seam de backend nuevo (`set_corner_pin`) sobre un filtro shader propio, separado de `set_geometry`. La edición en vivo cruza la frontera core/host en coordenadas crudas (virtual en `CueInstance`), la aplica el engine a la instancia viva o a un slot `preview_` aislado, y el editor del panel (módulo puro + canvas) commitea al soltar.

**Tech Stack:** C++17 (core/host, Catch2), libobs graphics/effects (`.effect` HLSL), Preact + módulos `.mjs` (UI, node:test), Python dev_server + sondas CDP.

## Global Constraints

- Comentarios de código sin nombres de producto de terceros (QLab, etc.).
- Tests: core y host con Catch2 (`catch_amalgamated.hpp`, `TEST_CASE`/`REQUIRE`/`Catch::Approx`); UI con `node:test` + `node:assert/strict`.
- Build core: `cmake -S core -B core/build && cmake --build core/build --config Debug`, run `core\build\Debug\spectra-core-tests.exe`.
- Build host: `cmake -S host -B host/build && cmake --build host/build --config Debug`, run `host\build\Debug\spectra-host-tests.exe`.
- CMake no está en PATH: anteponer `C:\Program Files\CMake\bin`. Usar rutas absolutas.
- UI test: `node --test host/data/ui/<file>.test.mjs`.
- Coordenadas de esquina normalizadas `[0,1]`, orden `tl, tr, br, bl`. Identidad = `tl(0,0) tr(1,0) br(1,1) bl(0,1)`.
- El warp pasa SIEMPRE por `set_corner_pin`; `set_geometry` no lo aplica.

---

### Task 1: Homografía pura + tipo CornerPin

**Files:**
- Modify: `host/include/spectra_host/obs_backend.h` (añadir `CornerPin` + campo en `GeometryParams`)
- Create: `host/include/spectra_host/corner_pin.h`
- Create: `host/src/corner_pin.cpp`
- Create: `host/tests/test_corner_pin.cpp`
- Modify: `host/CMakeLists.txt` (añadir `src/corner_pin.cpp` a la test-lib y a la plugin MODULE; `tests/test_corner_pin.cpp` a la test-lib)

**Interfaces:**
- Produces: `struct CornerPin { struct Pt { double x, y; }; Pt tl, tr, br, bl; };` (en `obs_backend.h`); campo `CornerPin corners{{0,0},{1,0},{1,1},{0,1}};` en `GeometryParams`. `std::array<float,9> corner_pin_sample_matrix(const CornerPin&)` y `bool corner_pin_is_identity(const CornerPin&)` (en `corner_pin.h`).

- [ ] **Step 1: Escribir el tipo y el test que falla**

En `host/include/spectra_host/obs_backend.h`, dentro de `namespace spectra::host`, justo antes de `struct GeometryParams`:

```cpp
struct CornerPin {
    struct Pt { double x{0.0}; double y{0.0}; };
    Pt tl{0.0, 0.0};
    Pt tr{1.0, 0.0};
    Pt br{1.0, 1.0};
    Pt bl{0.0, 1.0};
};
```

Añadir a `struct GeometryParams` un campo (tras `FillMode fill{FillMode::fit};`):

```cpp
    CornerPin corners{};   // identity by default: no warp
```

Crear `host/include/spectra_host/corner_pin.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <array>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

// Row-major 3x3 mapping a DEST unit uv (filter output) back to the SOURCE unit
// uv, i.e. the inverse of the unit-square -> corner-quad map. The shader
// multiplies each output uv by this and samples the source at the
// perspective-divided result; results outside [0,1] are transparent.
std::array<float, 9> corner_pin_sample_matrix(const CornerPin& c);

bool corner_pin_is_identity(const CornerPin& c);

}  // namespace spectra::host
```

Crear `host/tests/test_corner_pin.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/corner_pin.h>

using namespace spectra::host;

namespace {
// Apply a row-major 3x3 to (x,y,1) and perspective-divide.
std::pair<double, double> apply(const std::array<float, 9>& m, double x, double y) {
    double u = m[0] * x + m[1] * y + m[2];
    double v = m[3] * x + m[4] * y + m[5];
    double w = m[6] * x + m[7] * y + m[8];
    return {u / w, v / w};
}
}  // namespace

TEST_CASE("corner_pin identity maps every dest uv to itself") {
    CornerPin id{};
    REQUIRE(corner_pin_is_identity(id));
    auto m = corner_pin_sample_matrix(id);
    auto [x, y] = apply(m, 0.3, 0.7);
    REQUIRE(x == Catch::Approx(0.3));
    REQUIRE(y == Catch::Approx(0.7));
}

TEST_CASE("corner_pin sample matrix maps each dest quad corner to a source square corner") {
    // Top edge pulled inward (symmetric keystone).
    CornerPin c{{0.25, 0.0}, {0.75, 0.0}, {1.0, 1.0}, {0.0, 1.0}};
    REQUIRE_FALSE(corner_pin_is_identity(c));
    auto m = corner_pin_sample_matrix(c);
    auto tl = apply(m, c.tl.x, c.tl.y);
    auto tr = apply(m, c.tr.x, c.tr.y);
    auto br = apply(m, c.br.x, c.br.y);
    auto bl = apply(m, c.bl.x, c.bl.y);
    REQUIRE(tl.first == Catch::Approx(0.0)); REQUIRE(tl.second == Catch::Approx(0.0));
    REQUIRE(tr.first == Catch::Approx(1.0)); REQUIRE(tr.second == Catch::Approx(0.0));
    REQUIRE(br.first == Catch::Approx(1.0)); REQUIRE(br.second == Catch::Approx(1.0));
    REQUIRE(bl.first == Catch::Approx(0.0)); REQUIRE(bl.second == Catch::Approx(1.0));
}

TEST_CASE("corner_pin degenerate quad does not crash and stays finite") {
    CornerPin c{{0.5, 0.5}, {0.5, 0.5}, {0.5, 0.5}, {0.5, 0.5}};
    auto m = corner_pin_sample_matrix(c);
    for (float v : m) REQUIRE(std::isfinite(v));
}
```

Añadir en `host/CMakeLists.txt` `src/corner_pin.cpp` junto a `src/geometry_params.cpp` (líneas 23 y ~87, ambas listas: la test-lib y `add_library(spectra-obs MODULE ...)`), y `tests/test_corner_pin.cpp` junto a `tests/test_geometry_params.cpp` (línea 43).

- [ ] **Step 2: Compilar y ver el test fallar**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug`
Expected: FAIL de link/compilación — `corner_pin_sample_matrix` sin definir.

- [ ] **Step 3: Implementar la homografía**

Crear `host/src/corner_pin.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/corner_pin.h>

#include <cmath>

namespace spectra::host {

namespace {
// Heckbert 1989: unit square (0,0)(1,0)(1,1)(0,1) -> quad tl,tr,br,bl. Row-major.
std::array<double, 9> square_to_quad(const CornerPin& c) {
    double x0 = c.tl.x, y0 = c.tl.y, x1 = c.tr.x, y1 = c.tr.y,
           x2 = c.br.x, y2 = c.br.y, x3 = c.bl.x, y3 = c.bl.y;
    double dx1 = x1 - x2, dx2 = x3 - x2, dx3 = x0 - x1 + x2 - x3;
    double dy1 = y1 - y2, dy2 = y3 - y2, dy3 = y0 - y1 + y2 - y3;
    double den = dx1 * dy2 - dx2 * dy1;
    double a, b, cc, d, e, f, g, h;
    if (std::abs(dx3) < 1e-12 && std::abs(dy3) < 1e-12) {
        a = x1 - x0; b = x2 - x1; cc = x0;
        d = y1 - y0; e = y2 - y1; f = y0; g = 0.0; h = 0.0;
    } else if (std::abs(den) < 1e-12) {
        return {1, 0, 0, 0, 1, 0, 0, 0, 1};  // degenerate -> identity
    } else {
        g = (dx3 * dy2 - dx2 * dy3) / den;
        h = (dx1 * dy3 - dx3 * dy1) / den;
        a = x1 - x0 + g * x1; b = x3 - x0 + h * x3; cc = x0;
        d = y1 - y0 + g * y1; e = y3 - y0 + h * y3; f = y0;
    }
    return {a, b, cc, d, e, f, g, h, 1.0};
}

std::array<double, 9> invert3(const std::array<double, 9>& m) {
    double det = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) +
                 m[2] * (m[3] * m[7] - m[4] * m[6]);
    if (std::abs(det) < 1e-12) return {1, 0, 0, 0, 1, 0, 0, 0, 1};
    double s = 1.0 / det;
    return {(m[4] * m[8] - m[5] * m[7]) * s, (m[2] * m[7] - m[1] * m[8]) * s,
            (m[1] * m[5] - m[2] * m[4]) * s, (m[5] * m[6] - m[3] * m[8]) * s,
            (m[0] * m[8] - m[2] * m[6]) * s, (m[2] * m[3] - m[0] * m[5]) * s,
            (m[3] * m[7] - m[4] * m[6]) * s, (m[1] * m[6] - m[0] * m[7]) * s,
            (m[0] * m[4] - m[1] * m[3]) * s};
}
}  // namespace

std::array<float, 9> corner_pin_sample_matrix(const CornerPin& c) {
    auto inv = invert3(square_to_quad(c));
    std::array<float, 9> out{};
    for (int i = 0; i < 9; ++i) out[i] = static_cast<float>(inv[i]);
    return out;
}

bool corner_pin_is_identity(const CornerPin& c) {
    auto eq = [](double a, double b) { return std::abs(a - b) < 1e-9; };
    return eq(c.tl.x, 0) && eq(c.tl.y, 0) && eq(c.tr.x, 1) && eq(c.tr.y, 0) &&
           eq(c.br.x, 1) && eq(c.br.y, 1) && eq(c.bl.x, 0) && eq(c.bl.y, 1);
}

}  // namespace spectra::host
```

- [ ] **Step 4: Compilar y correr los tests**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "[corner_pin],corner*"`
Expected: PASS los 3 casos nuevos. (O correr toda la suite sin filtro.)

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/obs_backend.h host/include/spectra_host/corner_pin.h host/src/corner_pin.cpp host/tests/test_corner_pin.cpp host/CMakeLists.txt
git commit -m "feat(host): corner-pin homography + CornerPin geometry field"
```

---

### Task 2: geometry_params_from_cue parsea `corners`

**Files:**
- Modify: `host/src/geometry_params.cpp`
- Modify: `host/tests/test_geometry_params.cpp`

**Interfaces:**
- Consumes: `GeometryParams.corners` (Task 1).
- Produces: `geometry_params_from_cue` rellena `g.corners` desde `cue.params["corners"]` = `[[x,y],[x,y],[x,y],[x,y]]` en orden tl,tr,br,bl; ausente = identidad.

- [ ] **Step 1: Escribir el test que falla**

Añadir a `host/tests/test_geometry_params.cpp`:

```cpp
TEST_CASE("geometry reads corner-pin corners from params") {
    Cue c = Cue::make("1", "video");
    c.params["corners"] = {{0.1, 0.0}, {0.9, 0.0}, {1.0, 1.0}, {0.0, 1.0}};
    GeometryParams g = geometry_params_from_cue(c);
    REQUIRE(g.corners.tl.x == Catch::Approx(0.1));
    REQUIRE(g.corners.tr.x == Catch::Approx(0.9));
    REQUIRE(g.corners.br.y == Catch::Approx(1.0));
    REQUIRE(g.corners.bl.x == Catch::Approx(0.0));
}

TEST_CASE("geometry corners default to identity when absent") {
    Cue c = Cue::make("1", "video");
    GeometryParams g = geometry_params_from_cue(c);
    REQUIRE(corner_pin_is_identity(g.corners));
}
```

Añadir el include al principio del test: `#include <spectra_host/corner_pin.h>`.

- [ ] **Step 2: Compilar y ver fallar**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug`
Expected: FAIL — `g.corners.tl.x` no cambia (parser aún no lee `corners`).

- [ ] **Step 3: Implementar el parseo**

En `host/src/geometry_params.cpp`, dentro de `geometry_params_from_cue`, antes de `return g;`:

```cpp
    if (auto it = j.find("corners"); it != j.end() && it->is_array() && it->size() == 4) {
        auto pt = [&](std::size_t i, CornerPin::Pt fallback) {
            const auto& p = (*it)[i];
            if (p.is_array() && p.size() == 2)
                return CornerPin::Pt{p[0].get<double>(), p[1].get<double>()};
            return fallback;
        };
        g.corners.tl = pt(0, {0.0, 0.0});
        g.corners.tr = pt(1, {1.0, 0.0});
        g.corners.br = pt(2, {1.0, 1.0});
        g.corners.bl = pt(3, {0.0, 1.0});
    }
```

- [ ] **Step 4: Compilar y correr**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "geometry*"`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/src/geometry_params.cpp host/tests/test_geometry_params.cpp
git commit -m "feat(host): parse corner-pin corners from cue params"
```

---

### Task 3: Seam ObsBackend::set_corner_pin + FakeObsBackend

**Files:**
- Modify: `host/include/spectra_host/obs_backend.h` (virtual puro)
- Modify: `host/tests/fake_obs_backend.h`
- Modify: `host/src/real_obs_backend.h` + `host/src/real_obs_backend.cpp` (declaración + stub temporal; el shader real llega en Task 7)

**Interfaces:**
- Produces: `virtual void ObsBackend::set_corner_pin(SourceHandle, const CornerPin&) = 0;`. En el fake: campos `bool corner_pin_set{false}; CornerPin corner_pin{};` por `SourceRec`.

- [ ] **Step 1: Añadir el virtual y el registro en el fake (test que falla al compilar)**

En `host/include/spectra_host/obs_backend.h`, junto a `set_geometry`/`set_opacity`:

```cpp
    // Projective 4-corner warp (spec 2026-07-24). Lazily creates the shader
    // filter; identity corners disable it. Applied on the engine thread, like
    // set_geometry. Does NOT run inside set_geometry.
    virtual void set_corner_pin(SourceHandle, const CornerPin&) = 0;
```

En `host/tests/fake_obs_backend.h`, añadir a `struct SourceRec` (tras `double opacity{1.0};`):

```cpp
        bool corner_pin_set{false};
        CornerPin corner_pin{};
```

Y el override (tras `set_opacity`):

```cpp
    void set_corner_pin(SourceHandle h, const CornerPin& c) override {
        if (!h) return;
        rec(h)->corner_pin_set = true;
        rec(h)->corner_pin = c;
    }
```

Añadir a `host/tests/test_corner_pin.cpp` un caso que fija el contrato del fake:

```cpp
#include "fake_obs_backend.h"

TEST_CASE("fake backend records corner-pin per source") {
    FakeObsBackend obs;
    SourceHandle h = obs.create_image_source("img", "f.png");
    CornerPin c{{0.2, 0.0}, {0.8, 0.0}, {1.0, 1.0}, {0.0, 1.0}};
    obs.set_corner_pin(h, c);
    REQUIRE(obs.rec(h)->corner_pin_set);
    REQUIRE(obs.rec(h)->corner_pin.tr.x == Catch::Approx(0.8));
}
```

- [ ] **Step 2: Compilar y ver fallar**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug`
Expected: FAIL — `FakeObsBackend` no compila hasta añadir el override (virtual puro nuevo).

- [ ] **Step 3: Añadir el stub del real backend**

En `host/src/real_obs_backend.h`, declarar junto a `set_geometry`:

```cpp
    void set_corner_pin(SourceHandle, const CornerPin&) override;
```

En `host/src/real_obs_backend.cpp`, stub temporal (reemplazado en Task 7):

```cpp
void RealObsBackend::set_corner_pin(SourceHandle, const CornerPin&) {
    // Shader filter wired in Task 7. Stub keeps the plugin build linkable.
}
```

- [ ] **Step 4: Compilar y correr**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "[corner_pin]"`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/obs_backend.h host/tests/fake_obs_backend.h host/tests/test_corner_pin.cpp host/src/real_obs_backend.h host/src/real_obs_backend.cpp
git commit -m "feat(host): set_corner_pin backend seam + fake recorder"
```

---

### Task 4: Virtual CueInstance::set_corner_pin + impl vídeo/imagen

**Files:**
- Modify: `core/include/spectra/cue_type.h` (virtual default no-op)
- Modify: `host/src/video_cue.cpp`
- Modify: `host/src/image_cue.cpp`
- Modify: `host/tests/test_video_cue.cpp`
- Modify: `host/tests/test_image_cue.cpp`

**Interfaces:**
- Consumes: `ObsBackend::set_corner_pin` (Task 3), `GeometryParams.corners` (Task 1).
- Produces: `virtual void CueInstance::set_corner_pin(const std::array<double,8>& corners) {}` (orden `tl.x,tl.y,tr.x,tr.y,br.x,br.y,bl.x,bl.y`). Vídeo e imagen aplican `geom_.corners` al arrancar y traducen el array en el override.

- [ ] **Step 1: Añadir el virtual (core) y los tests que fallan (host)**

En `core/include/spectra/cue_type.h`, añadir `#include <array>` arriba y, en `class CueInstance` tras `seek`:

```cpp
    // Live-edit the projective warp (spec 2026-07-24). Coordinates cross the
    // core/host boundary raw (core cannot see the host CornerPin type):
    // tl.x,tl.y, tr.x,tr.y, br.x,br.y, bl.x,bl.y. Default no-op; only visual
    // cue-types implement it.
    virtual void set_corner_pin(const std::array<double, 8>&) {}
```

En `host/tests/test_video_cue.cpp`, añadir (adaptar el arranque al helper local del archivo que crea la instancia; asume `FakeObsBackend obs;` y un handle de source vivo tras `start()`):

```cpp
TEST_CASE("video cue applies corner-pin corners on start") {
    BusFixture f;   // existing fixture in this file: obs + ChannelPool{50,55} + BusManager + main/fx buses
    VideoCueType type(f.obs, f.pool, f.buses);
    Cue c = Cue::make("1", "video");
    c.target = "v.mp4";
    c.params = {{"corners", {{0.2, 0.0}, {0.8, 0.0}, {1.0, 1.0}, {0.0, 1.0}}}};
    auto inst = type.create_instance(c, CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto* member = f.member();   // = obs.sources.back(): the media source
    REQUIRE(member->corner_pin_set);
    REQUIRE(member->corner_pin.tr.x == Catch::Approx(0.8));
}

TEST_CASE("video cue set_corner_pin updates the live warp") {
    BusFixture f;
    VideoCueType type(f.obs, f.pool, f.buses);
    Cue c = Cue::make("1", "video");
    c.target = "v.mp4";
    auto inst = type.create_instance(c, CueTypeCallbacks{});
    REQUIRE(inst->start());
    inst->set_corner_pin({0.1, 0.0, 0.9, 0.0, 1.0, 1.0, 0.0, 1.0});
    auto* member = f.member();
    REQUIRE(member->corner_pin.tl.x == Catch::Approx(0.1));
    REQUIRE(member->corner_pin.bl.y == Catch::Approx(1.0));
}
```

Añadir en `host/tests/test_image_cue.cpp` (la imagen no lleva buses; el source vive en `channels[50]`):

```cpp
TEST_CASE("image cue applies corner-pin corners on start") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    ImageCueType type(obs, pool);
    Cue c = Cue::make("1", "image");
    c.target = "s.png";
    c.params = {{"corners", {{0.2, 0.0}, {0.8, 0.0}, {1.0, 1.0}, {0.0, 1.0}}}};
    auto inst = type.create_instance(c, CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto h = obs.channels[50];
    REQUIRE(obs.rec(h)->corner_pin_set);
    REQUIRE(obs.rec(h)->corner_pin.tr.x == Catch::Approx(0.8));
    inst->set_corner_pin({0.1, 0.0, 0.9, 0.0, 1.0, 1.0, 0.0, 1.0});
    REQUIRE(obs.rec(h)->corner_pin.tl.x == Catch::Approx(0.1));
}
```

- [ ] **Step 2: Compilar y ver fallar**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug`
Expected: FAIL — `corner_pin_set` sigue false; `set_corner_pin` es no-op en la impl.

- [ ] **Step 3: Implementar en vídeo e imagen**

En `host/src/video_cue.cpp`, añadir el include `#include <spectra_host/corner_pin.h>` y `#include <array>`. Tras `obs_.set_geometry(mp_.handle(), geom_);` (línea ~51):

```cpp
        obs_.set_corner_pin(mp_.handle(), geom_.corners);
```

Añadir el override (junto a `seek`):

```cpp
    void set_corner_pin(const std::array<double, 8>& c) override {
        geom_.corners = {{c[0], c[1]}, {c[2], c[3]}, {c[4], c[5]}, {c[6], c[7]}};
        obs_.set_corner_pin(mp_.handle(), geom_.corners);
    }
```

En `host/src/image_cue.cpp`, igual: include, y tras `obs_.set_geometry(handle_, geom_);` (línea ~31):

```cpp
        obs_.set_corner_pin(handle_, geom_.corners);
```

Override:

```cpp
    void set_corner_pin(const std::array<double, 8>& c) override {
        geom_.corners = {{c[0], c[1]}, {c[2], c[3]}, {c[4], c[5]}, {c[6], c[7]}};
        if (handle_) obs_.set_corner_pin(handle_, geom_.corners);
    }
```

- [ ] **Step 4: Compilar y correr core + host**

Run: `"C:\Program Files\CMake\bin\cmake" --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe` (verificar que el virtual nuevo no rompe core)
Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "*corner-pin*,*video*,*image*"`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/cue_type.h host/src/video_cue.cpp host/src/image_cue.cpp host/tests/test_video_cue.cpp host/tests/test_image_cue.cpp
git commit -m "feat: live corner-pin virtual on CueInstance + video/image impls"
```

---

### Task 5: Slot preview_ en el engine + Engine::set_corner_pin

**Files:**
- Modify: `core/include/spectra/engine.h`
- Modify: `core/src/engine.cpp`
- Modify: `core/tests/fake_cue_type.h`
- Create: `core/tests/test_corner_pin.cpp`
- Modify: `core/CMakeLists.txt` (añadir `tests/test_corner_pin.cpp`)

**Interfaces:**
- Consumes: `CueInstance::set_corner_pin` (Task 4), `registry_`, `live_of`, `live_count`.
- Produces: `void Engine::preview_corner_pin(const std::string& cue_id, bool on);` y `void Engine::set_corner_pin(const std::string& cue_id, const std::array<double,8>&);`. Un slot privado `struct { std::string cue_id; std::unique_ptr<CueInstance> media; } preview_;` fuera de `live_`.

- [ ] **Step 1: Extender el fake y escribir los tests que fallan**

En `core/tests/fake_cue_type.h`: añadir a `FakeInstance` un `std::vector<std::array<double,8>> corner_pins;` y `#include <array>`. En `FakeProxy`:

```cpp
    void set_corner_pin(const std::array<double, 8>& c) override { rec_->corner_pins.push_back(c); }
```

Crear `core/tests/test_corner_pin.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;

namespace {
struct Rig {
    SimulatedClock clock; CueTypeRegistry reg; EventBus bus;
    std::shared_ptr<FakeCueType> type = std::make_shared<FakeCueType>();
    Engine engine{clock, reg, bus};
    Rig() {
        reg.register_type(type);
        Show s; CueList l; l.id = "L"; l.name = "Main";
        Cue c = Cue::make("1", "fake"); l.cues.push_back(c);
        s.lists.push_back(l); s.active_list_id = "L";
        engine.load_show(s);
    }
    std::string cue_id() { return engine.show().lists[0].cues[0].id; }
};
}  // namespace

TEST_CASE("preview_corner_pin starts an isolated frozen instance") {
    Rig r; auto id = r.cue_id();
    r.engine.preview_corner_pin(id, true);
    REQUIRE(r.type->last->starts == 1);
    REQUIRE(r.type->last->pauses == 1);              // frozen
    REQUIRE(r.engine.live_count(id) == 0);           // NOT in live_
    REQUIRE(r.engine.snapshot().live.empty());       // NOT in the snapshot
}

TEST_CASE("preview off tears the preview down") {
    Rig r; auto id = r.cue_id();
    r.engine.preview_corner_pin(id, true);
    r.engine.preview_corner_pin(id, false);
    REQUIRE(r.type->last->stops == 1);
}

TEST_CASE("selecting another cue tears the preview down") {
    Rig r; auto id = r.cue_id();
    r.engine.preview_corner_pin(id, true);
    r.engine.select(id);
    REQUIRE(r.type->last->stops == 1);
}

TEST_CASE("set_corner_pin reaches the preview instance") {
    Rig r; auto id = r.cue_id();
    r.engine.preview_corner_pin(id, true);
    r.engine.set_corner_pin(id, {0.1, 0.0, 0.9, 0.0, 1.0, 1.0, 0.0, 1.0});
    REQUIRE(r.type->last->corner_pins.size() == 1);
    REQUIRE(r.type->last->corner_pins[0][2] == Catch::Approx(0.9));
}

TEST_CASE("set_corner_pin reaches a live instance when playing") {
    Rig r; auto id = r.cue_id();
    r.engine.trigger(id, TriggerMode::direct);
    r.engine.set_corner_pin(id, {0.1, 0.0, 0.9, 0.0, 1.0, 1.0, 0.0, 1.0});
    REQUIRE(r.type->last->corner_pins.size() == 1);
}

TEST_CASE("preview is skipped when the cue is already live") {
    Rig r; auto id = r.cue_id();
    r.engine.trigger(id, TriggerMode::direct);
    int starts_before = r.type->last->starts;
    r.engine.preview_corner_pin(id, true);
    REQUIRE(r.type->last->starts == starts_before);   // no new preview instance
}
```

Añadir `tests/test_corner_pin.cpp` a `core/CMakeLists.txt` junto a los otros `tests/test_*.cpp`.

- [ ] **Step 2: Compilar y ver fallar**

Run: `"C:\Program Files\CMake\bin\cmake" --build core/build --config Debug`
Expected: FAIL — `preview_corner_pin`/`set_corner_pin` sin declarar en `Engine`.

- [ ] **Step 3: Implementar en el engine**

En `core/include/spectra/engine.h`, en la sección pública tras `void seek(...)`:

```cpp
    // Corner-pin (spec 2026-07-24). Preview = an isolated instance kept OUT of
    // live_ (never in the snapshot, live_count, choke or auto-follow), frozen at
    // its in-point, for warp calibration. set_corner_pin applies raw corners to
    // the preview and to any live instances of the cue. Transport, never undo.
    void preview_corner_pin(const std::string& cue_id, bool on);
    void set_corner_pin(const std::string& cue_id, const std::array<double, 8>& corners);
```

Añadir `#include <array>` arriba. En la sección privada, tras `armed_`:

```cpp
    struct Preview {
        std::string cue_id;
        std::unique_ptr<CueInstance> media;
    };
    Preview preview_;
    void preview_stop();   // tears down preview_ if any
```

En `core/src/engine.cpp`:

```cpp
void Engine::preview_stop() {
    if (preview_.media) { preview_.media->stop(); preview_.media.reset(); }
    preview_.cue_id.clear();
}

void Engine::preview_corner_pin(const std::string& cue_id, bool on) {
    preview_stop();
    if (!on) return;
    if (live_count(cue_id) > 0) return;   // already visible; edit the live instance
    const Cue* cue = show_.find_cue(cue_id);
    if (!cue) return;
    CueType* type = registry_.find(cue->type);
    if (!type) return;
    auto inst = type->create_instance(*cue, CueTypeCallbacks{});
    if (!inst || !inst->start()) return;
    inst->pause();   // freeze the frame (and silence video); no-op for images
    preview_.cue_id = cue_id;
    preview_.media = std::move(inst);
}

void Engine::set_corner_pin(const std::string& cue_id, const std::array<double, 8>& corners) {
    if (preview_.media && preview_.cue_id == cue_id) preview_.media->set_corner_pin(corners);
    for (auto& l : live_of(cue_id))
        if (l->media) l->media->set_corner_pin(corners);
}
```

Añadir `preview_stop();` al principio de `Engine::select(...)` y de `Engine::load_show(...)` (teardown al cambiar selección o show). Verificar que `CueTypeCallbacks{}` es construible por defecto (todos sus `std::function` vacíos; las impl de vídeo/imagen no invocan callbacks en `start`/`pause`).

- [ ] **Step 4: Compilar y correr core**

Run: `"C:\Program Files\CMake\bin\cmake" --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe "*corner*,*preview*"`
Expected: PASS los 6 casos.

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/engine.h core/src/engine.cpp core/tests/fake_cue_type.h core/tests/test_corner_pin.cpp core/CMakeLists.txt
git commit -m "feat(core): isolated corner-pin preview slot + Engine::set_corner_pin"
```

---

### Task 6: Comandos de bridge preview_corner_pin + set_corner_pin_live

**Files:**
- Modify: `host/src/bridge_commands.cpp`
- Modify: `host/tests/test_bridge_commands.cpp`

**Interfaces:**
- Consumes: `Engine::preview_corner_pin`, `Engine::set_corner_pin` (Task 5).
- Produces: comandos `preview_corner_pin{cue_id, on}` (gated a tipos visuales) y `set_corner_pin_live{cue_id, corners:[[x,y]×4]}`. Clave `cue_id` (convención de `need_cue()`), NO `cue`.

- [ ] **Step 1: Escribir el test que falla**

Añadir a `host/tests/test_bridge_commands.cpp`. Reusar `EngineFixture` y `two_cue_show()` (ambos ya en el archivo: cues `audio` c1/c2 con el tipo "audio" registrado; audio es no-visual, justo lo que necesita el gate). Los tests fijan el contrato del dispatch (ok/error/validación); el comportamiento del engine ya lo cubre `core/tests/test_corner_pin.cpp` (Task 5):

```cpp
TEST_CASE("set_corner_pin_live dispatch: ok on a cue, errors on bad input") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    nlohmann::json ok = {{"cmd", "set_corner_pin_live"}, {"cue_id", "c1"},
                         {"corners", {{0.1, 0.0}, {0.9, 0.0}, {1.0, 1.0}, {0.0, 1.0}}}};
    REQUIRE(apply_command(f.ctx, ok).ok);
    REQUIRE_FALSE(apply_command(f.ctx, {{"cmd", "set_corner_pin_live"}}).ok);   // missing cue_id
    nlohmann::json bad = {{"cmd", "set_corner_pin_live"}, {"cue_id", "c1"},
                          {"corners", {{0.1, 0.0}, {0.9, 0.0}}}};                // 2 corners
    REQUIRE_FALSE(apply_command(f.ctx, bad).ok);
}

TEST_CASE("preview_corner_pin on a non-visual cue is a no-op success") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());   // c1/c2 are type "audio", not visual
    nlohmann::json body = {{"cmd", "preview_corner_pin"}, {"cue_id", "c1"}, {"on", true}};
    REQUIRE(apply_command(f.ctx, body).ok);
    REQUIRE(f.engine.live_count("c1") == 0);   // no preview started for a non-visual cue
}
```

- [ ] **Step 2: Compilar y ver fallar**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug`
Expected: FAIL — comandos desconocidos → `apply_command` devuelve error.

- [ ] **Step 3: Implementar el dispatch**

En `host/src/bridge_commands.cpp`, junto a `seek_cue`/`devamp_cue`:

```cpp
        if (cmd == "preview_corner_pin") {
            std::string id = need_cue();
            if (id.empty()) return {false, "missing cue_id"};
            bool on = body.value("on", false);
            const spectra::Cue* c = engine.show().find_cue(id);
            bool visual = c && (c->type == "video" || c->type == "image");
            if (visual) engine.preview_corner_pin(id, on);
            else if (on) return {true, {}};   // non-visual: nothing to preview
            return {true, {}};
        }
        if (cmd == "set_corner_pin_live") {
            std::string id = need_cue();
            if (id.empty()) return {false, "missing cue_id"};
            const auto& jc = body.value("corners", nlohmann::json::array());
            if (!jc.is_array() || jc.size() != 4) return {false, "corners must be 4 points"};
            std::array<double, 8> corners{};
            for (std::size_t i = 0; i < 4; ++i) {
                if (!jc[i].is_array() || jc[i].size() != 2) return {false, "bad corner"};
                corners[i * 2] = jc[i][0].get<double>();
                corners[i * 2 + 1] = jc[i][1].get<double>();
            }
            engine.set_corner_pin(id, corners);
            return {true, {}};
        }
```

Añadir `#include <array>` si falta.

- [ ] **Step 4: Compilar y correr**

Run: `"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "*corner*,*bridge*"`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/src/bridge_commands.cpp host/tests/test_bridge_commands.cpp
git commit -m "feat(host): bridge commands preview_corner_pin + set_corner_pin_live"
```

---

### Task 7: Filtro shader real + registro (plugin build; smoke)

**Files:**
- Create: `host/data/shaders/corner_pin.effect`
- Modify: `host/src/real_obs_backend.cpp` (impl real de `set_corner_pin` + creación del filtro; registrar en `Visual`)
- Modify: `host/src/real_obs_backend.h` (guardar el handle del filtro warp en `Visual`)
- Modify: `host/CMakeLists.txt` o el paso de instalación (empaquetar `data/shaders/corner_pin.effect`)

**Interfaces:**
- Consumes: `corner_pin_sample_matrix` (Task 1), el wrapper `Visual` (scene+item+filter) de `real_obs_backend.cpp`.
- Produces: `RealObsBackend::set_corner_pin` crea/actualiza un filtro `spectra_cornerpin` sobre el source interno con la matriz de muestreo.

Sin test unitario (requiere GPU de OBS); se verifica en el smoke (Task 11). Cada step es de implementación + build del plugin.

- [ ] **Step 1: Escribir el `.effect`**

Crear `host/data/shaders/corner_pin.effect`:

```hlsl
uniform float4x4 ViewProj;
uniform texture2d image;
uniform float3 cp_row0;   // sample matrix rows (dest uv -> source uv), row-major
uniform float3 cp_row1;
uniform float3 cp_row2;

sampler_state def_sampler {
    Filter   = Linear;
    AddressU = Clamp;
    AddressV = Clamp;
};

struct VertData { float4 pos : POSITION; float2 uv : TEXCOORD0; };

VertData VSDefault(VertData v) {
    VertData o;
    o.pos = mul(float4(v.pos.xyz, 1.0), ViewProj);
    o.uv = v.uv;
    return o;
}

float4 PSCornerPin(VertData v) : TARGET {
    float3 h = float3(v.uv, 1.0);
    float u = dot(cp_row0, h);
    float vv = dot(cp_row1, h);
    float w = dot(cp_row2, h);
    float2 src = float2(u / w, vv / w);
    if (src.x < 0.0 || src.x > 1.0 || src.y < 0.0 || src.y > 1.0)
        return float4(0.0, 0.0, 0.0, 0.0);   // outside the quad -> transparent
    return image.Sample(def_sampler, src);
}

technique Draw {
    pass {
        vertex_shader = VSDefault(v);
        pixel_shader  = PSCornerPin(v);
    }
}
```

- [ ] **Step 2: Guardar el handle del filtro en `Visual`**

En `host/src/real_obs_backend.h`, en la struct `Visual` (junto a `filter`/`scene`/`item`), añadir:

```cpp
        obs_source_t* warp{nullptr};   // spectra_cornerpin filter (lazy)
```

- [ ] **Step 3: Registrar el source-info del filtro y aplicar la matriz**

En `host/src/real_obs_backend.cpp`, implementar un filtro shader `spectra_cornerpin`:

Registro (`obs_source_info` de tipo filtro de vídeo), con un struct de datos que guarda el `gs_effect_t*` (cargado una vez con `obs_module_file("shaders/corner_pin.effect")` + `gs_effect_create_from_file`, graphics-locked) y las 9 floats de la matriz de muestreo:

```cpp
struct CornerPinFilter {
    gs_effect_t* effect{nullptr};
    float rows[9]{1, 0, 0, 0, 1, 0, 0, 0, 1};   // sample matrix, row-major
};
// video_render: gs_effect_set_vec3 sobre los params "cp_row0/1/2" desde rows,
// luego obs_source_process_filter_begin -> gs technique -> _end con el effect.
// El video_render lee rows cada frame; set_corner_pin solo actualiza rows.
```

Registrar el tipo al arranque del módulo (junto a `register_bus_source`). Reemplazar el stub de `set_corner_pin`:

```cpp
void RealObsBackend::set_corner_pin(SourceHandle h, const CornerPin& c) {
    if (!h) return;
    obs_source_t* inner = src(h);
    Visual& v = visuals_[inner];
    // The Visual wrapper (scene+item+opacity filter) is created by set_geometry,
    // which runs first (ordering contract). Add the warp filter lazily.
    if (!v.warp) {
        v.warp = obs_source_create("spectra_cornerpin", "spectra_warp", nullptr, nullptr);
        obs_source_filter_add(inner, v.warp);
        obs_source_release(v.warp);
    }
    auto m = corner_pin_sample_matrix(c);   // std::array<float,9>
    auto* data = static_cast<CornerPinFilter*>(obs_obj_get_data(v.warp));
    for (int i = 0; i < 9; ++i) data->rows[i] = m[i];   // read by video_render
}
```

Añadir `#include <spectra_host/corner_pin.h>`. Liberar `v.warp` en el teardown del `Visual` (junto a `scene`/`filter`).

- [ ] **Step 4: Empaquetar el shader y compilar el plugin**

Añadir `data/shaders/corner_pin.effect` a la lista de datos instalados (junto a `panel.html`, `audio/beep.wav`).

Run: build del plugin (receta de `state.md`):
```
"C:\Program Files\CMake\bin\cmake" --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Expected: compila `spectra-obs.dll` sin errores.

- [ ] **Step 5: Commit**

```bash
git add host/data/shaders/corner_pin.effect host/src/real_obs_backend.cpp host/src/real_obs_backend.h host/CMakeLists.txt
git commit -m "feat(host): spectra_cornerpin shader filter + real set_corner_pin"
```

---

### Task 8: Módulo puro corner_pin_editor.mjs

**Files:**
- Create: `host/data/ui/corner_pin_editor.mjs`
- Create: `host/data/ui/corner_pin_editor.test.mjs`

**Interfaces:**
- Produces: `identityCorners()` → `[[0,0],[1,0],[1,1],[0,1]]`; `isIdentity(corners)`; `hitTest(corners, px, py, radius)` → índice 0..3 o -1; `dragCorner(corners, index, nx, ny)` → nuevas corners con la esquina `index` movida a `(nx,ny)` clampeada a `[0,1]`; `cornersEqual(a, b)`.

- [ ] **Step 1: Escribir los tests que fallan**

Crear `host/data/ui/corner_pin_editor.test.mjs`:

```javascript
import { test } from "node:test";
import assert from "node:assert/strict";
import { identityCorners, isIdentity, hitTest, dragCorner, cornersEqual } from "./corner_pin_editor.mjs";

test("identityCorners is the unit quad", () => {
  assert.deepEqual(identityCorners(), [[0, 0], [1, 0], [1, 1], [0, 1]]);
  assert.equal(isIdentity(identityCorners()), true);
});

test("hitTest picks the nearest corner within radius", () => {
  const c = identityCorners();
  assert.equal(hitTest(c, 0.01, 0.01, 0.05), 0);   // near tl
  assert.equal(hitTest(c, 0.99, 0.99, 0.05), 2);   // near br
  assert.equal(hitTest(c, 0.5, 0.5, 0.05), -1);    // center: no hit
});

test("dragCorner moves one corner and clamps to [0,1]", () => {
  const c = identityCorners();
  const moved = dragCorner(c, 0, 0.3, 0.2);
  assert.deepEqual(moved[0], [0.3, 0.2]);
  assert.deepEqual(moved[1], [1, 0]);              // others untouched
  const clamped = dragCorner(c, 0, -0.5, 1.5);
  assert.deepEqual(clamped[0], [0, 1]);            // clamped
  assert.equal(isIdentity(moved), false);
});

test("cornersEqual compares with tolerance", () => {
  assert.equal(cornersEqual(identityCorners(), identityCorners()), true);
  assert.equal(cornersEqual(identityCorners(), dragCorner(identityCorners(), 0, 0.1, 0)), false);
});
```

- [ ] **Step 2: Correr y ver fallar**

Run: `node --test host/data/ui/corner_pin_editor.test.mjs`
Expected: FAIL — módulo inexistente.

- [ ] **Step 3: Implementar el módulo**

Crear `host/data/ui/corner_pin_editor.mjs`:

```javascript
// Pure corner-pin editor math: no DOM, no Preact. Corners are [[x,y]*4] in
// tl,tr,br,bl order, normalized to [0,1] of the source frame.
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);

export function identityCorners() {
  return [[0, 0], [1, 0], [1, 1], [0, 1]];
}

export function cornersEqual(a, b, eps = 1e-9) {
  for (let i = 0; i < 4; i++)
    if (Math.abs(a[i][0] - b[i][0]) > eps || Math.abs(a[i][1] - b[i][1]) > eps) return false;
  return true;
}

export function isIdentity(c) {
  return cornersEqual(c, identityCorners());
}

// Nearest corner within `radius` (normalized units); -1 if none.
export function hitTest(corners, px, py, radius) {
  let best = -1, bestD = radius * radius;
  for (let i = 0; i < 4; i++) {
    const dx = corners[i][0] - px, dy = corners[i][1] - py;
    const d = dx * dx + dy * dy;
    if (d <= bestD) { bestD = d; best = i; }
  }
  return best;
}

// Return a new corners array with corner `index` moved to (nx,ny), clamped.
export function dragCorner(corners, index, nx, ny) {
  return corners.map((p, i) => (i === index ? [clamp01(nx), clamp01(ny)] : [p[0], p[1]]));
}
```

- [ ] **Step 4: Correr y pasar**

Run: `node --test host/data/ui/corner_pin_editor.test.mjs`
Expected: PASS los 4 tests.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/corner_pin_editor.mjs host/data/ui/corner_pin_editor.test.mjs
git commit -m "feat(ui): pure corner-pin editor module"
```

---

### Task 9: Panel Warp + wiring de pestañas

**Files:**
- Create: `host/data/ui/warp.js`
- Modify: `host/data/ui/layout.mjs` (`resolveBottomTab` gana `canWarp`)
- Modify: `host/data/ui/layout.test.mjs`
- Modify: `host/data/ui/app.js` (tab button + branch + `warpAvailable` + `postCmd` + string `tab_warp` en el objeto `S`)
- Modify: `host/data/ui/strings.json` (clave `tab_warp`, junto a `tab_waveform`)

**Interfaces:**
- Consumes: `corner_pin_editor.mjs` (Task 8), `resolveBottomTab` (layout.mjs), `postCmd` (app.js).
- Produces: `warpAvailable(st)` (cue seleccionada de vídeo/imagen), `WarpPanel` (canvas + handles + Reset + toggle Preview), `resolveBottomTab(chosen, canTimeline, canWaveform, canWarp)`.

- [ ] **Step 1: Test de layout que falla**

Añadir a `host/data/ui/layout.test.mjs`:

```javascript
test("resolveBottomTab honors warp only when available", () => {
  assert.equal(resolveBottomTab("warp", false, false, true), "warp");
  assert.equal(resolveBottomTab("warp", false, false, false), "inspector");
});
```

- [ ] **Step 2: Correr y ver fallar**

Run: `node --test host/data/ui/layout.test.mjs`
Expected: FAIL — `resolveBottomTab` ignora el 4º arg.

- [ ] **Step 3: Extender resolveBottomTab**

En `host/data/ui/layout.mjs`, reemplazar la firma y añadir la rama warp:

```javascript
export function resolveBottomTab(chosen, canTimeline, canWaveform, canWarp) {
  if (chosen === "timeline") return canTimeline ? "timeline" : "inspector";
  if (chosen === "waveform") return canWaveform ? "waveform" : "inspector";
  if (chosen === "warp") return canWarp ? "warp" : "inspector";
  if (chosen === "buses") return "buses";
  return "inspector";
}
```

Run: `node --test host/data/ui/layout.test.mjs` → PASS.

- [ ] **Step 4: Crear el panel Warp**

Crear `host/data/ui/warp.js` — componente Preact (mismo estilo que `waveform.js`): dibuja el cuadro unidad con diagonales de referencia en un `<canvas>`, los 4 handles desde `corners`, gestiona el arrastre (`hitTest`/`dragCorner` de `corner_pin_editor.mjs`) mapeando píxeles↔normalizado, emite `set_corner_pin_live` en cada movimiento (throttle con `requestAnimationFrame`, last-write-wins) y `edit_cue` al soltar; botón Reset (identidad + `edit_cue`); toggle "Preview on output". Formas exactas de los `postCmd` (claves):
- `postCmd("set_corner_pin_live", { cue_id: cue.id, corners })` durante el arrastre.
- `postCmd("preview_corner_pin", { cue_id: cue.id, on })` en el toggle.
- `postCmd("edit_cue", { cue: { ...cue, params: { ...cue.params, corners } } })` al soltar (`edit_cue` toma el objeto cue completo bajo la clave `cue`, no `cue_id`).

Exporta:

```javascript
export function warpAvailable(st) {
  if (!st.show) return false;
  const cue = findCue(st.show, st.playheads[st.activeListId]);
  return !!cue && (cue.type === "video" || cue.type === "image");
}
export function WarpPanel({ st, postCmd }) { /* canvas + handles + Reset + preview toggle */ }
```

Las corners iniciales salen de `cue.params.corners` (o `identityCorners()` si ausente). En el commit al soltar, si `isIdentity(corners)` omitir la clave `params.corners` (no ensuciar el show con la identidad).

- [ ] **Step 5: Wire en app.js**

En `host/data/ui/app.js`:
- Import: `import { WarpPanel, warpAvailable } from "/warp.js";`
- Tras `const canWaveform = waveformAvailable(st);` añadir `const canWarp = warpAvailable(st);`
- Cambiar `resolveBottomTab(uiState.bottomTab, canTimeline, canWaveform)` por `resolveBottomTab(uiState.bottomTab, canTimeline, canWaveform, canWarp)`
- Añadir el botón de pestaña junto al de waveform:
  ```javascript
  ${canWarp ? html`<button class=${tab === "warp" ? "active" : ""}
    onClick=${() => setBottomTab("warp")}>${S.tab_warp}</button>` : null}
  ```
- Añadir la rama de contenido junto a `tab === "waveform"`:
  ```javascript
  : tab === "warp"
  ? html`<${WarpPanel} st=${st} postCmd=${postCmd} />`
  ```
- Añadir `"tab_warp": "Warp"` a `host/data/ui/strings.json` y al objeto `S` de `app.js`, junto a `tab_waveform` en ambos.

- [ ] **Step 6: Verificación de humo de UI (offline rápido)**

Run: `node --test host/data/ui/corner_pin_editor.test.mjs host/data/ui/layout.test.mjs`
Expected: PASS. (El render del panel se ejercita en la sonda CDP, Task 10.)

- [ ] **Step 7: Commit**

```bash
git add host/data/ui/warp.js host/data/ui/layout.mjs host/data/ui/layout.test.mjs host/data/ui/app.js host/data/ui/strings.json
git commit -m "feat(ui): warp panel tab + corner-pin editor wiring"
```

---

### Task 10: dev_server + sonda CDP

**Files:**
- Modify: `host/tools/dev_server.py`
- Create: `host/tools/debug/probe_corner_pin.py`

**Interfaces:**
- Consumes: comandos `set_corner_pin_live`, `preview_corner_pin`, `edit_cue` (dev_server ya soporta `edit_cue`/`select`).
- Produces: dev_server registra `set_corner_pin_live` en `/api/lastpost` y refleja `corners` de `edit_cue` en el snapshot; `preview_corner_pin` aceptado (no-op de estado). Sonda que arranca dev_server, abre CDP headless, selecciona una cue de vídeo, arrastra un handle y verifica los POST.

- [ ] **Step 1: dev_server acepta los comandos nuevos**

En `host/tools/dev_server.py`, junto a `elif cmd.get("cmd") == "seek_cue":`, añadir:

```python
            elif cmd.get("cmd") == "set_corner_pin_live":
                # Live warp: record it; no snapshot mutation (ephemeral).
                pass
            elif cmd.get("cmd") == "preview_corner_pin":
                pass
```

(El registro en `/api/lastpost` ya lo hace el manejador POST genérico — `LAST_POST`, `dev_server.py:32`. El fixture por defecto ya trae una cue de vídeo, `c2` "Titles" `type:"video"` — usarla como diana, sin tocar el fixture. `edit_cue` ya persiste `params` genéricamente en el snapshot servido, así que `params.corners` se refleja sin cambios extra.)

- [ ] **Step 2: Escribir la sonda**

Crear `host/tools/debug/probe_corner_pin.py` siguiendo el patrón de `probe_active_cues.py` / `probe_cue_add_palette.py`:
- Lanzar dev_server, Chrome headless `--window-size 1400,1400`, navegar fresco.
- Seleccionar la cue de vídeo `c2` (`select`), abrir la pestaña Warp.
- Simular un arrastre de un handle del canvas (mousedown → mousemove → mouseup con navegación fresca antes del gesto — trampa de sesión 28).
- Aserciones vía `/api/lastpost`: durante el arrastre hubo `set_corner_pin_live`; al soltar hubo `edit_cue` con `params.corners`; el toggle Preview emitió `preview_corner_pin`.

- [ ] **Step 3: Correr la sonda**

Run: `python host/tools/debug/probe_corner_pin.py`
Expected: PASS todas las aserciones.

- [ ] **Step 4: Commit**

```bash
git add host/tools/dev_server.py host/tools/debug/probe_corner_pin.py
git commit -m "test(ui): dev_server support + CDP probe for corner-pin"
```

---

### Task 11: Deploy + smoke en OBS real

**Files:** ninguno de código; despliegue.

- [ ] **Step 1: Build limpio del plugin + tests verdes**

Run (en orden):
```
"C:\Program Files\CMake\bin\cmake" --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe
"C:\Program Files\CMake\bin\cmake" --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe
"C:\Program Files\CMake\bin\cmake" --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Expected: todos PASS; `spectra-obs.dll` fresco. Verificar timestamp del dll POSTERIOR al fin del build (lección sesión 63: no desplegar un dll viejo).

- [ ] **Step 2: Desplegar dll + data + UI**

Cerrar OBS **con gracia** (no `Stop-Process -Force`; lección sesión 64). Copiar a `%ProgramData%\obs-studio\plugins\spectra-obs\`:
- `bin\64bit\spectra-obs.dll` (backup con fecha del anterior primero)
- `data\shaders\corner_pin.effect`
- `data\` UI: `warp.js`, `corner_pin_editor.mjs`, `layout.mjs`, `app.js`, `strings.json`

Relanzar OBS; elegir **Ejecutar normalmente** si aparece el diálogo (no Modo Seguro).

- [ ] **Step 3: Smoke del usuario**

Guion: seleccionar una cue de vídeo → pestaña Warp → Preview on output → arrastrar una esquina → ver la imagen deformarse en el program de OBS en tiempo real → soltar → verificar que persiste (guardar show, recargar) → Reset vuelve a rectángulo. Repetir con una cue de imagen. Confirmar que Preview off restaura la salida.

- [ ] **Step 4: Registrar en state.md y commit de cierre**

Entrada en History (sesión) + marcar el punto 4 del plan como hecho tras el OK del usuario.

```bash
git add state.md
git commit -m "docs: record corner-pin done (plan point 4)"
```

---

## Notas de verificación (self-review)

- Cobertura del spec: modelo de datos (T1,T2), homografía (T1), shader+seam (T3,T7), frontera core/host (T4,T5), preview aislado + audio silenciado por pause (T5), comandos de bridge + hilo del engine (T6), editor UI + resolveBottomTab canWarp (T8,T9), dev_server + sonda (T10), smoke real (T11). Limitación clamp `[0,1]`: aplicada en `dragCorner` (T8).
- El plugin build (real backend) solo queda verde tras T7; T1–T6 se validan contra la host-test lib (FakeObsBackend), gate correcto por tarea.
- Setup de tests fijado contra el código real (gap-check 2): T4 usa `BusFixture`/`f.member()` (vídeo) y `ChannelPool(50,55)`/`channels[50]` (imagen), target en `c.target`; T6 usa `EngineFixture`+`two_cue_show()`. `GeometryParams` no tiene init posicional (añadir campo seguro). `two_cue_show`/`EngineFixture`/`BusFixture` ya existen en sus archivos.
- Convención de clave: los comandos usan `cue_id` (lo que lee `need_cue()`); `edit_cue` usa el objeto `cue` completo. El dev_server ya expone `/api/lastpost` y trae la cue de vídeo `c2` en el fixture.
