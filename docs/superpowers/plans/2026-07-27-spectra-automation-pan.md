# Automation lanes + lane de pan — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Generalizar el envelope de volumen a un sistema de automation lanes por cue y añadir una lane de pan (balance estéreo) que recorre el clip.

**Architecture:** El volumen (ya existente) se migra a una lane `volume`; se añade una lane `pan`. El modelo genérico (`AutomationLane`) vive en `AudioParams` (host); `audio_cue`/`video_cue` resuelven las lanes conocidas a vectores en `MediaSettings`; `MediaPlayback::update()` compone volumen (multiplicativo) y pan (absoluto, on-change) por tick. La UI generaliza el editor de onda a un selector de lane activa. Core y dev_server no se tocan.

**Tech Stack:** C++17 (host, Catch2), JS ESM sin framework (UI, node:test), CDP probe (Python), CMake + Visual Studio 2022, OBS plugin.

## Global Constraints

- Cada archivo nuevo empieza con `// SPDX-License-Identifier: GPL-3.0`.
- Comentarios de código en inglés; sin nombres de producto de terceros en el código.
- Core (`core/`) y `host/tools/dev_server.py` NO se modifican.
- Build de tests: anteponer `C:\Program Files\CMake\bin` al PATH; usar rutas absolutas o `-S`/`-B`.
- Tests host: `cmake -S host -B host/build` + `cmake --build host/build --config Debug`, ejecutar `host\build\Debug\spectra-host-tests.exe`.
- Tests UI node: `node <archivo>.test.mjs` desde `host/data/ui`.
- TDD: test que falla → mínimo para pasar → verde → commit. Commits frecuentes en inglés.
- `EnvPoint` pasa de `{pos, level}` a `{pos, value}` (campo genérico).

---

### Task 1: `envelope_interp` + refactor de `envelope_gain` + rename `level→value`

**Files:**
- Modify: `host/include/spectra_host/envelope.h`
- Modify: `host/src/envelope.cpp`
- Modify: `host/src/audio_params.cpp:70-71` (usa `lv`; el campo del push cambia a `value`)
- Modify: `host/tests/test_audio_params.cpp:214-215` (`.level` → `.value`)
- Test: `host/tests/test_envelope.cpp` (existente; añadir casos de `envelope_interp`)

**Interfaces:**
- Produces: `struct EnvPoint { spectra::Ms pos; double value; };`
- Produces: `double envelope_interp(const std::vector<EnvPoint>& pts, spectra::Ms pos)` — requiere `!pts.empty()`; sin clamp; antes del primero → primer `value`; después del último → último; coincidentes → gana el posterior; interp lineal en medio.
- Produces: `double envelope_gain(const std::vector<EnvPoint>& pts, spectra::Ms pos)` — vacío → 1.0; else `clamp(envelope_interp, 0, 1)` (firma sin cambios).

- [ ] **Step 1: Escribir el test que falla para `envelope_interp`**

En `host/tests/test_envelope.cpp`, añadir:

```cpp
TEST_CASE("envelope_interp: no clamp, holds ends, linear middle", "[envelope]") {
    using namespace spectra;
    std::vector<host::EnvPoint> p = {{Ms{0}, -1.0}, {Ms{1000}, 1.0}};
    REQUIRE(host::envelope_interp(p, Ms{-10}) == Catch::Approx(-1.0));  // before first
    REQUIRE(host::envelope_interp(p, Ms{2000}) == Catch::Approx(1.0));  // after last
    REQUIRE(host::envelope_interp(p, Ms{500}) == Catch::Approx(0.0));   // midpoint, no clamp
}

TEST_CASE("envelope_interp: coincident points, later wins", "[envelope]") {
    using namespace spectra;
    std::vector<host::EnvPoint> p = {{Ms{500}, 0.2}, {Ms{500}, 0.9}};
    REQUIRE(host::envelope_interp(p, Ms{500}) == Catch::Approx(0.9));
}

TEST_CASE("envelope_gain still clamps to [0,1] and 1.0 when empty", "[envelope]") {
    using namespace spectra;
    REQUIRE(host::envelope_gain({}, Ms{0}) == Catch::Approx(1.0));
    std::vector<host::EnvPoint> p = {{Ms{0}, 2.0}, {Ms{1000}, -1.0}};
    REQUIRE(host::envelope_gain(p, Ms{0}) == Catch::Approx(1.0));    // 2.0 clamped
    REQUIRE(host::envelope_gain(p, Ms{1000}) == Catch::Approx(0.0)); // -1.0 clamped
}
```

- [ ] **Step 2: Ejecutar y verificar que no compila / falla**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "[envelope]"`
Expected: error de compilación (`envelope_interp` no declarado) o casos existentes rojos por `value`.

- [ ] **Step 3: Renombrar el campo y declarar `envelope_interp` en el header**

Reemplazar `host/include/spectra_host/envelope.h` cuerpo (líneas 9-19) por:

```cpp
// One automation point: a value at an absolute file position. Meaning of value
// depends on the lane target (volume 0..1, pan -1..+1).
struct EnvPoint {
    spectra::Ms pos{0};
    double value{1.0};
};

// Linear interpolation over sorted points. Requires at least one point. Before
// the first / after the last point holds that end point's value. Two points at
// the same pos: the later one wins. No clamping.
double envelope_interp(const std::vector<EnvPoint>& pts, spectra::Ms pos);

// Volume multiplier at file position `pos`. Empty -> 1.0; otherwise
// envelope_interp clamped to [0,1].
double envelope_gain(const std::vector<EnvPoint>& pts, spectra::Ms pos);
```

- [ ] **Step 4: Implementar en `envelope.cpp`**

Reemplazar `host/src/envelope.cpp` cuerpo (líneas 6-23) por:

```cpp
static double clamp01(double v) { return v < 0.0 ? 0.0 : v > 1.0 ? 1.0 : v; }

double envelope_interp(const std::vector<EnvPoint>& p, spectra::Ms pos) {
    if (pos <= p.front().pos) return p.front().value;
    if (pos >= p.back().pos) return p.back().value;
    for (std::size_t i = 1; i < p.size(); ++i) {
        if (pos <= p[i].pos) {
            const EnvPoint& a = p[i - 1];
            const EnvPoint& b = p[i];
            long long span = (b.pos - a.pos).count();
            if (span <= 0) return b.value;   // coincident -> later wins
            double t = static_cast<double>((pos - a.pos).count()) / static_cast<double>(span);
            return a.value + (b.value - a.value) * t;
        }
    }
    return p.back().value;
}

double envelope_gain(const std::vector<EnvPoint>& p, spectra::Ms pos) {
    if (p.empty()) return 1.0;
    return clamp01(envelope_interp(p, pos));
}
```

- [ ] **Step 5: Ajustar los usos de `.level`**

En `host/src/audio_params.cpp:70-71`, la variable local `lv` se conserva; solo cambia el campo del push:

```cpp
            p.volume_envelope.push_back(EnvPoint{Ms{ms}, lv});
```
pasa a (el campo del struct ya es `value`, la construcción es posicional, así que **no cambia**). Verificar que compila; si algún `.level` explícito queda, cambiarlo a `.value`.

En `host/tests/test_audio_params.cpp:214-215`:

```cpp
    REQUIRE(p.volume_envelope[1].value == Catch::Approx(0.0));   // -0.3 clamped
    REQUIRE(p.volume_envelope[3].value == Catch::Approx(1.0));   // 2.0 clamped
```

> Nota: `p.volume_envelope` sigue existiendo hasta la Task 2 (que lo reemplaza por `automation`). Este paso solo arregla el rename para que el build quede verde entre tasks.

- [ ] **Step 6: Ejecutar y verificar verde**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "[envelope]"`
Expected: PASS.

- [ ] **Step 7: Commit**

```bash
git add host/include/spectra_host/envelope.h host/src/envelope.cpp host/src/audio_params.cpp host/tests/test_envelope.cpp host/tests/test_audio_params.cpp
git commit -m "refactor(host): extract envelope_interp, rename EnvPoint.level->value"
```

---

### Task 2: modelo `AutomationLane` + registro + parse + retrocompat

**Files:**
- Modify: `host/include/spectra_host/audio_params.h`
- Modify: `host/src/audio_params.cpp`
- Test: `host/tests/test_audio_params.cpp`

**Interfaces:**
- Consumes: `EnvPoint{pos,value}` (Task 1).
- Produces: `struct AutomationLane { std::string target; std::vector<EnvPoint> points; };`
- Produces: `std::vector<AutomationLane> AudioParams::automation;` (reemplaza `volume_envelope`).
- Produces: `std::optional<std::pair<double,double>> automation_target_range(const std::string& target);` — `volume`→{0,1}, `pan`→{-1,1}, otro→`nullopt`.
- Produces: `std::vector<EnvPoint> lane_points(const std::vector<AutomationLane>& lanes, const std::string& target);` — puntos de esa lane, o vacío.

- [ ] **Step 1: Escribir tests que fallan**

En `host/tests/test_audio_params.cpp`, reemplazar el test de `volume_envelope` (líneas ~208-224) por:

```cpp
TEST_CASE("automation: parses lanes, clamps by target, sorts", "[audio_params]") {
    using namespace spectra;
    Cue c; c.type = "audio";
    c.params = {{"automation", {
        {{"target", "volume"}, {"points", {{2000, 0.5}, {0, 1.0}, {1000, 2.0}}}},
        {{"target", "pan"},    {"points", {{0, -2.0}, {1000, 0.5}}}}}}};
    host::AudioParams p = host::audio_params_from_cue(c);
    auto vol = host::lane_points(p.automation, "volume");
    REQUIRE(vol.size() == 3);
    REQUIRE(vol[0].pos == Ms{0});                  // sorted ascending
    REQUIRE(vol[1].value == Catch::Approx(1.0));   // 2.0 at pos 1000, clamped to [0,1]
    REQUIRE(vol[2].pos == Ms{2000});
    REQUIRE(vol[2].value == Catch::Approx(0.5));
    auto pan = host::lane_points(p.automation, "pan");
    REQUIRE(pan.size() == 2);
    REQUIRE(pan[0].value == Catch::Approx(-1.0));   // -2.0 clamped to [-1,1]
}

TEST_CASE("automation: duplicate target first wins, unknown ignored", "[audio_params]") {
    using namespace spectra;
    Cue c; c.type = "audio";
    c.params = {{"automation", {
        {{"target", "volume"}, {"points", {{0, 0.3}}}},
        {{"target", "volume"}, {"points", {{0, 0.9}}}},
        {{"target", "opacity"}, {"points", {{0, 0.5}}}}}}};
    host::AudioParams p = host::audio_params_from_cue(c);
    REQUIRE(host::lane_points(p.automation, "volume").at(0).value == Catch::Approx(0.3));
    REQUIRE(host::lane_points(p.automation, "opacity").empty());   // unknown dropped
}

TEST_CASE("automation: legacy volume_envelope maps to a volume lane", "[audio_params]") {
    using namespace spectra;
    Cue c; c.type = "audio";
    c.params = {{"volume_envelope", {{2000, 0.5}, {0, 1.0}, {1000, -0.3}}}};
    host::AudioParams p = host::audio_params_from_cue(c);
    auto vol = host::lane_points(p.automation, "volume");
    REQUIRE(vol.size() == 3);
    REQUIRE(vol[0].pos == Ms{0});
    REQUIRE(vol[1].value == Catch::Approx(0.0));   // -0.3 clamped
}

TEST_CASE("automation: absent -> no lanes", "[audio_params]") {
    using namespace spectra;
    Cue c; c.type = "audio"; c.params = {{"file", "a.wav"}};
    host::AudioParams p = host::audio_params_from_cue(c);
    REQUIRE(p.automation.empty());
}
```

- [ ] **Step 2: Ejecutar y verificar que falla**

Run: `cmake --build host/build --config Debug` (fallará: `automation`, `lane_points` no existen).

- [ ] **Step 3: Declarar el modelo en el header**

En `host/include/spectra_host/audio_params.h`, reemplazar la línea 44 (`std::vector<EnvPoint> volume_envelope;`) por:

```cpp
    // Automation lanes (spec 2026-07-27). Each lane targets a parameter; points
    // are absolute file ms. Empty = no automation. Legacy volume_envelope in
    // params is read as a volume lane (retrocompat).
    std::vector<AutomationLane> automation;
```

Y antes de `struct AudioParams` (tras `struct Send`, línea ~20), añadir:

```cpp
struct AutomationLane {
    std::string target;
    std::vector<EnvPoint> points;
};
```

Al final del namespace (antes del `}  // namespace`), declarar:

```cpp
std::optional<std::pair<double, double>> automation_target_range(const std::string& target);
std::vector<EnvPoint> lane_points(const std::vector<AutomationLane>& lanes, const std::string& target);
```

Añadir `#include <utility>` a los includes.

- [ ] **Step 4: Implementar en `audio_params.cpp`**

Reemplazar el bloque `volume_envelope` (líneas 64-75) por el parse de `automation` + retrocompat:

```cpp
    // Automation lanes (spec 2026-07-27). One lane per known target (first wins),
    // unknown targets dropped, points clamped to the target range and sorted.
    auto parse_points = [](const nlohmann::json& arr, double lo, double hi) {
        std::vector<EnvPoint> pts;
        for (const auto& pt : arr) {
            if (!pt.is_array() || pt.size() < 2) continue;
            long long ms = pt[0].get<long long>();
            double v = pt[1].get<double>();
            if (ms < 0) ms = 0;
            v = v < lo ? lo : v > hi ? hi : v;
            pts.push_back(EnvPoint{Ms{ms}, v});
        }
        std::sort(pts.begin(), pts.end(),
                  [](const EnvPoint& a, const EnvPoint& b) { return a.pos < b.pos; });
        return pts;
    };
    auto has_lane = [&p](const std::string& t) {
        for (const auto& l : p.automation) if (l.target == t) return true;
        return false;
    };
    if (j.contains("automation") && j["automation"].is_array()) {
        for (const auto& lane : j["automation"]) {
            if (!lane.is_object() || !lane.contains("target") || !lane.contains("points")) continue;
            std::string target = lane["target"].get<std::string>();
            auto range = automation_target_range(target);
            if (!range || has_lane(target)) continue;   // unknown or duplicate
            p.automation.push_back(
                AutomationLane{target, parse_points(lane["points"], range->first, range->second)});
        }
    } else if (j.contains("volume_envelope") && j["volume_envelope"].is_array()) {
        auto range = *automation_target_range("volume");
        p.automation.push_back(
            AutomationLane{"volume", parse_points(j["volume_envelope"], range.first, range.second)});
    }
```

Y añadir las dos funciones libres antes del cierre del namespace:

```cpp
std::optional<std::pair<double, double>> automation_target_range(const std::string& target) {
    // Registry of automatable targets. Future visual targets (opacity, position,
    // scale) go here when wired; for now only audio lanes are live.
    if (target == "volume") return std::make_pair(0.0, 1.0);
    if (target == "pan") return std::make_pair(-1.0, 1.0);
    return std::nullopt;
}

std::vector<EnvPoint> lane_points(const std::vector<AutomationLane>& lanes,
                                  const std::string& target) {
    for (const auto& l : lanes) if (l.target == target) return l.points;
    return {};
}
```

- [ ] **Step 5: Ejecutar y verificar verde**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "[audio_params]"`
Expected: PASS. (Este paso rompe `audio_cue.cpp`/`video_cue.cpp` que aún usan `params_.volume_envelope`; se arregla en Task 3. Si el build falla por eso, continuar a Task 3 antes de correr toda la suite — o comentar temporalmente esas dos líneas. Preferible encadenar Task 3 sin commit intermedio si el build no enlaza.)

> Para mantener el build verde entre commits: en este mismo paso, actualizar `audio_cue.cpp:38` y `video_cue.cpp:42` a `s.volume_envelope = lane_points(params_.automation, "volume");` (la lane de pan se añade en Task 3). Así la suite enlaza.

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/audio_params.h host/src/audio_params.cpp host/src/audio_cue.cpp host/src/video_cue.cpp host/tests/test_audio_params.cpp
git commit -m "feat(host): automation lanes model with target registry and legacy volume_envelope retrocompat"
```

---

### Task 3: seam `set_source_balance` + `MediaSettings.pan_envelope` + resolución en cues

**Files:**
- Modify: `host/include/spectra_host/obs_backend.h` (MediaSettings + interfaz)
- Modify: `host/tests/fake_obs_backend.h`
- Modify: `host/src/real_obs_backend.cpp` (impl + atenuación en `on_member_audio`)
- Modify: `host/src/real_obs_backend.h` (declaración override)
- Modify: `host/src/audio_cue.cpp:38`, `host/src/video_cue.cpp:42`
- Test: `host/tests/test_media_playback.cpp` (ya usa `FakeObsBackend`; los tests se listan explícitamente en `host/CMakeLists.txt`, así se evita crear archivo y tocar el CMake)

**Interfaces:**
- Produces: `virtual void ObsBackend::set_source_balance(SourceHandle, float pan) = 0;` (pan -1..+1).
- Produces: `MediaSettings.pan_envelope` (`std::vector<EnvPoint>`), junto al `volume_envelope` existente.
- Consumes: `lane_points` (Task 2).

- [ ] **Step 1: Test que falla para el seam en el fake**

En `host/tests/test_media_playback.cpp` (que ya incluye `fake_obs_backend.h`), añadir:

```cpp
TEST_CASE("fake set_source_balance records per-source balance", "[media_playback]") {
    FakeObsBackend obs;
    auto h = obs.create_media_source("m", {}, [] {});
    obs.set_source_balance(h, -0.5f);
    REQUIRE(obs.rec(h)->source_balance == Catch::Approx(-0.5f));
}
```

- [ ] **Step 2: Ejecutar y verificar que falla**

Run: `cmake --build host/build --config Debug` (fallará: método abstracto no implementado / `source_balance` no existe).

- [ ] **Step 3: Declarar el seam y el campo de MediaSettings**

En `host/include/spectra_host/obs_backend.h`: junto a `set_bus_balance` (línea ~156) añadir en la sección de miembros (no de bus), cerca de `set_source_master` (147):

```cpp
    // Per-source stereo balance -1..+1 (0 centered), applied to the cue's member
    // in the bus mix (spec 2026-07-27).
    virtual void set_source_balance(SourceHandle, float pan) = 0;
```

En `MediaSettings` (donde está `volume_envelope`, línea 39), añadir debajo:

```cpp
    std::vector<EnvPoint> pan_envelope;      // -1..+1 balance over file ms
```

- [ ] **Step 4: Implementar en el fake**

En `host/tests/fake_obs_backend.h`, en `SourceRec` (tras `float balance{0.0f};`, línea 39) añadir:

```cpp
        float source_balance{0.0f};   // per-source pan (set_source_balance)
```

Y junto a `set_source_master` (línea 146) añadir:

```cpp
    void set_source_balance(SourceHandle h, float pan) override { if (h) rec(h)->source_balance = pan; }
```

- [ ] **Step 5: Implementar en el real backend (seam + atenuación en el mix)**

En `host/src/real_obs_backend.h`, añadir el override:

```cpp
    void set_source_balance(SourceHandle, float pan) override;
```

En `host/src/real_obs_backend.cpp`, junto a `set_source_master` añadir:

```cpp
void RealObsBackend::set_source_balance(SourceHandle h, float pan) {
    // Native 0..1 (0.5 = center). Read back in on_member_audio to attenuate L/R.
    if (h) obs_source_set_balance_value(src(h), (pan + 1.0f) * 0.5f);
}
```

En `on_member_audio`, tras calcular `gain` (línea ~557) y antes de bufferizar, computar la atenuación por canal del member (mismo patrón que el balance de bus en 600-601, pero por member):

```cpp
    // Per-source pan: attenuate the opposite channel (ch 0 = L, ch 1 = R).
    const float sbal = obs_source_get_balance_value(source) * 2.0f - 1.0f;
    const float sgl = sbal > 0.0f ? 1.0f - sbal : 1.0f;   // left channel gain
    const float sgr = sbal < 0.0f ? 1.0f + sbal : 1.0f;   // right channel gain
```

Y aplicar `sgl`/`sgr` al multiplicar por `gain` en ambas ramas (ring y mix): para `ch == 0` multiplicar por `sgl`, para `ch == 1` por `sgr`. Concretamente, en la rama de la ring (líneas 569-571):

```cpp
                const float cg = gain * (ch == 0 ? sgl : ch == 1 ? sgr : 1.0f);
                for (std::uint32_t i = 0; i < frames; ++i)
                    ring.push_back(in[i] * cg);
```

y en la rama del clock (líneas 577-580):

```cpp
                const float cg = gain * (ch == 0 ? sgl : ch == 1 ? sgr : 1.0f);
                for (std::uint32_t i = 0; i < frames; ++i)
                    mix[ch][i] = in ? in[i] * cg : 0.0f;
```

> Verificar que `obs_source_get_balance_value`/`obs_source_set_balance_value` están disponibles (declarados en `obs-source.h`, ya incluido por el resto del backend).

- [ ] **Step 6: Resolver la lane de pan en los cues**

En `host/src/audio_cue.cpp:38` (ya cambiado en Task 2) confirmar y añadir el pan:

```cpp
        s.volume_envelope = lane_points(params_.automation, "volume");
        s.pan_envelope = lane_points(params_.automation, "pan");
```

Igual en `host/src/video_cue.cpp:42`.

- [ ] **Step 7: Ejecutar y verificar verde**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "[fake_obs]"`
Expected: PASS. Correr la suite completa: `host\build\Debug\spectra-host-tests.exe` → sin regresión.

- [ ] **Step 8: Commit**

```bash
git add host/include/spectra_host/obs_backend.h host/src/real_obs_backend.h host/src/real_obs_backend.cpp host/tests/fake_obs_backend.h host/src/audio_cue.cpp host/src/video_cue.cpp host/tests/test_media_playback.cpp
git commit -m "feat(host): set_source_balance seam + pan_envelope in MediaSettings + per-member pan in bus mix"
```

---

### Task 4: composición del pan en `MediaPlayback::update()`

**Files:**
- Modify: `host/include/spectra_host/media_playback.h`
- Modify: `host/src/media_playback.cpp:56,73` (wire de `pan_envelope`)
- Test: `host/tests/test_media_playback.cpp`

**Interfaces:**
- Consumes: `MediaSettings.pan_envelope`, `set_source_balance` (Task 3), `envelope_interp` (Task 1).

- [ ] **Step 1: Tests que fallan para el pan**

En `host/tests/test_media_playback.cpp`, añadir:

```cpp
TEST_CASE("pan envelope writes source balance at the media position", "[media_playback]") {
    FakeObsBackend obs;
    obs.probe_table["x"] = Ms{2000};
    MediaPlayback mp(obs);
    MediaSettings s;
    s.file = "x"; s.play_count = 1;
    s.pan_envelope = {{Ms{0}, -1.0}, {Ms{1000}, 1.0}};   // L -> R over 1s
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    obs.rec(mp.handle())->time = Ms{500};                // midpoint -> 0.0 center
    mp.update(Ms{0});
    REQUIRE(obs.rec(mp.handle())->source_balance == Catch::Approx(0.0f).margin(0.001));
}

TEST_CASE("no pan lane: source balance is left untouched", "[media_playback]") {
    FakeObsBackend obs;
    obs.probe_table["x"] = Ms{2000};
    MediaPlayback mp(obs);
    MediaSettings s; s.file = "x"; s.play_count = 1;     // no pan_envelope
    REQUIRE(mp.create_for_bus("m", s, [] {}));
    SourceHandle bus = obs.create_bus("b", nullptr);
    mp.attach_send(bus, 1.0f);
    obs.rec(mp.handle())->source_balance = 0.7f;         // sentinel
    obs.rec(mp.handle())->time = Ms{500};
    mp.update(Ms{0});
    REQUIRE(obs.rec(mp.handle())->source_balance == Catch::Approx(0.7f).margin(0.001));  // untouched
}
```

- [ ] **Step 2: Ejecutar y verificar que falla**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "[media_playback]"`
Expected: FAIL (balance no escrito / sentinela pisado).

- [ ] **Step 3: Añadir miembros y wire en `media_playback.h`**

En la lista de miembros (junto a `envelope_`, línea 233), añadir:

```cpp
    std::vector<EnvPoint> pan_envelope_;   // -1..+1 balance over file ms (empty = none)
    double last_balance_{2.0};             // out-of-range sentinel: first write always differs
```

En `create_for_bus` y `create_channel` (`media_playback.cpp:56` y `:73`, junto a `envelope_ = s.volume_envelope;`), añadir:

```cpp
    pan_envelope_ = s.pan_envelope;
```

- [ ] **Step 4: Componer el pan en `update()`**

El bloque de pan va **antes** del early-return del write-skip del volumen (línea 200), como bloque independiente. Así una cue solo-pan panea sin forzar una escritura de volumen, y la línea 200 queda **intacta** (no se le añade `pan_envelope_`, que provocaría escritura espuria del volumen base cada tick). El poll de `media_time` del pan solo ocurre cuando hay lane, así que los tests existentes (sin `pan_envelope_`, algunos con `seek_latency`) no ganan un poll extra.

En `media_playback.h`, insertar tras la línea 197 (`if (fadeTick) { base = vol_.advance(engine_now); last_volume_ = base; }`) y **antes** del comentario/return de la línea 198-200:

```cpp
        // Pan automation is absolute (no base) and independent of the volume
        // write-skip below: apply it here so a pan-only cue still pans even when
        // the volume path early-returns. Only polls media_time when a lane exists.
        if (!pan_envelope_.empty()) {
            double bal = envelope_interp(pan_envelope_, obs_.media_time(handle_).value_or(Ms{0}));
            bal = bal < -1.0 ? -1.0 : bal > 1.0 ? 1.0 : bal;
            if (bal != last_balance_) {
                obs_.set_source_balance(handle_, static_cast<float>(bal));
                last_balance_ = bal;
            }
        }
```

La línea 200 (`if (!fadeTick && envelope_.empty() && !below && !was_fading_out_) return;`) **no se modifica**.

- [ ] **Step 5: Ejecutar y verificar verde**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "[media_playback]"`
Expected: PASS. Correr toda la suite → sin regresión (los tests de volumen/fade siguen verdes).

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/media_playback.h host/src/media_playback.cpp host/tests/test_media_playback.cpp
git commit -m "feat(host): compose pan envelope onto source balance per tick (on-change)"
```

---

### Task 5: módulo UI puro `automation.mjs`

**Files:**
- Rename: `host/data/ui/volume_envelope.mjs` → `host/data/ui/automation.mjs`
- Rename: `host/data/ui/volume_envelope.test.mjs` → `host/data/ui/automation.test.mjs`
- Modify: `host/data/ui/waveform.js:8` (import)

**Interfaces:**
- Produces: `RANGE = { volume: [0, 1], pan: [-1, 1] }`.
- Produces: `parseLane(cue, target)` → `[[ms, value], …]` (lee `params.automation` por target; si falta y target==='volume', lee `params.volume_envelope` legado; clamp por rango, ordenado).
- Produces: `writeLane(cue, target, points)` → nuevo cue con `params.automation` (reemplaza/inserta la lane del target, preserva las demás, borra `volume_envelope` legado).
- Produces: `addPoint(points, posMs, value, fileMs, lo, hi)`, `movePoint(points, index, posMs, value, fileMs, lo, hi)`, `removePoint(points, index)`, `pointIndexNear(points, posMs, tolMs)`.

- [ ] **Step 1: Escribir tests que fallan en `automation.test.mjs`**

Reemplazar el contenido de `host/data/ui/automation.test.mjs` (antes `volume_envelope.test.mjs`) por:

```javascript
import { test } from "node:test";
import assert from "node:assert";
import { RANGE, parseLane, writeLane, addPoint, movePoint } from "./automation.mjs";

test("parseLane reads an automation lane by target, clamped and sorted", () => {
  const cue = { params: { automation: [
    { target: "pan", points: [[2000, 0.5], [0, -2], [1000, 0.2]] } ] } };
  const pts = parseLane(cue, "pan", RANGE.pan);
  assert.deepEqual(pts, [[0, -1], [1000, 0.2], [2000, 0.5]]);   // -2 clamped to -1
});

test("parseLane falls back to legacy volume_envelope for volume", () => {
  const cue = { params: { volume_envelope: [[0, 1.0], [1000, 0.0]] } };
  assert.deepEqual(parseLane(cue, "volume", RANGE.volume), [[0, 1], [1000, 0]]);
});

test("parseLane prefers automation over legacy volume_envelope", () => {
  const cue = { params: {
    automation: [{ target: "volume", points: [[0, 0.4]] }],
    volume_envelope: [[0, 0.9]] } };
  assert.deepEqual(parseLane(cue, "volume", RANGE.volume), [[0, 0.4]]);
});

test("writeLane replaces one lane, preserves others, drops legacy key", () => {
  const cue = { params: {
    volume_envelope: [[0, 0.9]],
    automation: [{ target: "volume", points: [[0, 0.4]] }] } };
  const out = writeLane(cue, "pan", [[0, -0.5]]);
  assert.equal(out.params.volume_envelope, undefined);
  const vol = out.params.automation.find((l) => l.target === "volume");
  const pan = out.params.automation.find((l) => l.target === "pan");
  assert.deepEqual(vol.points, [[0, 0.4]]);
  assert.deepEqual(pan.points, [[0, -0.5]]);
});

test("addPoint/movePoint clamp value to the given range", () => {
  let pts = addPoint([], 500, 5, 2000, -1, 1);
  assert.deepEqual(pts, [[500, 1]]);                 // clamped to hi=1
  pts = movePoint([[0, 0], [1000, 0]], 1, 1200, -9, 2000, -1, 1);
  assert.deepEqual(pts[1], [1000, -1]);              // pos clamped to neighbor, value to lo=-1
});
```

- [ ] **Step 2: Ejecutar y verificar que falla**

Run (desde `host/data/ui`): `node automation.test.mjs`
Expected: FAIL (módulo/exports no existen).

- [ ] **Step 3: Escribir `automation.mjs`**

Renombrar el archivo y reemplazar su contenido por:

```javascript
// SPDX-License-Identifier: GPL-3.0
// Pure automation-lane point math: no DOM, no Preact. Points are [posMs, value]
// arrays, sorted by posMs ascending, value clamped to the target range.
export const RANGE = { volume: [0, 1], pan: [-1, 1] };

const clampV = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
const clampMs = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
const bySort = (a, b) => a[0] - b[0];

function normalize(raw, lo, hi) {
  if (!Array.isArray(raw)) return [];
  return raw
    .filter((p) => Array.isArray(p) && p.length >= 2)
    .map((p) => [Math.round(p[0]), clampV(p[1], lo, hi)])
    .sort(bySort);
}

export function parseLane(cue, target, range) {
  const [lo, hi] = range;
  const lanes = cue && cue.params && cue.params.automation;
  if (Array.isArray(lanes)) {
    const lane = lanes.find((l) => l && l.target === target);
    if (lane) return normalize(lane.points, lo, hi);
    return [];
  }
  if (target === "volume") return normalize(cue && cue.params && cue.params.volume_envelope, lo, hi);
  return [];
}

export function writeLane(cue, target, points) {
  const src = (cue.params && Array.isArray(cue.params.automation)) ? cue.params.automation : [];
  const others = src.filter((l) => l && l.target !== target);
  const automation = [...others, { target, points }];
  const params = { ...(cue.params || {}), automation };
  delete params.volume_envelope;   // legacy key retired on any commit
  return { ...cue, params };
}

export function addPoint(points, posMs, value, fileMs, lo, hi) {
  const p = [clampMs(Math.round(posMs), 0, fileMs), clampV(value, lo, hi)];
  return [...points, p].sort(bySort);
}

export function movePoint(points, index, posMs, value, fileMs, lo, hi) {
  if (index < 0 || index >= points.length) return points;
  const loMs = index > 0 ? points[index - 1][0] : 0;
  const hiMs = index < points.length - 1 ? points[index + 1][0] : fileMs;
  const out = points.map((p) => [p[0], p[1]]);
  out[index] = [clampMs(Math.round(posMs), loMs, hiMs), clampV(value, lo, hi)];
  return out;
}

export function removePoint(points, index) {
  return points.filter((_, i) => i !== index);
}

export function pointIndexNear(points, posMs, tolMs) {
  let best = -1, bestD = tolMs;
  for (let i = 0; i < points.length; i++) {
    const d = Math.abs(points[i][0] - posMs);
    if (d <= bestD) { bestD = d; best = i; }
  }
  return best;
}
```

- [ ] **Step 4: Ejecutar y verificar verde**

Run (desde `host/data/ui`): `node automation.test.mjs`
Expected: PASS.

- [ ] **Step 5: Actualizar el import de `waveform.js` (compilación, el resto en Task 6)**

En `host/data/ui/waveform.js:8`, dejar temporalmente (se reescribe en Task 6):

```javascript
import { RANGE, parseLane, writeLane, addPoint, movePoint, removePoint, pointIndexNear } from "/automation.mjs";
```

> Task 6 reescribe los usos; este paso solo evita un import roto si se despliega entre tasks.

- [ ] **Step 6: Commit**

```bash
git add host/data/ui/automation.mjs host/data/ui/automation.test.mjs host/data/ui/waveform.js
git rm host/data/ui/volume_envelope.mjs host/data/ui/volume_envelope.test.mjs
git commit -m "feat(ui): generalize volume_envelope.mjs into automation.mjs with pan range and lane read/write"
```

---

### Task 6: editor de onda con selector de lane (Volume / Pan)

**Files:**
- Modify: `host/data/ui/waveform.js`
- Modify: `host/data/ui/app.js` (estado de lane activa)
- Modify: `host/data/ui/strings.json` (etiqueta Pan)
- Modify: `host/data/ui/styles.css` (color/estilo del punto de pan)
- Test: sonda CDP en Task 7

**Interfaces:**
- Consumes: `automation.mjs` (Task 5).
- Produces: en el post `edit_cue`, `params.automation` con la lane editada.

- [ ] **Step 1: Estado de lane activa en `app.js`**

En `app.js:31`, añadir `waveformEnvLane: "volume"` al `uiState` inicial:

```javascript
                  waveformEnvMode: false, waveformEnvLane: "volume", envLive: null };
```

Tras `toggleWaveformEnvMode` (línea 57), añadir un setter de lane que activa edición:

```javascript
function setWaveformEnvLane(lane) {
  // Selecting a lane turns editing on for it; clicking the active lane toggles off.
  if (uiState.waveformEnvMode && uiState.waveformEnvLane === lane) {
    uiState.waveformEnvMode = false;
  } else {
    uiState.waveformEnvLane = lane; uiState.waveformEnvMode = true;
  }
  uiState.envLive = null;
  draw(store.getState());
}
```

En el render del waveform (líneas 672-673), pasar la lane y su setter, y quitar el `onToggleEnvMode` de un solo botón:

```javascript
            envMode=${uiState.waveformEnvMode} envLane=${uiState.waveformEnvLane}
            setEnvLane=${setWaveformEnvLane}
            envLive=${uiState.envLive} setEnvLive=${setEnvLive} />`
```

- [ ] **Step 2: Generalizar el editor en `waveform.js`**

En los colores (líneas 12-13) añadir el de pan:

```javascript
const ENV_PAN_COLOR = "#7fd0e0";   // pan envelope: cyan, distinct from volume green
```

En la firma del componente (línea 126), sustituir `onToggleEnvMode` por `envLane`, `setEnvLane`:

```javascript
export function WaveformPanel({ st, stereo, onToggleStereo, view, setView, envMode, envLane, setEnvLane, envLive, setEnvLive }) {
```

Reemplazar el bloque de puntos y proyección (líneas 158-164) por una versión target-aware:

```javascript
  const RANGES = { volume: [0, 1], pan: [-1, 1] };
  const [rLo, rHi] = RANGES[envLane] || RANGES.volume;
  const envPoints = (envLive && envLive.cueId === cue.id)
    ? envLive.points : parseLane(cue, envLane, [rLo, rHi]);
  const withEnv = (pts) => writeLane(cue, envLane, pts);
  // Map y (top..bottom) to value (rHi..rLo).
  const valueFromY = (clientY, rect) => {
    const y = Math.max(0, Math.min(rect.height, clientY - rect.top));
    return rHi - (y / rect.height) * (rHi - rLo);
  };
  // Map value to top fraction (0 at rHi, 1 at rLo).
  const topFrac = (val) => (rHi - val) / (rHi - rLo);
```

En `onEnvAdd` (línea 238), usar `valueFromY` + rango:

```javascript
    const value = valueFromY(e.clientY, rect);
    postCmd("edit_cue", { cue: withEnv(addPoint(envPoints, ms, value, fileMs, rLo, rHi)) });
```

En `onEnvPointDown` (línea 249):

```javascript
      pts = movePoint(envPoints, idx, ms, valueFromY(ev.clientY, rect), fileMs, rLo, rHi);
```

En el render de los puntos (líneas 356-358), usar `topFrac`:

```javascript
      ${envMode && envPoints.map((p, i) => html`<span class=${"wf-env-pt wf-env-" + envLane} data-i=${i}
        style=${`left:${pct(p[0])};top:${topFrac(p[1]) * 100}%`}
        onPointerDown=${onEnvPointDown(i)} onDblClick=${onEnvPointDelete(i)}></span>`)}
```

Reemplazar el botón único de envelope (líneas 340-341) por dos botones de lane:

```javascript
        <button class=${"wf-toggle " + (envMode && envLane === "volume" ? "on" : "off")}
          onClick=${() => setEnvLane("volume")}>${S.wf_vol}</button>
        <button class=${"wf-toggle " + (envMode && envLane === "pan" ? "on" : "off")}
          onClick=${() => setEnvLane("pan")}>${S.wf_pan}</button>
```

**`paint()` (líneas 48-124)**: hoy dibuja la línea de envelope de volumen (92-114) con `yOfLevel(lv)=(1-lv)*hgt` y `ENV_VOL_COLOR`. Generalizar por lane:

1. Añadir `envLane` al final de la firma de `paint` (línea 49):

```javascript
               fadeInMs, fadeOutMs, curveIn, curveOut, split, envPoints, envMode, envLane) {
```

2. Reemplazar el bloque 92-114 por una versión target-aware (proyección y color por lane, y línea de referencia central para pan):

```javascript
  // Automation lane: value over the file axis. Bright while editing, faint
  // otherwise. Held flat before the first / after the last point.
  const isPan = envLane === "pan";
  const laneLo = isPan ? -1 : 0, laneHi = 1;
  const laneColor = isPan ? ENV_PAN_COLOR : ENV_VOL_COLOR;
  const yOfVal = (val) => ((laneHi - val) / (laneHi - laneLo)) * hgt;
  if (isPan && envMode) {   // center (value 0) reference
    ctx.strokeStyle = "#4a5361"; ctx.setLineDash([4, 4]);
    ctx.beginPath(); ctx.moveTo(0, yOfVal(0)); ctx.lineTo(w, yOfVal(0)); ctx.stroke();
    ctx.setLineDash([]);
  }
  if (envPoints && envPoints.length) {
    ctx.strokeStyle = laneColor;
    ctx.globalAlpha = envMode ? 1 : 0.35;
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.moveTo(0, yOfVal(envPoints[0][1]));
    for (let i = 0; i < envPoints.length; i++)
      ctx.lineTo(msToPx(envPoints[i][0]), yOfVal(envPoints[i][1]));
    ctx.lineTo(w, yOfVal(envPoints[envPoints.length - 1][1]));
    ctx.stroke();
    ctx.globalAlpha = 1; ctx.lineWidth = 1;
    canvas.dataset.envPoints = String(envPoints.length);
  } else {
    if (envMode) {   // implicit flat line at the lane default (unity for vol, center for pan)
      ctx.strokeStyle = laneColor; ctx.lineWidth = 2;
      const defV = isPan ? 0 : 1;
      ctx.beginPath(); ctx.moveTo(0, yOfVal(defV)); ctx.lineTo(w, yOfVal(defV)); ctx.stroke();
      ctx.lineWidth = 1;
    }
    canvas.dataset.envPoints = "0";
  }
```

3. En el caller `onCanvas` (línea 288), pasar `envLane` como último argumento:

```javascript
    if (node) paint(node, pk, cue.target, v.startMs, v.endMs, inMs, outMs, playheadMs,
                    fadeInMs, fadeOutMs, cue.fade_in?.curve, cue.fade_out?.curve, stereo,
                    envPoints, envMode, envLane);
```

- [ ] **Step 3: Etiqueta Pan y estilo del punto**

En `host/data/ui/strings.json`, añadir junto a `wf_vol`:

```json
  "wf_pan": "Pan",
```

En `host/data/ui/styles.css`, junto a la regla `.wf-env-pt`, añadir el color de pan (y mantener el verde de volumen):

```css
.wf-env-pt.wf-env-pan { background: #7fd0e0; }
```

- [ ] **Step 4: Verificación manual rápida (offline dev_server)**

Lanzar `python host/tools/dev_server.py` y abrir el panel; seleccionar una cue de audio, alternar Volume/Pan, comprobar que la línea central del pan aparece y que añadir/mover/borrar puntos postea `edit_cue`. (La verificación automatizada es la Task 7.)

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/waveform.js host/data/ui/app.js host/data/ui/strings.json host/data/ui/styles.css
git commit -m "feat(ui): waveform lane selector (Volume/Pan) with per-target range, color and center reference"
```

---

### Task 7: sonda CDP `probe_automation_pan.py` + verificación offline completa

**Files:**
- Create: `host/tools/debug/probe_automation_pan.py` (a partir de `probe_volume_envelope.py`)

**Interfaces:**
- Consumes: la UI de Task 6 servida por `dev_server`.

- [ ] **Step 1: Escribir la sonda**

Copiar `host/tools/debug/probe_volume_envelope.py` a `probe_automation_pan.py` y adaptarla: tras cargar el panel y seleccionar una cue de audio, hacer clic en el botón **Pan**, luego:
1. Doble clic en zona vacía de la onda → leer `/api/lastpost`, aserción `lastpost.cue.params.automation` contiene una lane `{target:"pan"}` con un punto.
2. Arrastrar el punto → `automation` de la lane pan con el punto movido.
3. Doble clic sobre el punto → la lane pan queda sin ese punto.
4. Sin excepciones (`Runtime.exceptionThrown`).

Reusar las trampas CDP del state (`awaitPromise:true`+`returnByValue:true`, navegar fresco antes de cada gesto de arrastre, `--window-size 1400,1400`).

- [ ] **Step 2: Ejecutar la sonda**

Run: `python host/tools/debug/probe_automation_pan.py`
Expected: todas las aserciones PASS, sin excepciones.

- [ ] **Step 3: Suite completa offline**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`
Expected: PASS sin regresión.
Run (desde `host/data/ui`): `node automation.test.mjs`
Expected: PASS.

- [ ] **Step 4: Commit**

```bash
git add host/tools/debug/probe_automation_pan.py
git commit -m "test(ui): offline CDP probe for the pan automation lane"
```

---

### Task 8: build del plugin, deploy y smoke en OBS real

**Files:** ninguno (build + deploy).

- [ ] **Step 1: Recompilar el plugin**

Run:
```
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Verificar símbolos nuevos en el binario (`set_source_balance`, `pan_envelope`, `automation`).

- [ ] **Step 2: Deploy**

Cerrar OBS con gracia (no `Stop-Process -Force`). Copiar `host/build-plugin/RelWithDebInfo/spectra-obs.dll` a `%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\` (backup con fecha del dll previo) y los UI modificados (`automation.mjs`, `waveform.js`, `app.js`, `strings.json`, `styles.css`) a `...\spectra-obs\data\`. Relanzar OBS.

- [ ] **Step 3: Smoke del usuario**

Con una cue de audio estéreo: crear una lane de pan que vaya de izquierda a derecha; disparar; confirmar que la posición estéreo recorre el clip (audible). Confirmar que convive con el volumen (una cue con ambas lanes). Confirmar retrocompat: abrir un show con envelope de volumen previo y ver que suena igual. El usuario valida.

---

## Self-Review

**Spec coverage:**
- Modelo `automation` + registro + retrocompat lectura → Task 2. ✓
- `envelope_interp`/`envelope_gain` → Task 1. ✓
- Seam `set_source_balance` (fake + real + atenuación en mix) → Task 3. ✓
- `MediaSettings.pan_envelope` + resolución en cues → Task 3. ✓
- Composición pan absoluto on-change + write-skip → Task 4. ✓
- UI `automation.mjs` + retrocompat display + writeLane → Task 5. ✓
- Selector de lane + proyección por target + color/centro → Task 6. ✓
- dev_server sin cambios; sonda CDP → Task 7. ✓
- Smoke real → Task 8. ✓

**Placeholder scan:** sin TBD/TODO; cada paso de código trae el fragmento exacto, incluida la generalización de `paint()` (Task 6, Step 2) con proyección/color por lane y línea de referencia central del pan. Rutas y firmas verificadas contra el código real (`real_obs_backend.h` en `host/src/`, firma de `WaveformPanel` línea 126, `paint` línea 48, write-skip línea 200, tests listados explícitamente en `host/CMakeLists.txt`).

**Type consistency:** `EnvPoint.value` (Task 1) usado en Tasks 2-4; `automation`/`AutomationLane`/`lane_points`/`automation_target_range` consistentes entre Task 2 y 3; `pan_envelope`/`pan_envelope_`/`last_balance_` consistentes Task 3-4; `parseLane`/`writeLane`/`RANGE` consistentes Task 5-6; `set_source_balance` firma idéntica en interfaz, fake, real, y llamada en `update()`.
