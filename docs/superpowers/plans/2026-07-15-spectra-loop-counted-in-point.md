# Loop contado / loop desde el in-point — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Reproducir una cue de media N veces exactas o en loop infinito reentrando siempre en el in-point, dirigiendo el loop desde el host vía la señal `media_ended`.

**Architecture:** El loop vive en `MediaPlayback` (host): con `looping=false` en `ffmpeg_source`, envuelve la señal `media_ended`, cuenta pasadas y hace `media_restart`+`apply_in_point()` entre vueltas, llamando al `on_finished` real solo en el fin verdadero. El caso infinito-sin-in-point conserva el loop nativo gapless. Audio y vídeo comparten `MediaPlayback` y el mapeo de params.

**Tech Stack:** C++17, Catch2 (amalgamated), CMake. Sin cambios en el core.

## Global Constraints

- Sin nombres de producto (QLab, etc.) en comentarios de código; en docs sí vale.
- Include de Catch: `#include <catch2/catch_amalgamated.hpp>`.
- Build de tests host: `cmake -S host -B host/build && cmake --build host/build --config Debug`, ejecutar `host\build\Debug\spectra-host-tests.exe`. CMake: anteponer `C:\Program Files\CMake\bin` al PATH.
- El loop es host-only: el core no se toca.
- `seek_media` solo es seguro en una source pausada (contrato `obs_backend.h:67-70`): reponer el in-point siempre por `apply_in_point()` (pausa-seek-resume), nunca `seek_media` directo sobre una source viva.
- Spec de referencia: `docs/superpowers/specs/2026-07-15-spectra-loop-counted-in-point-design.md`.

---

## File Structure

- `host/src/media_playback.cpp` — `effective_media_duration` ×N; el motor de loop (`on_media_end`, wrapping en `create`/`create_for_bus`).
- `host/include/spectra_host/media_playback.h` — estado del loop (`play_count_`, `plays_done_`, `done_`, `on_finished_`), `plays_done()`, declaración de `on_media_end`. Corregir el comentario de `effective_media_duration`.
- `host/src/audio_params.cpp` — mapeo `play_count` (schema nuevo N; legacy preservado). Corregir comentario.
- `host/src/audio_cue.cpp` — `looping` condicional, `on_finished` siempre, guarda in-point, progreso acumulativo, campo `play_count` en el descriptor. Corregir comentario.
- `host/src/video_cue.cpp` — espejo de audio_cue (sin tocar geometría).
- `host/src/real_obs_backend.cpp` — corregir comentario `media_ended`.
- `host/tools/dev_server.py` — reflejar `play_count` en los descriptores audio/vídeo (sonda CDP offline).
- `state.md` — reencuadrar los TODO como hechos.
- Tests: `host/tests/test_media_playback.cpp`, `test_audio_params.cpp`, `test_audio_cue.cpp`, `test_video_cue.cpp`.

---

### Task 1: `effective_media_duration` honra N finito

**Files:**
- Modify: `host/src/media_playback.cpp:8-14`
- Modify: `host/include/spectra_host/media_playback.h:14-20` (comentario)
- Test: `host/tests/test_media_playback.cpp`

**Interfaces:**
- Produces: `effective_media_duration(base, rate, play_count, media_in)` devuelve `N×(base−media_in)/rate` para `play_count>0`, `nullopt` para `play_count==0` o `base` ausente o ventana ≤0.

- [ ] **Step 1: Write the failing test**

Añadir a `host/tests/test_media_playback.cpp` (tras el TEST_CASE de la línea 28):

```cpp
TEST_CASE("effective_media_duration multiplies the usable window by finite play_count") {
    using ms = std::chrono::milliseconds;
    // 10s file, in-point 4s, rate 1, 3 plays -> 3 * 6000 = 18000
    REQUIRE(effective_media_duration(ms{10000}, 1.0, 3, ms{4000}) == ms{18000});
    // rate 2 halves each pass: 3 * (6000/2) = 9000
    REQUIRE(effective_media_duration(ms{10000}, 2.0, 3, ms{4000}) == ms{9000});
    // single play unchanged
    REQUIRE(effective_media_duration(ms{1000}, 1.0, 1, ms{0}) == ms{1000});
    // infinite stays unknown
    REQUIRE_FALSE(effective_media_duration(ms{1000}, 1.0, 0, ms{0}).has_value());
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "*multiplies the usable window*"`
Expected: FAIL (devuelve 6000, no 18000).

- [ ] **Step 3: Write minimal implementation**

En `host/src/media_playback.cpp`, cambiar la última línea de `effective_media_duration`:

```cpp
    return Ms{static_cast<long long>(static_cast<double>(usable) * play_count / rate)};
```

- [ ] **Step 4: Correct the header comment**

En `host/include/spectra_host/media_playback.h:14-20`, reemplazar el comentario de `effective_media_duration` por:

```cpp
// Effective duration from a probed base and rate, minus the media in-point,
// times the play count. play_count 0 = infinite loop (unknown duration) -> nullopt.
// An in-point at/past the end also yields nullopt (no usable window, never zero).
```

- [ ] **Step 5: Run tests to verify they pass**

Run: `host\build\Debug\spectra-host-tests.exe "[media_playback],*effective media*,*subtracts the in-point*,*multiplies*"`
Expected: PASS (todas).

- [ ] **Step 6: Commit**

```bash
git add host/src/media_playback.cpp host/include/spectra_host/media_playback.h host/tests/test_media_playback.cpp
git commit -m "feat(host): effective_media_duration multiplies by finite play_count"
```

---

### Task 2: mapeo `play_count` en `audio_params` (N nuevo, legacy preservado)

**Files:**
- Modify: `host/src/audio_params.cpp:9-18`
- Test: `host/tests/test_audio_params.cpp`

**Interfaces:**
- Produces: `audio_params_from_cue(cue).play_count` = `0` si `loop:true`; `max(1, play_count)` si `loop:false` (schema nuevo); en shows legacy (sin clave `loop`), `play_count==0 ? 0 : 1`.

- [ ] **Step 1: Write the failing test**

Añadir a `host/tests/test_audio_params.cpp`:

```cpp
TEST_CASE("new schema honors finite play_count") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.params = {{"loop", false}, {"play_count", 3}};
    REQUIRE(audio_params_from_cue(c).play_count == 3);
    c.params = {{"loop", true}, {"play_count", 3}};   // loop wins
    REQUIRE(audio_params_from_cue(c).play_count == 0);
    c.params = {{"loop", false}};                     // absent count -> 1
    REQUIRE(audio_params_from_cue(c).play_count == 1);
    c.params = {{"loop", false}, {"play_count", 0}};  // 0 with loop off -> clamp to 1
    REQUIRE(audio_params_from_cue(c).play_count == 1);
}
```

(Los tests legacy de `test_audio_params.cpp:30-35` — sin clave `loop`, `play_count=5`→1, `play_count=0`→0 — deben seguir verdes.)

- [ ] **Step 2: Run test to verify it fails**

Run: `host\build\Debug\spectra-host-tests.exe "*new schema honors finite*"`
Expected: FAIL (hoy `play_count=3` colapsa a 1).

- [ ] **Step 3: Write minimal implementation**

En `host/src/audio_params.cpp`, reemplazar el bloque de `play_count` (líneas 13-18):

```cpp
    // Playback count. New schema: an explicit "loop" bool (infinite = 0) plus an
    // optional finite "play_count" (>=1). Legacy shows (no "loop" key) stored an
    // int play_count where 0 meant loop and anything else meant a single play;
    // that mapping is preserved so old shows are unchanged.
    if (j.contains("loop")) {
        p.play_count = j.value("loop", false) ? 0 : std::max(1, j.value("play_count", 1));
    } else {
        p.play_count = j.value("play_count", 1) == 0 ? 0 : 1;
    }
```

- [ ] **Step 4: Run tests to verify they pass**

Run: `host\build\Debug\spectra-host-tests.exe "*play_count*,*loop param*,*legacy play_count*,*new schema*"`
Expected: PASS (nuevos y legacy).

- [ ] **Step 5: Commit**

```bash
git add host/src/audio_params.cpp host/tests/test_audio_params.cpp
git commit -m "feat(host): audio_params honors finite play_count, preserves legacy"
```

---

### Task 3: motor de loop en `MediaPlayback`

**Files:**
- Modify: `host/include/spectra_host/media_playback.h` (miembros + `plays_done()` + decl. `on_media_end`)
- Modify: `host/src/media_playback.cpp` (`create`/`create_for_bus` wrapping + `on_media_end`)
- Test: `host/tests/test_media_playback.cpp`

**Interfaces:**
- Consumes: `MediaSettings{play_count, looping, start_ms}`; `ObsBackend::media_restart`, `apply_in_point()`.
- Produces: `MediaPlayback::create(name, settings, on_finished)` y `create_for_bus(...)` — el 3er parámetro es ahora el **on_finished** (fin verdadero). `int plays_done() const`. La señal `media_ended` (hilo de OBS) solo incrementa `pending_ends_`; el conteo/restart lo procesa `update()` en el hilo del engine.

**Threading:** `media_ended` llega en el hilo de OBS; `stop()`/`update()` en el del engine. El handler de la señal solo hace `pending_ends_.fetch_add(1)`; el trabajo (restart+conteo+finish) corre en `update()`, que el engine llama en cada tick (≤5 ms). Nunca tocar `handle_`/`obs_` desde el hilo de la señal.

- [ ] **Step 1: Write the failing tests**

Añadir a `host/tests/test_media_playback.cpp` (nota: `end_media` solo marca el atómico; hace falta un `mp.update()` para procesarlo):

```cpp
TEST_CASE("MediaPlayback finite play_count loops then fires on_finished once", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s; s.file = "a.wav"; s.play_count = 3; s.start_ms = 200ms;
    int finished = 0;
    REQUIRE(mp.create_for_bus("m", s, [&] { ++finished; }));
    auto h = mp.handle();
    obs.rec(h)->media_ops.clear();
    obs.end_media(h); mp.update(0ms);       // pass 1 ends -> restart+seek
    REQUIRE(finished == 0);
    REQUIRE(obs.rec(h)->time == 200ms);     // reseated to in-point
    REQUIRE(mp.plays_done() == 1);
    obs.end_media(h); mp.update(0ms);       // pass 2
    REQUIRE(finished == 0);
    obs.end_media(h); mp.update(0ms);       // pass 3 -> true end
    REQUIRE(finished == 1);
    obs.end_media(h); mp.update(0ms);       // extra -> no re-fire
    REQUIRE(finished == 1);
}

TEST_CASE("MediaPlayback infinite loop with in-point never finishes", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s; s.file = "a.wav"; s.play_count = 0; s.looping = false; s.start_ms = 500ms;
    int finished = 0;
    REQUIRE(mp.create_for_bus("m", s, [&] { ++finished; }));
    auto h = mp.handle();
    for (int i = 0; i < 5; ++i) { obs.end_media(h); mp.update(0ms); }
    REQUIRE(finished == 0);
    REQUIRE(obs.rec(h)->time == 500ms);
}

TEST_CASE("MediaPlayback native infinite loop wires no ended signal", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s; s.file = "a.wav"; s.play_count = 0; s.looping = true; s.start_ms = 0ms;
    int finished = 0;
    REQUIRE(mp.create_for_bus("m", s, [&] { ++finished; }));
    obs.end_media(mp.handle()); mp.update(0ms);   // empty on_ended -> nothing bumped
    REQUIRE(finished == 0);
}

TEST_CASE("MediaPlayback single play fires on_finished at first end", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s; s.file = "a.wav"; s.play_count = 1;
    int finished = 0;
    REQUIRE(mp.create_for_bus("m", s, [&] { ++finished; }));
    obs.end_media(mp.handle()); mp.update(0ms);
    REQUIRE(finished == 1);
}

TEST_CASE("MediaPlayback pass end is a no-op after stop", "[media_playback]") {
    FakeObsBackend obs;
    MediaPlayback mp(obs);
    MediaSettings s; s.file = "a.wav"; s.play_count = 3;
    int finished = 0;
    REQUIRE(mp.create_for_bus("m", s, [&] { ++finished; }));
    auto* rec = obs.sources.back().get();
    mp.stop();                              // releases the handle (handle_ = null)
    if (rec->on_ended) rec->on_ended();     // media_ended racing after stop: bumps atomic
    mp.update(0ms);                         // processed on engine thread: handle_ null -> guarded
    REQUIRE(finished == 0);                 // no crash, no fire
}
```

- [ ] **Step 2: Run tests to verify they fail**

Run: `cmake --build host/build --config Debug`
Expected: no compila (`plays_done` no existe / `pending_ends_` no existe). Ese es el fallo esperado de la fase roja.

- [ ] **Step 3: Add loop state, accessor, and end-processing to the header**

En `host/include/spectra_host/media_playback.h`: añadir `#include <atomic>` arriba (junto a los otros includes).

En la sección `private:` (junto a `start_ms_`) añadir:

```cpp
    int play_count_{1};       // 0 = infinite; drives the host loop
    int plays_done_{0};
    bool done_{false};        // true once on_finished_ fired (guards extra passes)
    std::atomic<int> pending_ends_{0};    // bumped by the media_ended signal (OBS thread)
    std::function<void()> on_finished_;   // true end of the cue (marshaled by the engine)
```

En la sección `public:` (junto a `handle()`), añadir el accesor:

```cpp
    int plays_done() const { return plays_done_; }
```

Reemplazar el cuerpo de `update()` (hoy media_playback.h:98-104) por (procesa las pasadas terminadas **antes** del early-return del fade):

```cpp
    // Advance the volume fade on the engine clock; no-op while paused.
    void update(spectra::Ms engine_now) {
        // Process media passes that ended since the last tick. The media_ended
        // signal (OBS thread) only bumped pending_ends_; all source control stays
        // on this (engine) thread. Reseat to the in-point between passes.
        for (int n = pending_ends_.exchange(0); n > 0 && handle_ && !done_; --n) {
            ++plays_done_;
            if (play_count_ != 0 && plays_done_ >= play_count_) {
                done_ = true;
                if (on_finished_) on_finished_();
            } else {
                obs_.media_restart(handle_);
                apply_in_point();
            }
        }
        if (paused_ || !handle_ || !vol_.active()) return;
        double v = vol_.advance(engine_now);
        if (!buses_.empty()) obs_.set_source_master(handle_, static_cast<float>(v));
        else obs_.set_volume(handle_, static_cast<float>(v));
        last_volume_ = v;
    }
```

- [ ] **Step 4: Wrap the ended signal in create/create_for_bus**

En `host/src/media_playback.cpp`, reemplazar los cuerpos de `create` y `create_for_bus` para guardar el `on_finished` e instalar el bump atómico como `on_ended` del backend:

```cpp
bool MediaPlayback::create(const std::string& name, const MediaSettings& s,
                           std::function<void()> on_finished) {
    if (!pool_) return false;
    auto ch = pool_->acquire();
    if (!ch) return false;
    channel_ = *ch;
    play_count_ = s.play_count;
    on_finished_ = std::move(on_finished);
    // Native infinite loop (no in-point): let ffmpeg loop gaplessly, no signal.
    // Otherwise the signal only bumps the atomic; update() (engine thread) loops.
    std::function<void()> ended =
        s.looping ? std::function<void()>{} : [this] { pending_ends_.fetch_add(1); };
    handle_ = obs_.create_media_source(name, s, std::move(ended));
    if (!handle_) { pool_->release(channel_); channel_ = -1; return false; }
    start_ms_ = s.start_ms;
    return true;
}

bool MediaPlayback::create_for_bus(const std::string& name, const MediaSettings& s,
                                   std::function<void()> on_finished) {
    play_count_ = s.play_count;
    on_finished_ = std::move(on_finished);
    std::function<void()> ended =
        s.looping ? std::function<void()>{} : [this] { pending_ends_.fetch_add(1); };
    handle_ = obs_.create_media_source(name, s, std::move(ended));
    start_ms_ = s.start_ms;
    return static_cast<bool>(handle_);
}
```

- [ ] **Step 5: Run tests to verify they pass**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "[media_playback]"`
Expected: PASS (todos, incluidos los previos de seek/fade).

- [ ] **Step 6: Commit**

```bash
git add host/include/spectra_host/media_playback.h host/src/media_playback.cpp host/tests/test_media_playback.cpp
git commit -m "feat(host): host-driven loop in MediaPlayback (counted / from in-point)"
```

---

### Task 4: `audio_cue` — cableado del loop, guarda y progreso acumulativo

**Files:**
- Modify: `host/src/audio_cue.cpp` (instancia `start()`/`update()`, ctor con `startable_`, `create_instance`, comentario)
- Test: `host/tests/test_audio_cue.cpp`

**Interfaces:**
- Consumes: `MediaPlayback::plays_done()`, `create_for_bus(..., on_finished)`.
- Produces: `AudioCueInstance` con loop host-driven; `start()` devuelve false si `media_in >= duración base`.

- [ ] **Step 1: Write the failing tests**

Añadir a `host/tests/test_audio_cue.cpp`:

```cpp
TEST_CASE("finite play_count audio cue finishes after N passes") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    Cue c = make_audio("a.wav");
    c.params = {{"loop", false}, {"play_count", 3}};
    CueTypeCallbacks cb;
    int finished = 0;
    cb.on_finished = [&] { ++finished; };
    auto inst = type.create_instance(c, std::move(cb));
    REQUIRE(inst->start());
    auto h = f.member_handle();
    using ms = std::chrono::milliseconds;
    f.obs.end_media(h); inst->update(ms{0});   // pass 1
    f.obs.end_media(h); inst->update(ms{0});   // pass 2
    REQUIRE(finished == 0);
    f.obs.end_media(h); inst->update(ms{0});   // pass 3 -> finish
    REQUIRE(finished == 1);
}

TEST_CASE("infinite loop with in-point never finishes and reseats") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    Cue c = make_audio("a.wav");
    c.params = {{"loop", true}, {"media_in_ms", 300}};
    CueTypeCallbacks cb;
    int finished = 0;
    cb.on_finished = [&] { ++finished; };
    auto inst = type.create_instance(c, std::move(cb));
    REQUIRE(inst->start());
    auto h = f.member_handle();
    f.obs.end_media(h); inst->update(std::chrono::milliseconds{0});
    REQUIRE(finished == 0);
    REQUIRE(f.obs.rec(h)->time == std::chrono::milliseconds{300});
}

TEST_CASE("in-point past the media end marks the cue broken") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    f.obs.probe_table["a.wav"] = std::chrono::milliseconds{1000};
    Cue c = make_audio("a.wav");
    c.params = {{"media_in_ms", 1000}};   // == duration: no usable window
    auto inst = type.create_instance(c, {});
    REQUIRE_FALSE(inst->start());
}

TEST_CASE("finite play_count progress is cumulative, not sawtooth") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    using ms = std::chrono::milliseconds;
    f.obs.probe_table["a.wav"] = ms{1000};
    Cue c = make_audio("a.wav");
    c.params = {{"loop", false}, {"play_count", 2}};   // duration_ = 2 x 1000 = 2000
    CueTypeCallbacks cb;
    double last = -1;
    cb.on_progress = [&](double p, Ms) { last = p; };
    auto inst = type.create_instance(c, std::move(cb));
    REQUIRE(inst->start());
    auto h = f.member_handle();
    f.obs.set_time(h, ms{500});          // half of pass 1
    inst->update(ms{10});
    REQUIRE(last == Catch::Approx(0.25).margin(0.02));    // (0 + 0.5)/2
    f.obs.end_media(h); inst->update(ms{20});   // pass 2 begins (restart resets time to 0)
    f.obs.set_time(h, ms{500});          // half of pass 2
    inst->update(ms{30});
    REQUIRE(last == Catch::Approx(0.75).margin(0.02));    // (1 + 0.5)/2
}
```

- [ ] **Step 2: Run tests to verify they fail**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "*finite play_count audio*,*infinite loop with in-point*,*in-point past the media end*,*cumulative*"`
Expected: FAIL (hoy N colapsa a 1; sin guarda; progreso en diente de sierra).

- [ ] **Step 3: Add startable_ and probe the guard in create_instance**

En `host/src/audio_cue.cpp`, en `AudioCueInstance`: añadir el miembro y el parámetro de ctor.

Ctor (línea 18-21) — añadir `bool startable` al final:

```cpp
    AudioCueInstance(ObsBackend& obs, BusManager& buses, AudioParams params,
                     std::optional<Ms> duration, spectra::CueTypeCallbacks cb, bool startable)
        : mp_(obs), buses_(buses), params_(std::move(params)), duration_(duration),
          cb_(std::move(cb)), startable_(startable) {}
```

Miembro declarado **tras** `paused_` (para que el orden de init sea monótono, evita `-Wreorder`):

```cpp
    bool startable_{true};
```

`create_instance` (líneas 130-135) — computar la guarda con la base ya probada:

```cpp
std::unique_ptr<spectra::CueInstance> AudioCueType::create_instance(
    const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) {
    AudioParams p = audio_params_from_cue(cue);
    auto base = obs_.probe_duration(p.file);
    auto dur = effective_media_duration(base, p.rate, p.play_count, p.media_in);
    bool startable = !(p.media_in > Ms{0} && base && p.media_in >= *base);
    return std::make_unique<AudioCueInstance>(obs_, buses_, std::move(p), dur,
                                              std::move(callbacks), startable);
}
```

- [ ] **Step 4: Rewire start() — looping flag, on_finished, guard**

En `AudioCueInstance::start()` (líneas 25-40), reemplazar el bloque de settings y `on_ended`:

```cpp
    bool start() override {
        if (!startable_) return false;   // in-point past the end: broken, no restart storm
        MediaSettings s;
        s.file = params_.file;
        s.play_count = params_.play_count;
        // Native gapless loop only when infinite AND no in-point; otherwise the
        // host drives the loop (MediaPlayback) so it can reseat to the in-point.
        s.looping = params_.play_count == 0 && params_.media_in == Ms{0};
        s.rate = params_.rate;
        s.preserve_pitch = params_.preserve_pitch;
        s.start_ms = params_.media_in;
        auto cb = cb_;
        std::function<void()> on_finished = [cb] { if (cb.on_finished) cb.on_finished(); };
        if (!mp_.create_for_bus("spectra_audio", s, std::move(on_finished)))
            return false;
```

(El resto de `start()` — sends, master, `apply_in_point`, fade — queda igual.)

- [ ] **Step 5: Make progress cumulative in update()**

En `AudioCueInstance::update()` (líneas 72-85), reemplazar el cálculo de progreso:

```cpp
    void update(Ms now) override {
        mp_.update(now);
        if (!paused_ && cb_.on_progress) {
            if (auto pos = mp_.media_time()) {
                Ms played = *pos - params_.media_in;   // media_time is file-time
                if (played < Ms{0}) played = Ms{0};
                double prog = 0.0;
                if (duration_ && duration_->count() > 0) {
                    // Cumulative across finite passes: per-pass window = duration_/N.
                    int n = params_.play_count < 1 ? 1 : params_.play_count;
                    double per_pass = static_cast<double>(duration_->count()) / n;
                    double frac = per_pass > 0 ? std::min(1.0, played.count() / per_pass) : 0.0;
                    prog = std::min(1.0, (mp_.plays_done() + frac) / n);
                    played += Ms{static_cast<long long>(mp_.plays_done() * per_pass)};
                }
                cb_.on_progress(prog, played);
            }
        }
    }
```

- [ ] **Step 6: Correct the stale comment**

En `host/src/audio_cue.cpp`, borrar el comentario viejo (antiguas líneas 33-34) "An infinite loop has no natural end: do not wire on_ended..." ya sustituido por el nuevo comentario del Step 4.

- [ ] **Step 7: Run tests to verify they pass**

Run: `host\build\Debug\spectra-host-tests.exe "*audio*"`
Expected: PASS (nuevos y los existentes, incluido "looping audio cue does not fire on_finished" — sigue siendo native infinite).

- [ ] **Step 8: Commit**

```bash
git add host/src/audio_cue.cpp host/tests/test_audio_cue.cpp
git commit -m "feat(host): audio cue host-driven loop, in-point guard, cumulative progress"
```

---

### Task 5: `video_cue` — espejo de audio (loop, guarda, progreso)

**Files:**
- Modify: `host/src/video_cue.cpp` (instancia `start()`/`update()`, ctor con `startable_`, `create_instance`)
- Test: `host/tests/test_video_cue.cpp`

**Interfaces:**
- Igual que Task 4, sobre `VideoCueInstance` (mantiene geometría y fade de opacidad intactos).

- [ ] **Step 1: Write the failing tests**

Añadir a `host/tests/test_video_cue.cpp` (fixture `BusFixture` y helper `make_video` ya existen en el archivo; `f.member()` devuelve el `SourceRec*` del miembro creado):

```cpp
TEST_CASE("finite play_count video cue finishes after N passes") {
    BusFixture f;
    VideoCueType type(f.obs, f.pool, f.buses);
    Cue c = make_video("v.mp4");
    c.params = {{"loop", false}, {"play_count", 2}};
    CueTypeCallbacks cb;
    int finished = 0;
    cb.on_finished = [&] { ++finished; };
    auto inst = type.create_instance(c, std::move(cb));
    REQUIRE(inst->start());
    SourceHandle h{f.member()};
    f.obs.end_media(h); inst->update(std::chrono::milliseconds{0});
    REQUIRE(finished == 0);
    f.obs.end_media(h); inst->update(std::chrono::milliseconds{0});
    REQUIRE(finished == 1);
}

TEST_CASE("video in-point past the end marks the cue broken") {
    BusFixture f;
    VideoCueType type(f.obs, f.pool, f.buses);
    f.obs.probe_table["v.mp4"] = std::chrono::milliseconds{1000};
    Cue c = make_video("v.mp4");
    c.params = {{"media_in_ms", 1000}};
    auto inst = type.create_instance(c, {});
    REQUIRE_FALSE(inst->start());
}
```

- [ ] **Step 2: Run tests to verify they fail**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "*finite play_count video*,*video in-point past*"`
Expected: FAIL.

- [ ] **Step 3: Apply the same wiring as audio**

En `host/src/video_cue.cpp`, replicar los cambios sobre `VideoCueInstance` (geometría y fade de opacidad intactos):

- **Ctor** (líneas 20-23): añadir `bool startable` como último parámetro; declarar el miembro `bool startable_{true};` como **último** miembro de la clase (tras `opacity_fade_`); inicializarlo **al final** de la lista (tras `last_opacity_`), para que el orden de init sea monótono (evita `-Wreorder`):

```cpp
    VideoCueInstance(ObsBackend& obs, ChannelPool& pool, BusManager& buses, AudioParams aparams,
                     GeometryParams geom, std::optional<Ms> duration, spectra::CueTypeCallbacks cb,
                     bool startable)
        : obs_(obs), mp_(obs, pool), buses_(buses), aparams_(std::move(aparams)), geom_(geom),
          duration_(duration), cb_(std::move(cb)), last_opacity_(geom.opacity), startable_(startable) {}
```

- **`create_instance`** (líneas 168-175): probar `base`, computar `startable`, pasarlo:

```cpp
std::unique_ptr<spectra::CueInstance> VideoCueType::create_instance(
    const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) {
    AudioParams p = audio_params_from_cue(cue);
    GeometryParams g = geometry_params_from_cue(cue);
    auto base = obs_.probe_duration(p.file);
    auto dur = effective_media_duration(base, p.rate, p.play_count, p.media_in);
    bool startable = !(p.media_in > Ms{0} && base && p.media_in >= *base);
    return std::make_unique<VideoCueInstance>(obs_, pool_, buses_, std::move(p), g, dur,
                                              std::move(callbacks), startable);
}
```

- **`start()`** (líneas 27-41): al principio `if (!startable_) return false;`; cambiar
  `s.looping = aparams_.play_count == 0;` por
  `s.looping = aparams_.play_count == 0 && aparams_.media_in == Ms{0};`;
  sustituir el bloque `auto cb = cb_; std::function<void()> on_ended = s.looping ? ... : ...;` por
  `auto cb = cb_; std::function<void()> on_finished = [cb] { if (cb.on_finished) cb.on_finished(); };`
  y pasar `std::move(on_finished)` a `mp_.create("spectra_video", s, std::move(on_finished))`.

- **`update()`** (líneas 89-107): sustituir **solo** el bloque de progreso (el de opacidad no se toca) por el cálculo acumulativo:

```cpp
        if (!paused_ && cb_.on_progress) {
            if (auto pos = mp_.media_time()) {
                Ms played = *pos - aparams_.media_in;  // media_time is file-time
                if (played < Ms{0}) played = Ms{0};
                double prog = 0.0;
                if (duration_ && duration_->count() > 0) {
                    int n = aparams_.play_count < 1 ? 1 : aparams_.play_count;
                    double per_pass = static_cast<double>(duration_->count()) / n;
                    double frac = per_pass > 0 ? std::min(1.0, played.count() / per_pass) : 0.0;
                    prog = std::min(1.0, (mp_.plays_done() + frac) / n);
                    played += Ms{static_cast<long long>(mp_.plays_done() * per_pass)};
                }
                cb_.on_progress(prog, played);
            }
        }
```

- [ ] **Step 4: Run tests to verify they pass**

Run: `host\build\Debug\spectra-host-tests.exe "*video*"`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/src/video_cue.cpp host/tests/test_video_cue.cpp
git commit -m "feat(host): video cue host-driven loop, in-point guard, cumulative progress"
```

---

### Task 6: campo `play_count` en el inspector (descriptores + dev_server)

**Files:**
- Modify: `host/src/audio_cue.cpp` (`descriptor()`, `default_params()`)
- Modify: `host/src/video_cue.cpp` (`descriptor()`, `default_params()`)
- Modify: `host/tools/dev_server.py:86-96, 163-164`
- Test: `host/tests/test_audio_cue.cpp`

**Interfaces:**
- Produces: descriptor con propiedad `play_count` (kind `number`, `min:1`, `show_when {loop:false}`); `default_params` con `play_count:1`.

- [ ] **Step 1: Write the failing test**

Añadir a `host/tests/test_audio_cue.cpp`:

```cpp
TEST_CASE("audio descriptor exposes play_count gated on loop off") {
    BusFixture f;
    AudioCueType type(f.obs, f.buses);
    auto d = type.descriptor();
    auto it = std::find_if(d.properties.begin(), d.properties.end(),
                           [](const auto& p) { return p.key == "play_count"; });
    REQUIRE(it != d.properties.end());
    REQUIRE(it->kind == "number");
    REQUIRE(type.default_params()["play_count"] == 1);
}
```

(Requiere `#include <algorithm>` en el test si no está.)

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe "*exposes play_count*"`
Expected: FAIL (no existe la propiedad).

- [ ] **Step 3: Add the property to both descriptors**

En `host/src/audio_cue.cpp` `descriptor()`, tras la línea de `loop`:

```cpp
        {"play_count", "Play count", "number", {{"min", 1}, {"show_when", {{"loop", false}}}}},
```

Y en `default_params()` de audio, añadir `{"play_count", 1},` al objeto.

En `host/src/video_cue.cpp` `descriptor()`, tras la línea de `loop` (línea 133):

```cpp
        {"play_count", "Play count", "number", {{"min", 1}, {"show_when", {{"loop", false}}}}},
```

Y en `default_params()` de vídeo, añadir `{"play_count", 1},`.

- [ ] **Step 4: Reflect play_count in the dev_server descriptors**

En `host/tools/dev_server.py`, en los descriptores audio y vídeo (tras cada `{"key": "loop", ...}`, líneas 86 y 94), añadir:

```python
        {"key": "play_count", "label": "Play count", "kind": "number",
         "extra": {"min": 1, "show_when": {"loop": False}}},
```

Y en las plantillas de params por defecto (líneas 163-164), añadir `"play_count": 1` a los objetos `"audio"` y `"video"`.

- [ ] **Step 5: Run test to verify it passes**

Run: `host\build\Debug\spectra-host-tests.exe "*exposes play_count*,*default params*"`
Expected: PASS.

- [ ] **Step 6: (opcional) CDP offline probe del inspector**

`show_when` es mecanismo ya probado (lo usan las control cues) y el render/ocultado del campo queda cubierto por el test C++ del descriptor (Step 1) y por el smoke real (Task 8). Esta sonda es opcional; hacerla solo si se quiere la verificación visual offline. Si se hace: arrancar el dev_server, y con `tools/debug/probe.py` (reiniciar el dev_server antes — el snapshot muta; recargar con `Page.reload{ignoreCache:true}`) verificar que, seleccionada una cue de audio, el campo "Play count" aparece con `loop=false` y desaparece al marcar `loop`. Registrar PASS.

- [ ] **Step 7: Commit**

```bash
git add host/src/audio_cue.cpp host/src/video_cue.cpp host/tools/dev_server.py host/tests/test_audio_cue.cpp
git commit -m "feat(ui): play_count field in the inspector, gated on loop off"
```

---

### Task 7: correcciones de documentación restantes

**Files:**
- Modify: `host/src/real_obs_backend.cpp:69-70`
- Modify: `state.md`

**Interfaces:** ninguna (solo docs/comentarios).

- [ ] **Step 1: Correct the real backend comment**

En `host/src/real_obs_backend.cpp:69-70`, reemplazar el comentario:

```cpp
    // A null on_ended (native infinite loop, no in-point) means no natural end:
    // the source loops internally and never fires media_ended. Skip the signal.
```

- [ ] **Step 2: Reframe the state.md TODO entries**

En `state.md`, mover a hechas las entradas "Loop desde el in-point" y "`play_count` finito (N>1)", reencuadrándolas como límites de implementación (no de `ffmpeg_source`), resueltas por este slice (commit de referencia + sesión). Mantener "Pitch real" como límite real pendiente.

- [ ] **Step 3: Commit**

```bash
git add host/src/real_obs_backend.cpp state.md
git commit -m "docs: correct media_ended loop comment and reframe loop TODOs as done"
```

---

### Task 8: recompilar el plugin, desplegar y smoke

**Files:** ninguno de código (build + despliegue).

- [ ] **Step 1: Full test suites green**

Run: `cmake --build core/build --config Debug && core\build\Debug\spectra-core-tests.exe` y `cmake --build host/build --config Debug && host\build\Debug\spectra-host-tests.exe`
Expected: ambas PASS.

- [ ] **Step 2: Compile the plugin (RelWithDebInfo)**

Configurar/compilar según `state.md` → Plugin OBS:

```
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```
Expected: `host/build-plugin/RelWithDebInfo/spectra-obs.dll`.

- [ ] **Step 3: Archive + deploy**

Cerrar OBS (yo). Archivar el dll instalado (`spectra-obs.dll.<timestamp>.bak`), copiar el nuevo a `%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\`, más `data\` si cambió. Relanzar OBS.

- [ ] **Step 4: Smoke del usuario**

- Cue de audio con in-point y **loop infinito**: reentra en el in-point cada vuelta (no al principio); confirmar de oído que la costura sigue inapreciable en el flujo real de spectra.
- Cue de audio con **play_count=3**: suena 3 veces exactas y para (dispara la next action al terminar).
- Cue de vídeo con play_count finito y con loop+in-point: mismo comportamiento.
- Guarda: cue con in-point ≥ duración aparece broken.

- [ ] **Step 5: Commit (si el smoke exige ajustes, aplicarlos antes)**

Cerrar el slice: actualizar `state.md` History con la sesión, dejar `git status` limpio.

---

## Notas de ejecución

- Verificar cada interfaz contra el código real antes de cada task (patrón del proyecto): firmas de `VideoFixture`/`VideoCueType` (Task 5), y que `test_video_cue.cpp` tenga un fixture reutilizable.
- Reiniciar el dev_server entre sondas CDP (el snapshot muta) y recargar con `ignoreCache` (caché del cdp_profile).
- El core no se toca en ningún task.
