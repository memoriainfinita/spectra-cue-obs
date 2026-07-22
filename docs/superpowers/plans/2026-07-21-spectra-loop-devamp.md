# Loop points + devamp — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Una región de loop dentro del clip (loop start / loop end) y un verbo `devamp` que sale del bucle en directo y deja sonar la cola hasta el out-point.

**Architecture:** Parte A saca el out-point de `Cue::duration_override` y lo convierte en el param `media_out_ms`, simétrico con `media_in_ms`; sin eso el engine programa una parada dura (`engine.cpp:254-255`) que mata el vamp. Parte B añade los dos params de loop, el sondeo por posición en `MediaPlayback::update()` (el loop de hoy solo sabe volver en `media_ended`), el verbo `devamp` bajando por `CueInstance`, y los handles y el botón en la UI.

**Tech Stack:** C++17, Catch2 (amalgamated), CMake, Preact + htm (UI, sin build step), sondas CDP en Python.

## Global Constraints

- Spec de referencia: `docs/superpowers/specs/2026-07-21-spectra-loop-devamp-design.md`.
- CMake no está en el PATH: anteponer `C:\Program Files\CMake\bin`. Usar `-S`/`-B` absolutos.
- Core: `cmake -S core -B core/build && cmake --build core/build --config Debug`, ejecutar `core\build\Debug\spectra-core-tests.exe`.
- Host: `cmake -S host -B host/build && cmake --build host/build --config Debug`, ejecutar `host\build\Debug\spectra-host-tests.exe`.
- Tests UI: `node --test host/data/ui/*.test.mjs` (glob explícito; `node --test <dir>` no descubre en Node 24).
- Sondas CDP **en aislamiento**, nunca encadenadas con `&&`: precedente de fallo por contención del puerto 8765 (sesiones 55 y 57).
- `seek_media` solo es seguro sobre una source pausada (`obs_backend.h:67-70`): todo reposicionamiento va por pausa-seek-resume.
- Sin nombres de producto de terceros en comentarios de código.
- El core no debe conocer el concepto de vamp. Lo único que toca en core es la migración de esquema en `show_io.cpp` y los virtuales genéricos de `CueInstance`.

---

# PARTE A — el out-point pasa a ser `media_out_ms`

### Task 1: Migración de esquema en la carga del show

**Files:**
- Modify: `core/src/show_io.cpp:236`
- Test: `core/tests/show_io_test.cpp`

**Interfaces:**
- Produces: tras cargar, una cue `audio`/`video` con `duration_ms` en el JSON y sin `params.media_out_ms` queda con `params["media_out_ms"] == duration_ms + params["media_in_ms"]` y `duration_override` vacío.

Nota de coordenadas: `duration_ms` era una **longitud** desde el in-point; `media_out_ms` es una **posición absoluta** en el archivo. La migración suma el in-point.

- [ ] **Step 1: Write the failing test**

```cpp
TEST_CASE("legacy media out migrates from duration_ms to media_out_ms") {
    nlohmann::json j = R"({
      "lists":[{"id":"l1","name":"L","cues":[
        {"id":"c1","type":"audio","number":"1","target":"a.wav",
         "duration_ms":5000,"params":{"media_in_ms":2000}}
      ]}]
    })"_json;
    spectra::Show s = spectra::show_from_json(j);
    const spectra::Cue& c = s.lists[0].cues[0];
    REQUIRE(c.params.value("media_out_ms", 0) == 7000);   // 5000 length + 2000 in
    REQUIRE(!c.duration_override.has_value());
}

TEST_CASE("migration is idempotent and leaves non-media cues alone") {
    nlohmann::json j = R"({
      "lists":[{"id":"l1","name":"L","cues":[
        {"id":"c1","type":"audio","number":"1","target":"a.wav",
         "duration_ms":5000,"params":{"media_out_ms":9000}},
        {"id":"c2","type":"image","number":"2","target":"i.png","duration_ms":3000}
      ]}]
    })"_json;
    spectra::Show s = spectra::show_from_json(j);
    REQUIRE(s.lists[0].cues[0].params.value("media_out_ms", 0) == 9000);  // untouched
    REQUIRE(!s.lists[0].cues[0].duration_override.has_value());           // still dropped
    REQUIRE(s.lists[0].cues[1].duration_override == spectra::Ms{3000});   // image keeps it
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `core\build\Debug\spectra-core-tests.exe "*media out migrates*"`
Expected: FAIL — `media_out_ms` ausente (vale 0) y `duration_override` presente.

- [ ] **Step 3: Write minimal implementation**

En `core/src/show_io.cpp`, sustituir la línea 236 por:

```cpp
    if (j.contains("duration_ms")) c.duration_override = Ms{j["duration_ms"].get<int64_t>()};
    // Schema migration: media cues stored their out-point as the duration
    // override. The out is a media property (symmetric with media_in_ms), and
    // an override also schedules a hard stop that would cut a looping cue, so
    // it moves into params. duration_ms was a length from the in-point;
    // media_out_ms is an absolute file position.
    if ((c.type == "audio" || c.type == "video") && c.duration_override) {
        if (!c.params.contains("media_out_ms")) {
            c.params["media_out_ms"] =
                c.duration_override->count() + c.params.value("media_in_ms", 0);
        }
        c.duration_override.reset();
    }
```

- [ ] **Step 4: Run tests to verify they pass**

Run: `core\build\Debug\spectra-core-tests.exe`
Expected: PASS, sin regresiones.

- [ ] **Step 5: Commit**

```bash
git add core/src/show_io.cpp core/tests/show_io_test.cpp
git commit -m "feat(core): migrate media out-point from duration_ms to media_out_ms"
```

---

### Task 2: `media_out` en los params de audio y vídeo

**Files:**
- Modify: `host/include/spectra_host/audio_params.h:31`, `host/src/audio_params.cpp:48`
- Modify: `host/include/spectra_host/video_params.h`, `host/src/video_params.cpp` (mismo par de líneas, verificar el nombre exacto del campo antes de editar)
- Test: `host/tests/audio_params_test.cpp`

**Interfaces:**
- Produces: `AudioParams::media_out` de tipo `std::optional<spectra::Ms>` (`std::nullopt` = fin del archivo). Idem en los params de vídeo.

- [ ] **Step 1: Write the failing test**

```cpp
TEST_CASE("audio params carry the media out-point") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"media_in_ms", 1000}, {"media_out_ms", 8000}};
    auto p = spectra::host::audio_params_from_cue(c);
    REQUIRE(p.media_in == spectra::Ms{1000});
    REQUIRE(p.media_out.has_value());
    REQUIRE(*p.media_out == spectra::Ms{8000});
}

TEST_CASE("absent media out means end of file") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    auto p = spectra::host::audio_params_from_cue(c);
    REQUIRE(!p.media_out.has_value());
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `host\build\Debug\spectra-host-tests.exe "*media out-point*"`
Expected: FAIL de compilación — `media_out` no existe.

- [ ] **Step 3: Write minimal implementation**

En `audio_params.h`, tras `media_in`:

```cpp
    spectra::Ms media_in{0};   // in-point into the file (spec 3c-3b)
    // Out-point into the file, absolute. Empty = play to the end of the file.
    std::optional<spectra::Ms> media_out{};
```

En `audio_params.cpp`, tras la línea de `media_in`:

```cpp
    p.media_in = Ms{j.value("media_in_ms", 0)};
    if (j.contains("media_out_ms")) p.media_out = Ms{j["media_out_ms"].get<int64_t>()};
```

Repetir literalmente en los params de vídeo.

- [ ] **Step 4: Run tests to verify they pass**

Run: `host\build\Debug\spectra-host-tests.exe`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/audio_params.h host/src/audio_params.cpp host/include/spectra_host/video_params.h host/src/video_params.cpp host/tests/audio_params_test.cpp
git commit -m "feat(host): parse media_out_ms into audio and video params"
```

---

### Task 3: La duración efectiva deriva del out-point

**Files:**
- Modify: `host/src/media_playback.cpp:8-14`, `host/include/spectra_host/media_playback.h:15-20`
- Modify: `host/src/audio_cue.cpp` — **tres** llamadas (`:139` en `duration_of`, `:146` y `:147` en `create_instance`; la de `:147` calcula la ventana de una pasada con `play_count=1` y también debe recortar por el out)
- Modify: `host/src/video_cue.cpp` — las tres llamadas equivalentes
- Test: `host/tests/media_playback_test.cpp`

**Interfaces:**
- Produces: `effective_media_duration(std::optional<Ms> base, double rate, int play_count, Ms media_in, std::optional<Ms> media_out)`. El out recorta la base antes de restar el in.

- [ ] **Step 1: Write the failing test**

```cpp
using spectra::Ms;
using spectra::host::effective_media_duration;

TEST_CASE("out-point trims the effective duration") {
    // base 10s, in 1s, out 6s -> window 5s
    auto d = effective_media_duration(Ms{10000}, 1.0, 1, Ms{1000}, Ms{6000});
    REQUIRE(d == Ms{5000});
}

TEST_CASE("out-point beyond the file is clamped to the file") {
    auto d = effective_media_duration(Ms{10000}, 1.0, 1, Ms{0}, Ms{99000});
    REQUIRE(d == Ms{10000});
}

TEST_CASE("out-point at or before the in-point yields no usable window") {
    auto d = effective_media_duration(Ms{10000}, 1.0, 1, Ms{5000}, Ms{5000});
    REQUIRE(!d.has_value());
}

TEST_CASE("infinite play count stays indefinite regardless of out") {
    auto d = effective_media_duration(Ms{10000}, 1.0, 0, Ms{0}, Ms{6000});
    REQUIRE(!d.has_value());
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `host\build\Debug\spectra-host-tests.exe "*out-point*"`
Expected: FAIL de compilación — la función toma 4 argumentos.

- [ ] **Step 3: Write minimal implementation**

`media_playback.cpp`:

```cpp
std::optional<Ms> effective_media_duration(std::optional<Ms> base, double rate, int play_count,
                                           Ms media_in, std::optional<Ms> media_out) {
    if (!base || play_count == 0 || rate <= 0.0) return std::nullopt;  // infinite/unknown
    Ms end = *base;
    if (media_out && *media_out < end) end = *media_out;   // out trims, never extends
    long long usable = end.count() - media_in.count();
    if (usable <= 0) return std::nullopt;                              // in-point past the end
    return Ms{static_cast<long long>(static_cast<double>(usable) * play_count / rate)};
}
```

Actualizar la declaración en `media_playback.h` con el parámetro nuevo y su comentario, y las **seis** llamadas (tres en `audio_cue.cpp`, tres en `video_cue.cpp`) pasando `p.media_out` / `aparams_.media_out` como quinto argumento. Incluida la de la ventana de una pasada (`effective_media_duration(base, p.rate, 1, p.media_in, p.media_out)`): la cola tras el out no cuenta como parte de la pasada.

- [ ] **Step 4: Run tests to verify they pass**

Run: `host\build\Debug\spectra-host-tests.exe`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add host/src/media_playback.cpp host/include/spectra_host/media_playback.h host/src/audio_cue.cpp host/src/video_cue.cpp host/tests/media_playback_test.cpp
git commit -m "feat(host): derive effective duration from the media out-point"
```

---

### Task 4: El handle de out escribe `media_out_ms`

**Files:**
- Modify: `host/data/ui/waveform.js:110-156`

**Interfaces:**
- Consumes: `params.media_out_ms` (Task 2).
- Produces: `outMs` sale de los params; el handle de out y el de in commitean `media_out_ms` y ya no `duration_ms`.

Fallback de lectura: shows aún no migrados en memoria (o el fixture del dev_server) siguen dando el out por `st.durations`. Se mantiene como respaldo para no romper la sonda existente.

- [ ] **Step 1: Modify the out derivation**

Sustituir las líneas 112-113:

```js
  const durMs = st.durations[cue.id] || 0;
  const outMs = Math.min(fileMs, inMs + durMs);
```

por:

```js
  // Out-point is a media param (spec 2026-07-21). Legacy fallback: a show not
  // yet migrated reports its window through the snapshot durations.
  const paramOut = cue.params && cue.params.media_out_ms;
  const durMs = st.durations[cue.id] || 0;
  const outMs = Math.min(fileMs, paramOut != null ? paramOut : inMs + durMs);
```

- [ ] **Step 2: Rewrite the two handles that commit the out**

```js
  // Left handle: pinned in-point. Out edge fixed -> only the in moves.
  const onIn = (e) => drag(e, (dMs) => {
    const ni = clampMs(inMs + dMs, 0, outMs - 100);
    return { ...cue,
             params: { ...(cue.params || {}), media_in_ms: Math.round(ni),
                       media_out_ms: Math.round(outMs) } };
  });
  // Right handle: out-point.
  const onOut = (e) => drag(e, (dMs) => {
    const no = clampMs(outMs + dMs, inMs + 100, fileMs);
    return { ...cue,
             params: { ...(cue.params || {}), media_out_ms: Math.round(no) } };
  });
```

- [ ] **Step 3: Run the existing waveform probe**

Run: `python tools/debug/probe_waveform.py`
Expected: PASS. Las aserciones de arrastre de in/out ahora ven `media_out_ms` en el `edit_cue`; si la sonda asertaba `duration_ms`, actualizar esa aserción al campo nuevo y dejar constancia en el commit.

- [ ] **Step 4: Commit**

```bash
git add host/data/ui/waveform.js tools/debug/probe_waveform.py
git commit -m "feat(ui): waveform out handle commits media_out_ms"
```

---

### Task 5: Checkpoint de la parte A

- [ ] **Step 1: Full offline suite**

Run, por separado:
```
core\build\Debug\spectra-core-tests.exe
host\build\Debug\spectra-host-tests.exe
node --test host/data/ui/*.test.mjs
python tools/debug/probe_waveform.py
python tools/debug/probe_fade_curve.py
```
Expected: todo PASS.

- [ ] **Step 2: Verificar a mano el show real**

Abrir `host/data/test-show.spectra` y comprobar que las cues de media que tuvieran `duration_ms` conservan su ventana tras la migración (el valor debe reaparecer como `media_out_ms = duration_ms + media_in_ms`).

- [ ] **Step 3: Commit si hubo ajustes**

---

# PARTE B — loop points + devamp

### Task 6: Params de loop

**Files:**
- Modify: `host/include/spectra_host/audio_params.h`, `host/src/audio_params.cpp`, y sus gemelos de vídeo
- Test: `host/tests/audio_params_test.cpp`

**Interfaces:**
- Produces: `AudioParams::loop_start` y `AudioParams::loop_end`, ambos `std::optional<spectra::Ms>`.

- [ ] **Step 1: Write the failing test**

```cpp
TEST_CASE("audio params carry the loop region") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"loop_start_ms", 2000}, {"loop_end_ms", 6000}};
    auto p = spectra::host::audio_params_from_cue(c);
    REQUIRE(*p.loop_start == spectra::Ms{2000});
    REQUIRE(*p.loop_end == spectra::Ms{6000});
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `host\build\Debug\spectra-host-tests.exe "*loop region*"`
Expected: FAIL de compilación.

- [ ] **Step 3: Write minimal implementation**

Header:
```cpp
    // Loop region inside the clip, absolute file ms. Empty start = media_in,
    // empty end = media_out. Only honored when play_count == 0.
    std::optional<spectra::Ms> loop_start{};
    std::optional<spectra::Ms> loop_end{};
```
Parser:
```cpp
    if (j.contains("loop_start_ms")) p.loop_start = Ms{j["loop_start_ms"].get<int64_t>()};
    if (j.contains("loop_end_ms")) p.loop_end = Ms{j["loop_end_ms"].get<int64_t>()};
```

- [ ] **Step 4: Run tests to verify they pass**

Run: `host\build\Debug\spectra-host-tests.exe`

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/audio_params.h host/src/audio_params.cpp host/include/spectra_host/video_params.h host/src/video_params.cpp host/tests/audio_params_test.cpp
git commit -m "feat(host): parse loop_start_ms and loop_end_ms"
```

---

### Task 7: `MediaSettings` transporta loop y out

**Files:**
- Modify: `host/include/spectra_host/obs_backend.h:23-30`
- Modify: `host/src/audio_cue.cpp:28-36`, `host/src/video_cue.cpp` (bloque equivalente)

**Interfaces:**
- Produces: `MediaSettings::loop_start_ms`, `::loop_end_ms`, `::out_ms`, los tres `std::optional<spectra::Ms>`.

- [ ] **Step 1: Extend the struct**

```cpp
struct MediaSettings {
    std::string file;
    bool looping{false};       // true when play_count is infinite
    int play_count{1};         // 0 = infinite
    double rate{1.0};
    bool preserve_pitch{true};
    spectra::Ms start_ms{0};   // media in-point: start playback from here (spec 3c-3b)
    // Loop region and out-point, absolute file ms (spec 2026-07-21). The host
    // drives the loop by polling the media position when a region is effective.
    std::optional<spectra::Ms> loop_start_ms{};
    std::optional<spectra::Ms> loop_end_ms{};
    std::optional<spectra::Ms> out_ms{};
};
```

- [ ] **Step 2: Fill them in `AudioCueInstance::start`**

Sustituir la línea 33 y añadir tras `s.start_ms`:

```cpp
        s.start_ms = params_.media_in;
        s.loop_start_ms = params_.loop_start;
        s.loop_end_ms = params_.loop_end;
        s.out_ms = params_.media_out;
        // Native gapless loop only when infinite, no in-point and no loop
        // region: any of those needs the host to drive the loop by position.
        s.looping = params_.play_count == 0 && params_.media_in == Ms{0} &&
                    !params_.loop_start && !params_.loop_end && !params_.media_out;
```

Replicar en `video_cue.cpp`.

- [ ] **Step 3: Build**

Run: `cmake --build host/build --config Debug`
Expected: compila.

- [ ] **Step 4: Commit**

```bash
git add host/include/spectra_host/obs_backend.h host/src/audio_cue.cpp host/src/video_cue.cpp
git commit -m "feat(host): carry loop region and out-point in MediaSettings"
```

---

### Task 8: El loop vuelve por posición

**Files:**
- Modify: `host/include/spectra_host/media_playback.h:102-121` (`update`), campos privados, `create`/`create_for_bus`
- Test: `host/tests/media_playback_test.cpp`

**Interfaces:**
- Produces: `MediaPlayback` salta a `loop_start` al pasar `loop_end`; expone `bool vamping() const`.

Saneado: los puntos se recortan a `[start_ms_, out]` al arrancar; `loop_end <= loop_start` desactiva la región.

- [ ] **Step 1: Write the failing test**

```cpp
TEST_CASE("loop region returns to loop start by position") {
    FakeObsBackend obs;
    ChannelPool pool(1);
    MediaPlayback mp(obs, pool);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = Ms{2000}; s.loop_end_ms = Ms{6000};
    int finished = 0;
    REQUIRE(mp.create("m", s, [&] { ++finished; }));
    auto h = mp.handle();
    REQUIRE(mp.vamping());

    obs.rec(h)->time = Ms{5000};
    mp.update(Ms{0});
    REQUIRE(obs.rec(h)->time == Ms{5000});          // inside the region: no jump

    obs.rec(h)->media_ops.clear();
    obs.rec(h)->time = Ms{6100};
    mp.update(Ms{10});
    REQUIRE(obs.rec(h)->time == Ms{2000});          // jumped back to loop start
    REQUIRE(obs.rec(h)->media_ops ==
            std::vector<std::string>{"pause", "seek", "resume"});
    REQUIRE(finished == 0);
}

TEST_CASE("a paused instance does not vamp") {
    FakeObsBackend obs; ChannelPool pool(1); MediaPlayback mp(obs, pool);
    MediaSettings s; s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = Ms{2000}; s.loop_end_ms = Ms{6000};
    REQUIRE(mp.create("m", s, [] {}));
    auto h = mp.handle();
    mp.pause();
    obs.rec(h)->time = Ms{6100};
    mp.update(Ms{10});
    REQUIRE(obs.rec(h)->time == Ms{6100});          // frozen
}

TEST_CASE("an inverted loop region is ignored") {
    FakeObsBackend obs; ChannelPool pool(1); MediaPlayback mp(obs, pool);
    MediaSettings s; s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = Ms{6000}; s.loop_end_ms = Ms{2000};
    REQUIRE(mp.create("m", s, [] {}));
    REQUIRE(!mp.vamping());
}

TEST_CASE("a single-play cue ends at its out-point by position") {
    // Task 1 removed the engine hard-stop; the out is now enforced here.
    FakeObsBackend obs; ChannelPool pool(1); MediaPlayback mp(obs, pool);
    MediaSettings s; s.file = "a.wav"; s.play_count = 1; s.out_ms = Ms{4000};
    int finished = 0;
    REQUIRE(mp.create("m", s, [&] { ++finished; }));
    obs.rec(mp.handle())->time = Ms{4000};
    mp.update(Ms{10});
    REQUIRE(finished == 1);
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `host\build\Debug\spectra-host-tests.exe "*loop region returns*"`
Expected: FAIL de compilación — `vamping()` no existe.

- [ ] **Step 3: Write minimal implementation**

Campos privados nuevos en `media_playback.h`:

```cpp
    Ms loop_start_{0};
    Ms loop_end_{0};
    bool has_region_{false};   // an effective loop region: vamp until devamped
    bool vamping_{false};
    std::optional<Ms> out_{};
```

Helper privado (el salto va en coordenadas de archivo; `seek()` no sirve porque suma el in-point):

```cpp
    // Reposition to an absolute file position. Same gate as apply_in_point:
    // the demux thread only honors a seek while the backing media is paused.
    void seek_file(Ms file_pos) {
        if (!handle_) return;
        bool was_paused = paused_;
        obs_.pause_backing(handle_);
        obs_.seek_media(handle_, file_pos);
        if (!was_paused) obs_.resume_backing(handle_);
    }
```

En `create` y `create_for_bus`, tras fijar `start_ms_`:

```cpp
    out_ = s.out_ms;
    loop_start_ = s.loop_start_ms.value_or(start_ms_);
    loop_end_ = s.loop_end_ms.value_or(out_.value_or(Ms{0}));
    if (loop_start_ < start_ms_) loop_start_ = start_ms_;
    if (out_ && loop_end_ > *out_) loop_end_ = *out_;
    has_region_ = s.play_count == 0 && loop_end_ > loop_start_;
    vamping_ = has_region_;
```

En `update`, tras la guarda de `paused_` (la línea `if (paused_ || !handle_ || !vol_.active()) return;` se parte en dos para que el vamp corra aunque no haya fade activo):

```cpp
        if (paused_ || !handle_) return;
        if (vamping_) {
            if (auto t = obs_.media_time()) { /* see below */ }
        }
```

Forma final del bloque, sustituyendo la línea 116:

```cpp
        if (paused_ || !handle_) return;
        if (auto t = obs_.media_time(handle_)) {
            if (vamping_ && *t >= loop_end_) {
                seek_file(loop_start_);
            } else if (!vamping_ && out_ && *t >= *out_ && !done_) {
                // Reached the out-point. Task 1 removed the engine's hard-stop
                // that used to fire here, so this is now the only mechanism that
                // ends ANY media cue with an out before the file end -- not just
                // the devamped tail. Guarded by done_ against a later media_ended.
                done_ = true;
                if (on_finished_) on_finished_();
            }
        }
        if (!vol_.active()) return;
```

**Modificar además el bucle de `pending_ends_` (líneas 106-115).** Hoy, con `play_count==0`, un
`media_ended` siempre reinicia. Tras un devamp de una cue de región infinita cuya cola llega al
**final del archivo** (out en el fin, o sin out explícito pero con región), `media_ended` reiniciaría
el loop en vez de terminar. La condición de fin verdadero pasa a contemplar ese caso:

```cpp
        for (int n = pending_ends_.exchange(0); n > 0 && handle_ && !done_; --n) {
            ++plays_done_;
            bool finite_done  = play_count_ != 0 && plays_done_ >= play_count_;
            // A region cue that has been devamped ends when its tail hits the
            // file end; a plain infinite loop (no region) keeps restarting.
            bool devamped_end = play_count_ == 0 && has_region_ && !vamping_;
            if (finite_done || devamped_end) {
                done_ = true;
                if (on_finished_) on_finished_();
            } else {
                obs_.media_restart(handle_);
                apply_in_point();
            }
        }
```

Un loop infinito sin región (`has_region_` false, sesión 45) conserva exactamente su
comportamiento: `devamped_end` nunca es cierto.

Accesor público:

```cpp
    bool vamping() const { return vamping_; }
```

- [ ] **Step 4: Run tests to verify they pass**

Run: `host\build\Debug\spectra-host-tests.exe`
Expected: PASS, incluidos los tests de loop de la sesión 45 (sin región, `has_region_` es false y la ruta de `media_ended` queda intacta).

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/media_playback.h host/tests/media_playback_test.cpp
git commit -m "feat(host): drive the loop region by media position"
```

---

### Task 9: `devamp` en `MediaPlayback`

**Files:**
- Modify: `host/include/spectra_host/media_playback.h`
- Test: `host/tests/media_playback_test.cpp`

**Interfaces:**
- Produces: `void MediaPlayback::devamp()`.

- [ ] **Step 1: Write the failing test**

```cpp
TEST_CASE("devamp leaves the loop and the tail ends at the out-point") {
    FakeObsBackend obs; ChannelPool pool(1); MediaPlayback mp(obs, pool);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = Ms{2000}; s.loop_end_ms = Ms{6000}; s.out_ms = Ms{9000};
    int finished = 0;
    REQUIRE(mp.create("m", s, [&] { ++finished; }));
    auto h = mp.handle();

    mp.devamp();
    REQUIRE(!mp.vamping());

    obs.rec(h)->time = Ms{6100};
    mp.update(Ms{10});
    REQUIRE(obs.rec(h)->time == Ms{6100});     // no jump back: playing the tail
    REQUIRE(finished == 0);

    obs.rec(h)->time = Ms{9000};
    mp.update(Ms{20});
    REQUIRE(finished == 1);                    // out-point ends the cue

    obs.rec(h)->time = Ms{9500};
    mp.update(Ms{30});
    REQUIRE(finished == 1);                    // guarded by done_
}

TEST_CASE("devamp on a non-vamping instance is a no-op") {
    FakeObsBackend obs; ChannelPool pool(1); MediaPlayback mp(obs, pool);
    MediaSettings s; s.file = "a.wav";
    REQUIRE(mp.create("m", s, [] {}));
    mp.devamp();
    REQUIRE(!mp.vamping());
}

TEST_CASE("devamped region cue with no explicit out ends at the file end") {
    // Region, infinite, out empty -> tail plays to file end; media_ended must
    // end the cue, not restart it.
    FakeObsBackend obs; ChannelPool pool(1); MediaPlayback mp(obs, pool);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = Ms{2000}; s.loop_end_ms = Ms{6000};   // out empty
    int finished = 0;
    REQUIRE(mp.create("m", s, [&] { ++finished; }));
    mp.devamp();
    obs.end_media(mp.handle());   // file reached its end
    mp.update(Ms{10});
    REQUIRE(finished == 1);       // ended, not restarted
}

TEST_CASE("a plain infinite loop keeps restarting on media_ended") {
    // Regression of the session-45 host-driven loop: no region, in-point set.
    FakeObsBackend obs; ChannelPool pool(1); MediaPlayback mp(obs, pool);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0; s.start_ms = Ms{500};
    int finished = 0;
    REQUIRE(mp.create("m", s, [&] { ++finished; }));
    REQUIRE(!mp.vamping());
    obs.end_media(mp.handle());
    mp.update(Ms{10});
    REQUIRE(finished == 0);       // restarted, never ends
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `host\build\Debug\spectra-host-tests.exe "*devamp leaves the loop*"`
Expected: FAIL de compilación.

- [ ] **Step 3: Write minimal implementation**

```cpp
    // Leave the loop: playback continues past loop_end into the tail, which
    // ends at the out-point. No-op when not vamping.
    void devamp() { vamping_ = false; }
```

- [ ] **Step 4: Write the failing test for seek-past-loop-end (spec decision 2)**

```cpp
TEST_CASE("seeking past the loop end implicitly devamps") {
    FakeObsBackend obs; ChannelPool pool(1); MediaPlayback mp(obs, pool);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = Ms{2000}; s.loop_end_ms = Ms{6000}; s.out_ms = Ms{9000};
    REQUIRE(mp.create("m", s, [] {}));
    REQUIRE(mp.vamping());
    mp.seek(Ms{7000});          // playback time; start_ms_ is 0 here
    REQUIRE(!mp.vamping());     // dragged into the tail: do not yank back
}

TEST_CASE("seeking inside the loop keeps vamping") {
    FakeObsBackend obs; ChannelPool pool(1); MediaPlayback mp(obs, pool);
    MediaSettings s;
    s.file = "a.wav"; s.play_count = 0;
    s.loop_start_ms = Ms{2000}; s.loop_end_ms = Ms{6000};
    REQUIRE(mp.create("m", s, [] {}));
    mp.seek(Ms{3000});
    REQUIRE(mp.vamping());
}
```

- [ ] **Step 5: Implement it inside `seek`**

Sin esto, arrastrar el playhead a la cola devuelve al bucle de un tirón y se lee como un bug.

```cpp
    void seek(spectra::Ms t) {
        if (!handle_) return;
        // Landing past the loop end is an implicit devamp: the operator asked
        // to be in the tail, so do not yank playback back into the region.
        if (vamping_ && t + start_ms_ >= loop_end_) vamping_ = false;
        bool was_paused = paused_;
        obs_.pause_backing(handle_);
        obs_.seek_media(handle_, t + start_ms_);
        if (!was_paused) obs_.resume_backing(handle_);
    }
```

- [ ] **Step 6: Run tests to verify they pass**

Run: `host\build\Debug\spectra-host-tests.exe`

- [ ] **Step 7: Commit**

```bash
git add host/include/spectra_host/media_playback.h host/tests/media_playback_test.cpp
git commit -m "feat(host): devamp exits the loop and plays the tail"
```

---

### Task 10: El verbo baja por el core

**Files:**
- Modify: `core/include/spectra/cue_type.h:57` (junto a `seek`)
- Modify: `core/include/spectra/engine.h`, `core/src/engine.cpp` (junto a `Engine::pause`/`resume`)
- Test: `core/tests/engine_test.cpp`

**Interfaces:**
- Produces: `virtual void CueInstance::devamp() {}`, `virtual bool CueInstance::vamping() const { return false; }`, `void Engine::devamp(const std::string& cue_id)`.

- [ ] **Step 1: Write the failing test**

Con el cue-type de prueba del propio `engine_test.cpp`, extendido con un contador `devamps` y un flag `vamping`:

```cpp
TEST_CASE("engine devamp reaches the live instance") {
    // Arrange the fixture the same way the pause/resume tests do, then:
    eng.trigger("c1", spectra::TriggerMode::direct);
    eng.devamp("c1");
    REQUIRE(fake_type.devamps == 1);
}

TEST_CASE("devamp on a cue with no live instance is a no-op") {
    eng.devamp("c1");   // never triggered
    REQUIRE(fake_type.devamps == 0);
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `core\build\Debug\spectra-core-tests.exe "*devamp*"`
Expected: FAIL de compilación — `Engine::devamp` no existe.

- [ ] **Step 3: Write minimal implementation**

`cue_type.h`, junto a `seek`:

```cpp
    // Leave a loop and continue into whatever follows it. Cue-types without a
    // loop ignore it. vamping() reports whether the instance is still looping,
    // so a surface can offer the verb only while it applies.
    virtual void devamp() {}
    virtual bool vamping() const { return false; }
```

`engine.h`, declarar `void devamp(const std::string& cue_id);` junto a `pause`/`resume`.

`events.h`: añadir `cue_devamped` en **dos** sitios — el enum `EventType` (junto a `cue_resumed`, línea ~22) y el switch de nombres (`case EventType::cue_devamped: return "cue_devamped";`, junto a la línea 45). La string `"cue_devamped"` es la que consumen el bridge y `store.js`.

`engine.cpp`, copiando la forma exacta de `Engine::pause(id)` (`engine.cpp:623-630`), que usa el helper `live_of(cue_id)` sobre el vector `live_` y emite un evento:

```cpp
void Engine::devamp(const std::string& cue_id) {
    bool any = false;
    for (auto& live : live_of(cue_id)) {
        if (live->media && live->media->vamping()) any = true;
        if (live->media) live->media->devamp();
    }
    if (any) emit(EventType::cue_devamped, cue_id);
}
```

El evento `cue_devamped` es nuevo: añadirlo al enum `EventType` (core), junto a `cue_paused`/`cue_resumed`. Sin él, el botón de Active Cues no se enteraría del devamp hasta el siguiente snapshot completo (el store aplica eventos incrementales, no re-sondea). Lo consume `store.js` en la Task 13.

- [ ] **Step 4: Run tests to verify they pass**

Run: `core\build\Debug\spectra-core-tests.exe`

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/cue_type.h core/include/spectra/engine.h core/src/engine.cpp core/tests/engine_test.cpp
git commit -m "feat(core): devamp verb on CueInstance and Engine"
```

---

### Task 11: Acción `devamp` en la cue de control

**Files:**
- Modify: `core/src/engine.cpp:393-395` (`begin_control`)
- Modify: `host/src/control_cue.cpp:13`
- Modify: `host/data/ui/strings.json`
- Test: `core/tests/engine_test.cpp`

**Interfaces:**
- Consumes: `Engine::devamp` (Task 10).

- [ ] **Step 1: Write the failing test**

```cpp
TEST_CASE("a control cue with action devamp devamps its target") {
    // c2 is a control cue targeting c1
    c2.params = {{"action", "devamp"}};
    eng.trigger("c1", spectra::TriggerMode::direct);
    eng.trigger("c2", spectra::TriggerMode::direct);
    REQUIRE(fake_type.devamps == 1);
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `core\build\Debug\spectra-core-tests.exe "*action devamp*"`
Expected: FAIL — el contador sigue en 0 (la acción cae en la rama de `fade`).

- [ ] **Step 3: Write minimal implementation**

`engine.cpp`, junto a las otras acciones instantáneas:

```cpp
        else if (action == "devamp") devamp(cue.target);
```

`control_cue.cpp:13`:

```cpp
         {{"values", {"fade", "start", "stop", "pause", "resume", "devamp"}}}},
```

Añadir la string de la etiqueta en `strings.json` si el picker de acciones las traduce; si muestra el valor crudo, no hace falta.

- [ ] **Step 4: Run tests to verify they pass**

Run: `core\build\Debug\spectra-core-tests.exe`

- [ ] **Step 5: Commit**

```bash
git add core/src/engine.cpp host/src/control_cue.cpp host/data/ui/strings.json core/tests/engine_test.cpp
git commit -m "feat: devamp action on control cues"
```

---

### Task 12: Cue-types de audio y vídeo cablean el verbo y el progreso

**Files:**
- Modify: `host/src/audio_cue.cpp` — los overrides junto a `seek` (`:64`), y el cálculo de `pass` en `create_instance` (`:147`)
- Modify: `host/src/video_cue.cpp` (bloques equivalentes)
- Test: `host/tests/audio_cue_test.cpp`

**Interfaces:**
- Produces: `AudioCueInstance::devamp/vamping` delegando en `MediaPlayback`; `pass` (ventana de una pasada, argumento del constructor) recalculado según la región en `create_instance`.

- [ ] **Step 1: Write the failing test**

```cpp
TEST_CASE("audio instance exposes devamp and vamping") {
    // Build an audio cue with loop on and a region, start it through the type.
    REQUIRE(inst->vamping());
    inst->devamp();
    REQUIRE(!inst->vamping());
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `host\build\Debug\spectra-host-tests.exe "*exposes devamp*"`
Expected: FAIL de compilación.

- [ ] **Step 3: Write minimal implementation**

Junto a `seek` en `AudioCueInstance`:

```cpp
    void devamp() override { mp_.devamp(); }
    bool vamping() const override { return mp_.vamping(); }
```

Y en `create_instance` (`audio_cue.cpp:147`), tras la línea que calcula `pass`, sobrescribirla con la ventana de la región cuando la hay:

```cpp
    auto pass = effective_media_duration(base, p.rate, 1, p.media_in, p.media_out);   // one-pass window
    // With a loop region the steady-state pass is the region itself (the first
    // pass is longer because playback enters at the in-point; after a devamp the
    // window is the tail). Reporting the region is the state a vamping cue spends
    // its life in, and per-pass progress is best-effort for an indefinite loop.
    if (p.play_count == 0 && p.loop_start && p.loop_end && *p.loop_end > *p.loop_start)
        pass = *p.loop_end - *p.loop_start;
```

Replicar en `video_cue.cpp`.

- [ ] **Step 4: Run tests to verify they pass**

Run: `host\build\Debug\spectra-host-tests.exe`

- [ ] **Step 5: Commit**

```bash
git add host/src/audio_cue.cpp host/src/video_cue.cpp host/tests/audio_cue_test.cpp
git commit -m "feat(host): wire devamp and per-pass progress in media cue types"
```

---

### Task 13: `vamping` de core a UI, y comando de bridge

Cadena completa: el flag nace en el core (`LiveInfo`), viaja por el snapshot del bridge y el evento
`cue_devamped`, y aterriza en `store.js`. El bridge **no** ve `live->media` (solo recibe
`EngineSnapshot`, datos planos), así que el flag debe salir del core.

**Files:**
- Modify: `core/include/spectra/engine.h:28-32` (`struct LiveInfo`)
- Modify: `core/src/engine.cpp:945` (`Engine::snapshot`)
- Modify: `host/src/bridge_commands.cpp:134-139` (tras `resume_cue`)
- Modify: `host/src/bridge_snapshot.cpp:49-52` (array `live`)
- Modify: `host/data/ui/store.js:50` y el reductor de eventos (~línea 90)
- Test: `host/tests/bridge_test.cpp`, `core/tests/engine_test.cpp`

**Interfaces:**
- Consumes: `MediaPlayback::vamping()` (Task 8), `Engine::devamp` (Task 10).
- Produces: `LiveInfo::vamping`; comando `devamp_cue {cue_id}`; cada entrada del array `live` del
  snapshot JSON lleva `"vamping": bool`; `store.js` mapea `live[cue_id].vamping` y lo baja a
  `false` al recibir `cue_devamped`.

- [ ] **Step 1: Core — `LiveInfo` lleva el flag**

`engine.h:28-32`:

```cpp
struct LiveInfo {
    std::string cue_id;
    CueState state;
    bool paused;
    bool vamping{false};
};
```

`engine.cpp:945` (el brace-init gana un cuarto campo):

```cpp
            snap.live.push_back({l->cue_id, l->state, l->paused,
                                 l->media && l->media->vamping()});
```

Test en `engine_test.cpp` (reusa el fake type con flag `vamping` de la Task 10):

```cpp
TEST_CASE("snapshot reports a vamping instance") {
    eng.trigger("c1", spectra::TriggerMode::direct);   // fake type vamping == true
    auto snap = eng.snapshot();
    auto it = std::find_if(snap.live.begin(), snap.live.end(),
                           [](const auto& l){ return l.cue_id == "c1"; });
    REQUIRE(it != snap.live.end());
    REQUIRE(it->vamping);
}
```

- [ ] **Step 2: Bridge — comando y flag en el JSON**

En `bridge_commands.cpp`, tras `resume_cue`:

```cpp
        if (cmd == "devamp_cue") {
            std::string id = need_cue();
            if (id.empty()) return {false, "missing cue_id"};
            engine.devamp(id);
            return {true, {}};
        }
```

En `bridge_snapshot.cpp:50-52`, el push del array gana el campo:

```cpp
    for (const auto& l : snap.live)
        j["live"].push_back({{"cue_id", l.cue_id},
                             {"state", state_name(l.state)},
                             {"paused", l.paused},
                             {"vamping", l.vamping}});
```

Tests en `bridge_test.cpp`:

```cpp
TEST_CASE("devamp_cue reaches the engine") {
    auto r = handle_command("devamp_cue", {{"cue_id", "c1"}});
    REQUIRE(r.ok);
}
TEST_CASE("devamp_cue without a cue_id is rejected") {
    auto r = handle_command("devamp_cue", {});
    REQUIRE(!r.ok);
}
TEST_CASE("snapshot json carries vamping per live entry") {
    // start a looping cue c1 with a region, then:
    auto j = snapshot_json(engine, nullptr, nullptr);
    auto& arr = j["live"];
    auto it = std::find_if(arr.begin(), arr.end(),
                           [](const auto& e){ return e["cue_id"] == "c1"; });
    REQUIRE(it != arr.end());
    REQUIRE((*it)["vamping"] == true);
}
```

- [ ] **Step 3: Store — mapear y refrescar por evento**

`store.js:50`, la construcción del mapa `live` desde el snapshot:

```js
        live[l.cue_id] = { state: l.state, paused: l.paused,
                           vamping: !!l.vamping, progress: 0, position: 0 };
```

Y un caso nuevo en el reductor de eventos, junto a `cue_paused`/`cue_resumed`:

```js
        case "cue_devamped":
          if (live[ev.cue_id]) live[ev.cue_id] = { ...live[ev.cue_id], vamping: false };
          state = { ...state, live }; notify(); return;
```

- [ ] **Step 4: Run tests to verify they pass**

Run, por separado: `core\build\Debug\spectra-core-tests.exe`, `host\build\Debug\spectra-host-tests.exe`, `node --test host/data/ui/*.test.mjs`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/engine.h core/src/engine.cpp host/src/bridge_commands.cpp host/src/bridge_snapshot.cpp host/data/ui/store.js core/tests/engine_test.cpp host/tests/bridge_test.cpp
git commit -m "feat: propagate vamping from core snapshot to the UI store"
```

---

### Task 14: Handles de loop y sombreado en la onda

**Files:**
- Modify: `host/data/ui/waveform.js` (derivaciones, handles, render)
- Modify: `host/data/ui/styles.css`, `host/data/ui/strings.json`

**Interfaces:**
- Consumes: `params.loop_start_ms`, `params.loop_end_ms`, `params.media_out_ms`.

Los handles solo se pintan con `Loop` on (`cue.params.loop === true`).

- [ ] **Step 1: Derive the region**

Junto a las derivaciones de `inMs`/`outMs`:

```js
  const looping = !!(cue.params && cue.params.loop);
  const loopStartMs = (cue.params && cue.params.loop_start_ms != null)
    ? cue.params.loop_start_ms : inMs;
  const loopEndMs = (cue.params && cue.params.loop_end_ms != null)
    ? cue.params.loop_end_ms : outMs;
```

- [ ] **Step 2: Add the two handles**

```js
  const onLoopStart = (e) => drag(e, (dMs) => {
    const n = clampMs(loopStartMs + dMs, inMs, loopEndMs - 100);
    return { ...cue, params: { ...(cue.params || {}), loop_start_ms: Math.round(n) } };
  });
  const onLoopEnd = (e) => drag(e, (dMs) => {
    const n = clampMs(loopEndMs + dMs, loopStartMs + 100, outMs);
    return { ...cue, params: { ...(cue.params || {}), loop_end_ms: Math.round(n) } };
  });
```

- [ ] **Step 3: Render region and handles**

Dentro del `.wf-lane`, antes de los handles existentes:

```js
      ${looping && html`<span class="wf-loop-region"
        style=${`left:${pct(loopStartMs)};right:${100 - parseFloat(pct(loopEndMs))}%`}></span>`}
      ${looping && html`<span class="wf-handle wf-loopstart"
        style=${`left:${pct(loopStartMs)}`} onPointerDown=${onLoopStart}></span>`}
      ${looping && html`<span class="wf-handle wf-loopend"
        style=${`left:${pct(loopEndMs)}`} onPointerDown=${onLoopEnd}></span>`}
```

- [ ] **Step 4: Style**

En `styles.css`, junto a las reglas de `.wf-handle`:

```css
.wf-loop-region { position: absolute; top: 0; bottom: 0; background: rgba(120,180,255,.12);
                  pointer-events: none; }
.wf-handle.wf-loopstart, .wf-handle.wf-loopend { background: #78b4ff; }
```

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/waveform.js host/data/ui/styles.css host/data/ui/strings.json
git commit -m "feat(ui): loop region handles and shading on the waveform"
```

---

### Task 15: Botón de devamp en Active Cues

**Files:**
- Modify: `host/data/ui/sidebar.js` — **no existe `active_cues.js`**: la pestaña Active Cues se
  pinta en `sidebar.js` y `active_cues.mjs` es solo el módulo puro
- Modify: `host/data/ui/active_cues.mjs`, `host/data/ui/active_cues.test.mjs`
- Modify: `host/data/ui/strings.json`

**Interfaces:**
- Consumes: `live[cueId].vamping` (Task 13), comando `devamp_cue` (Task 13).
- Nota de forma: `flattenActive` devuelve filas `{ cue, depth, listId }` — la id de la cue es
  `row.cue.id`, no `row.id`.

- [ ] **Step 1: Carry the flag through the pure module**

En `active_cues.mjs`, `flattenActive` recibe `live` como mapa (`live[c.id]`). Añadir `vamping` a las
filas de lista (las de button set no vampean, quedan en `false`):

```js
      if (isLive) rows.push({ cue: c, depth, listId: undefined,
                              vamping: !!(live[c.id] && live[c.id].vamping) });
```

Test en `active_cues.test.mjs`:

```js
test("flattenActive carries the vamping flag", () => {
  const show = { lists: [{ id: "l1", cues: [{ id: "c1", children: [] }] }] };
  const rows = flattenActive(show, { c1: { vamping: true } });
  assert.equal(rows[0].vamping, true);
});
```

- [ ] **Step 2: Add the button to the row controls**

En `sidebar.js`, junto a los botones `⏸`/`▶`/`⏹` de la fila (que ya usan `row.cue.id`), con la misma
forma de `postCmd`:

```js
      ${row.vamping && html`<button class="ac-btn" title=${S.devamp}
        onClick=${() => postCmd("devamp_cue", { cue_id: row.cue.id })}>⤼</button>`}
```

- [ ] **Step 3: Run the UI tests**

Run: `node --test host/data/ui/*.test.mjs`
Expected: PASS.

- [ ] **Step 4: Commit**

```bash
git add host/data/ui/sidebar.js host/data/ui/active_cues.mjs host/data/ui/active_cues.test.mjs host/data/ui/strings.json
git commit -m "feat(ui): devamp button on vamping rows in Active Cues"
```

---

### Task 16: Sonda CDP y `dev_server`

**Files:**
- Modify: `host/tools/dev_server.py` (comando `devamp_cue`, flag `vamping`, params de loop en el fixture)
- Create: `tools/debug/probe_loop_devamp.py`

- [ ] **Step 1: Extend the dev server**

Reflejar `devamp_cue` (bajar el flag `vamping` de la entrada live del snapshot y emitir `show_edited`), y añadir `loop: true`, `loop_start_ms`, `loop_end_ms` a la cue de audio del fixture. `edit_cue` ya muta.

- [ ] **Step 2: Write the probe**

Partiendo de `tools/debug/probe_waveform.py` (arranca su propio dev_server y Chrome headless). Aserciones:
1. Con `Loop` on, la onda pinta `.wf-loopstart` y `.wf-loopend`; con `Loop` off no.
2. Arrastrar `.wf-loopstart` postea `edit_cue` con `loop_start_ms` en el rango esperado.
3. Arrastrar `.wf-loopend` postea `edit_cue` con `loop_end_ms`.
4. Arrastrar el handle de out postea `media_out_ms` y **no** `duration_ms`.
5. La fila de Active Cues de una cue con `vamping: true` muestra el botón; al pulsarlo se postea `devamp_cue` con su `cue_id`.
6. Sin errores en `Runtime.exceptionThrown`.

Recordatorio del precedente (sesión 55): los eventos sintéticos de arrastre deben despacharse en `document`, no en `window`.

- [ ] **Step 3: Run the probe in isolation**

Run: `python tools/debug/probe_loop_devamp.py`
Expected: PASS.

- [ ] **Step 4: Commit**

```bash
git add host/tools/dev_server.py tools/debug/probe_loop_devamp.py
git commit -m "test: CDP probe for loop points and devamp"
```

---

### Task 17: Verificación completa y despliegue

- [ ] **Step 1: Full offline suite**

Por separado:
```
core\build\Debug\spectra-core-tests.exe
host\build\Debug\spectra-host-tests.exe
node --test host/data/ui/*.test.mjs
python tools/debug/probe_loop_devamp.py
python tools/debug/probe_waveform.py
python tools/debug/probe_fade_curve.py
python tools/debug/probe_stereo_waveform.py
python tools/debug/probe_waveform_zoom.py
```
Expected: todo PASS.

- [ ] **Step 2: Build the plugin**

```
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```

- [ ] **Step 3: Deploy**

Cerrar OBS. Backup del dll instalado con sufijo de fecha. Copiar `spectra-obs.dll` y los archivos UI tocados (`waveform.js`, `sidebar.js`, `active_cues.mjs`, `styles.css`, `strings.json`) a `%ProgramData%\obs-studio\plugins\spectra-obs\`. Relanzar OBS.

- [ ] **Step 4: Smoke del usuario, en dos fases**

Parte A: que el out siga comportándose igual en shows existentes, y que ahora se respete en una cue en loop.
Parte B: región de loop, vamp indefinido, devamp por cue de control y por botón, cola hasta el out.

- [ ] **Step 5: Update state.md and commit**

---

## Notas de riesgo

- **Task 1 + Task 8 juntas cambian cómo termina toda cue de media con out.** La Task 1 quita la
  parada dura del engine (`engine.cpp:254`); a partir de ahí el out lo hace cumplir el chequeo de
  posición de `update()` (Task 8). Es decir, entre esas dos tasks el out-point deja de funcionar y
  no vuelve hasta la 8: el checkpoint de la parte A (Task 5) valida la migración y la lectura, pero
  el corte real en el out no está verde hasta la parte B. Tenerlo presente al revisar la Task 5.
- **Task 1 puede tocar shows reales.** La migración asume que `duration_ms` en una cue de media
  siempre era el out. Verificar con `test-show.spectra` antes de seguir.
- **Task 8 parte la guarda de `update()`.** Hoy es `if (paused_ || !handle_ || !vol_.active()) return;`;
  el vamp y el corte en out deben correr aunque no haya fade activo. Un error aquí congela el loop de
  forma silenciosa.
- **El flag `vamping` cruza cuatro capas** (core `LiveInfo` → snapshot JSON → `store.js` → fila de
  Active Cues) más el evento `cue_devamped` que lo refresca. Si el botón no desaparece tras el
  devamp, sospechar del reductor de eventos de `store.js`, no del snapshot.
- **`media_time()` es tiempo de archivo**, no de reproducción. Todos los puntos de este slice son
  absolutos; el único sitio donde se suma el in-point es `seek()` y el helper `seek_file()` NO lo
  suma (por eso existe aparte).
