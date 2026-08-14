# Example shows — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Ship `examples/shows/` with two committed `.spectra` fixtures — a guided tour of everything that works standalone, and a second show for the integrations that need something at the other end — generated from typed C++ so they cannot drift from the format.

**Architecture:** A generator (`host/tools/make_example_shows.cpp`) builds `spectra::Show` values with the core's typed structs and calls `save_show()`. Its output is committed. A test in `host/tests/` loads the committed files and asserts they still parse and resolve. Nothing here links OBS or Qt: `save_show`/`load_show` are core.

**Tech Stack:** C++17, CMake 3.28, Catch2 (amalgamated, in `core/third_party/catch2`), `spectra-core`.

Spec: `docs/superpowers/specs/2026-08-12-spectra-example-shows-design.md` (v3).

## Global Constraints

- **Ids are literal strings, never `new_id()`.** `Cue::make` mints random ids; regenerating must produce a **byte-identical** file when the content has not changed. Use `Cue c; c.id = "tour-audio-loop"; c.number = *CueNumber::parse("2"); c.type = "audio";` instead of `Cue::make`.
- **Media targets are absolute at build time, pointing inside `examples/shows/media/`.** `relativize_media` only rewrites when the relative path does not begin with `.` (`core/src/show_io.cpp:215`); a target outside the show folder silently keeps the generating machine's absolute path.
- **`examples/shows/media/` must exist with its four files before the generator runs.**
- **Generator and artifact are committed together.** After touching `make_example_shows.cpp`, regenerate and stage both; `git diff --exit-code examples/shows` must be clean before the commit, or the committed show no longer matches the code that claims to produce it.
- **No media on the Action Button's owned cue.** `save_show` (`show_io.cpp:490`), `load_show` (`:517-519`) and `autosave_show` (`:529`) walk `show.lists` only, so an owned cue's media is never relativised or resolved. The owned button in the tour is a `control` cue.
- **`control` cues reference cue *ids*, not numbers** (`core/src/engine.cpp:1042`).
- Only `volume` and `pan` are live automation targets (`host/src/audio_params.cpp:101-107`).
- **`params` is opaque to the core, so no test in this plan can validate its shape.** Every shape below was read off the consumer and is cited where it is used; a wrong key does not fail, it falls back to a default in silence. Verified for this plan: automation points are `[ms, value]` arrays in absolute milliseconds (`host/src/audio_params.cpp:70-72`); a control cue's fade length is `cue.duration_override`, not a param (`core/src/engine.cpp:431`), and `stop_target` defaults to **false** there (`:435`); `curve` accepts a bare shape string (`core/src/curve.cpp:50`); trigger and feedback transport bindings both key on `op` (`host/src/trigger_dispatch.cpp:21`, `host/src/feedback.cpp:28`); OSC args are `{"type","value"}` (`host/src/osc_message.cpp:39-49`); MIDI messages are `{"type","channel","number","value"}` (`host/src/midi_cue.cpp:24-27`); HTTP uses `destination`/`method`/`path`/`body` (`host/src/http_cue.cpp:26-28`); bus `routing.monitoring` is one of `none`/`monitor_only`/`monitor_and_output` (`host/src/bus_manager.cpp:16-20`). **Task 7 is the only step that can catch a wrong shape.**
- Comments and identifiers in code and commits are English; no product names other than Spectra's own.
- Every task ends with the host test suite green: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe`. Prepend `C:\Program Files\CMake\bin` to PATH; use absolute paths or explicit `-S`/`-B`.

## File Structure

| File | Responsibility |
|------|----------------|
| `examples/shows/media/{beep.wav,loop.wav,clip.mp4,still.png}` | Committed copy of the four media files, so the folder is self-contained |
| `host/tools/make_example_shows.cpp` | Builds both shows with typed structs and writes them with `save_show`; validates media exists |
| `host/CMakeLists.txt` | New `spectra-make-example-shows` target; `SPECTRA_EXAMPLE_SHOWS_DIR` on the test target; new test file in the list |
| `examples/shows/01-tour.spectra` | Generated artifact, committed |
| `examples/shows/02-integrations.spectra` | Generated artifact, committed |
| `host/tests/test_example_shows.cpp` | Loads the committed artifacts and guards them |
| `examples/shows/README.md` | How to use them, what the second show needs, three warnings |
| `.gitignore` | `examples/shows/*.autosave` |

---

### Task 1: Generator skeleton, CMake target, media copy

Produces the smallest end-to-end slice: media in place, a generator that emits a one-cue `01-tour.spectra`, and a test that loads it. Everything later grows inside this frame.

**Files:**
- Create: `examples/shows/media/` (4 files, copied)
- Create: `host/tools/make_example_shows.cpp`
- Create: `host/tests/test_example_shows.cpp`
- Modify: `host/CMakeLists.txt`
- Modify: `.gitignore`
- Generated + committed: `examples/shows/01-tour.spectra`

**Interfaces:**
- Consumes: `spectra::Show`, `spectra::Cue`, `spectra::CueNumber::parse`, `spectra::save_show`, `spectra::load_show` (`core/include/spectra/show.h`, `show_io.h`).
- Produces: for later tasks — `build_tour()` returning `spectra::Show`, `build_integrations()` returning `spectra::Show`, and helper `Cue audio_cue(std::string id, std::string number, std::string name, std::string file)` in `make_example_shows.cpp`.

- [ ] **Step 1: Copy the media**

```bash
cd "$(git rev-parse --show-toplevel)"
mkdir -p examples/shows/media
cp host/data/audio/beep.wav host/data/audio/loop.wav examples/shows/media/
cp host/data/video/clip.mp4 examples/shows/media/
cp host/data/image/still.png examples/shows/media/
ls -la examples/shows/media/
```

Expected: four files, 35324 / 88244 / 227561 / 4527 bytes.

- [ ] **Step 2: Ignore the autosave files**

Append to `.gitignore`:

```
# Opening an example show leaves an autosave next to it (show_io.cpp:524)
examples/shows/*.autosave
```

- [ ] **Step 3: Write the failing test**

Create `host/tests/test_example_shows.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
// Guards the generated example shows (examples/shows/). They are committed
// artifacts of host/tools/make_example_shows.cpp: if the format moves and they
// are not regenerated, this is what says so.
#include <catch2/catch_amalgamated.hpp>
#include <spectra/show_io.h>
#include <spectra_host/audio_params.h>

#include <filesystem>
#include <set>
#include <string>
#include <vector>

using namespace spectra::host;

#ifndef SPECTRA_EXAMPLE_SHOWS_DIR
#define SPECTRA_EXAMPLE_SHOWS_DIR ""
#endif

using namespace spectra;

namespace {
std::filesystem::path shows_dir() {
    return std::filesystem::path(SPECTRA_EXAMPLE_SHOWS_DIR);
}
}  // namespace

TEST_CASE("the tour show parses and its media resolves") {
    const auto path = shows_dir() / "01-tour.spectra";
    REQUIRE(std::filesystem::exists(path));

    auto res = load_show(path);
    REQUIRE(res.ok);
    REQUIRE(res.show.format_version == kShowFormatVersion);
    REQUIRE_FALSE(res.show.lists.empty());
    REQUIRE_FALSE(res.show.lists[0].cues.empty());

    // resolve_media only rewrites when the file is actually there, so an
    // existing absolute target is the proof that the relative path resolved.
    const Cue& first = res.show.lists[0].cues[0];
    REQUIRE(first.type == "audio");
    REQUIRE(std::filesystem::exists(first.target));
}
```

- [ ] **Step 4: Wire the test file and the shows dir into CMake**

In `host/CMakeLists.txt`, add to the `spectra-host-tests` source list, next to `tests/test_bundled_show.cpp`:

```cmake
    tests/test_example_shows.cpp
```

and extend the existing `target_compile_definitions` block:

```cmake
target_compile_definitions(spectra-host-tests PRIVATE
    SPECTRA_HOST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
    SPECTRA_EXAMPLE_SHOWS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../examples/shows")
```

- [ ] **Step 5: Run the test to verify it fails**

```bash
export PATH="/c/Program Files/CMake/bin:$PATH"
cd "$(git rev-parse --show-toplevel)"
cmake --build host/build --config Debug
./host/build/Debug/spectra-host-tests.exe "the tour show parses and its media resolves"
```

Expected: FAIL on `REQUIRE(std::filesystem::exists(path))` — the show has not been generated yet.

- [ ] **Step 6: Write the generator**

Create `host/tools/make_example_shows.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
// Writes examples/shows/*.spectra. The shows are generated, never hand-edited:
// a hand-written fixture can carry a value the parser degrades in silence (a
// group_mode that does not exist becomes none, and the cue then reads as an
// unknown cue-type), while a typed struct cannot compile that mistake.
//
// Ids are literal so regenerating unchanged content yields a byte-identical
// file. Run it by hand after changing the content or the show format, then
// commit its output.
#include <spectra/show.h>
#include <spectra/show_io.h>

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

namespace fs = std::filesystem;
using namespace spectra;

namespace {

fs::path g_dir;   // examples/shows

// Media lives next to the show and is addressed absolutely here: save_show
// relativises it on the way out, but only for paths under the show folder.
std::string media(const std::string& name) {
    fs::path p = g_dir / "media" / name;
    if (!fs::exists(p)) {
        std::cerr << "missing media: " << p.string() << "\n";
        std::exit(1);
    }
    return p.generic_string();
}

Cue make_cue(std::string id, const std::string& number, std::string name,
             std::string type) {
    Cue c;
    c.id = std::move(id);
    if (auto n = CueNumber::parse(number)) c.number = *n;
    c.name = std::move(name);
    c.type = std::move(type);
    c.params = nlohmann::json::object();
    return c;
}

Cue audio_cue(std::string id, const std::string& number, std::string name,
              const std::string& file) {
    Cue c = make_cue(std::move(id), number, std::move(name), "audio");
    c.target = media(file);
    c.params = {{"volume", 1.0}, {"loop", false}, {"play_count", 1}, {"rate", 1.0},
                {"sends", nlohmann::json::array({{{"bus", kMainBusId}, {"level", 1.0}}})}};
    return c;
}

Show build_tour() {
    Show s;
    s.name = "Spectra tour";

    Bus main = Bus::main();
    s.buses.push_back(main);

    CueList list;
    list.id = "tour-list-main";
    list.name = "Tour";
    list.cues.push_back(
        audio_cue("tour-audio-plain", "1", "GO: plain audio, no fades", "beep.wav"));
    s.lists.push_back(std::move(list));
    s.active_list_id = "tour-list-main";
    return s;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: make_example_shows <examples/shows dir>\n";
        return 2;
    }
    g_dir = fs::path(argv[1]);
    if (!fs::exists(g_dir)) {
        std::cerr << "no such directory: " << g_dir.string() << "\n";
        return 2;
    }

    if (!save_show(build_tour(), g_dir / "01-tour.spectra")) {
        std::cerr << "failed to write 01-tour.spectra\n";
        return 1;
    }
    std::cout << "wrote 01-tour.spectra\n";
    return 0;
}
```

- [ ] **Step 7: Add the generator target to CMake**

Append to `host/CMakeLists.txt`, after the test target block:

```cmake
# Generator for the committed example shows (examples/shows). Core only: no OBS,
# no Qt. Run by hand after changing the show content or the file format, then
# commit its output.
add_executable(spectra-make-example-shows tools/make_example_shows.cpp)
target_link_libraries(spectra-make-example-shows PRIVATE spectra-core)
target_include_directories(spectra-make-example-shows PRIVATE include)
```

- [ ] **Step 8: Build and run the generator**

```bash
export PATH="/c/Program Files/CMake/bin:$PATH"
cd "$(git rev-parse --show-toplevel)"
cmake -S host -B host/build
cmake --build host/build --config Debug --target spectra-make-example-shows
./host/build/Debug/spectra-make-example-shows.exe "examples/shows"
```

Expected: `wrote 01-tour.spectra`.

- [ ] **Step 9: Check the generated file says what it should**

```bash
cd "$(git rev-parse --show-toplevel)"
grep -o '"format_version":[0-9]*' examples/shows/01-tour.spectra
grep -o '"target":"[^"]*"' examples/shows/01-tour.spectra
```

Expected: `"format_version":3` and `"target":"media/beep.wav"` — relative, not the absolute build path. An absolute path here means the media was not under the show folder.

- [ ] **Step 10: Verify regeneration is byte-stable**

```bash
cd "$(git rev-parse --show-toplevel)"
sha256sum examples/shows/01-tour.spectra
./host/build/Debug/spectra-make-example-shows.exe "examples/shows"
sha256sum examples/shows/01-tour.spectra
```

Expected: identical hashes. A difference means an id is being minted at random.

- [ ] **Step 11: Run the test to verify it passes**

```bash
cmake --build host/build --config Debug
./host/build/Debug/spectra-host-tests.exe "the tour show parses and its media resolves"
```

Expected: PASS.

- [ ] **Step 12: Run the whole suite**

```bash
./host/build/Debug/spectra-host-tests.exe
```

Expected: all tests pass; the count is one test case above the previous baseline.

- [ ] **Step 13: Commit**

```bash
git add examples/shows host/tools/make_example_shows.cpp host/tests/test_example_shows.cpp host/CMakeLists.txt .gitignore
git commit -m "feat(examples): generated example show, with its generator and guard"
```

---

### Task 2: Playback, timing, fades, loop and automation

**Files:**
- Modify: `host/tools/make_example_shows.cpp` (`build_tour`)
- Modify: `host/tests/test_example_shows.cpp`
- Regenerate + commit: `examples/shows/01-tour.spectra`

**Interfaces:**
- Consumes: `make_cue`, `audio_cue`, `media` from Task 1.
- Produces: cue ids `tour-audio-fade`, `tour-audio-loop`, `tour-video-geom`, `tour-image-hold`, used as `control` targets in Task 3.

- [ ] **Step 1: Write the failing test**

Add to `host/tests/test_example_shows.cpp`:

```cpp
TEST_CASE("the tour covers playback, timing, fades, loop and automation") {
    auto res = load_show(shows_dir() / "01-tour.spectra");
    REQUIRE(res.ok);
    const auto& cues = res.show.lists[0].cues;

    auto by_id = [&](const std::string& id) -> const Cue* {
        for (const Cue& c : cues)
            if (c.id == id) return &c;
        return nullptr;
    };

    const Cue* fade = by_id("tour-audio-fade");
    REQUIRE(fade != nullptr);
    REQUIRE(fade->fade_in.has_value());
    REQUIRE(fade->fade_out.has_value());
    REQUIRE(fade->fade_in->duration.count() == 2000);
    REQUIRE(fade->fade_in->curve.shape == Curve::Shape::s_curve);

    const Cue* loop = by_id("tour-audio-loop");
    REQUIRE(loop != nullptr);
    REQUIRE(loop->params.value("loop", false));
    REQUIRE(loop->params.value("loop_count", 0) == 3);
    REQUIRE(loop->params.contains("loop_start_ms"));
    REQUIRE(loop->params.contains("loop_end_ms"));
    // Both automation lanes, the only two the host can drive. Asserted through
    // the real parser, not by counting entries in the file: points are opaque
    // to the core, so a lane written in the wrong shape would still be present
    // and still be empty. audio_params_from_cue is what the cue itself uses.
    AudioParams p = audio_params_from_cue(*loop);
    REQUIRE(p.automation.size() == 2);
    for (const auto& lane : p.automation) {
        REQUIRE((lane.target == "volume" || lane.target == "pan"));
        REQUIRE(lane.points.size() == 2);
    }
    REQUIRE(p.loop_start.has_value());
    REQUIRE(p.loop_end.has_value());
    REQUIRE(p.media_out.has_value());

    const Cue* vid = by_id("tour-video-geom");
    REQUIRE(vid != nullptr);
    REQUIRE(vid->type == "video");
    REQUIRE(vid->params.contains("corners"));          // warp
    REQUIRE(vid->params["corners"].size() == 4);
    REQUIRE(vid->params.value("anchor", "") == "center");

    const Cue* img = by_id("tour-image-hold");
    REQUIRE(img != nullptr);
    REQUIRE(img->duration_override.has_value());

    // Timing: one cue waits before, one waits after and follows on.
    bool has_pre = false, has_follow = false;
    for (const Cue& c : cues) {
        if (c.pre_wait.count() > 0) has_pre = true;
        if (c.next_action == NextAction::trigger_after_end) has_follow = true;
    }
    REQUIRE(has_pre);
    REQUIRE(has_follow);

    for (const Cue& c : cues)
        if (c.type == "audio" || c.type == "video" || c.type == "image")
            REQUIRE(std::filesystem::exists(c.target));
}
```

- [ ] **Step 2: Run it to verify it fails**

```bash
./host/build/Debug/spectra-host-tests.exe "the tour covers playback, timing, fades, loop and automation"
```

Expected: FAIL — `by_id("tour-audio-fade")` is null.

- [ ] **Step 3: Add the cues to the generator**

In `make_example_shows.cpp`, add helpers above `build_tour` and the cues inside it:

```cpp
FadeSpec fade(long long ms, Curve::Shape shape) {
    FadeSpec f;
    f.duration = Ms{ms};
    f.curve.shape = shape;
    return f;
}

// An automation point is [milliseconds, value] — an array, and absolute time,
// not a normalised position (host/src/audio_params.cpp:70-72). An object here
// is skipped without a word, leaving a lane that exists in the file and does
// nothing, which no test in this plan would catch.
nlohmann::json point(long long ms, double v) {
    return nlohmann::json::array({ms, v});
}
```

Inside `build_tour`, after the first cue:

```cpp
    Cue fades = audio_cue("tour-audio-fade", "2",
                          "GO: 2 s fade in, 1 s fade out (s-curve / ease-out)",
                          "loop.wav");
    fades.fade_in = fade(2000, Curve::Shape::s_curve);
    fades.fade_out = fade(1000, Curve::Shape::ease_out);
    fades.pre_wait = Ms{500};
    list.cues.push_back(std::move(fades));

    Cue loop = audio_cue("tour-audio-loop", "3",
                         "GO: loops its middle 3 times, then plays out (devamp)",
                         "loop.wav");
    loop.params["loop"] = true;
    loop.params["loop_count"] = 3;
    loop.params["loop_start_ms"] = 500;
    loop.params["loop_end_ms"] = 2000;
    loop.params["media_in_ms"] = 100;
    loop.params["media_out_ms"] = 3000;
    loop.params["rate"] = 1.0;
    // volume and pan are the only live automation targets
    // (host/src/audio_params.cpp:101-107).
    loop.params["automation"] = nlohmann::json::array({
        {{"target", "volume"},
         {"points", nlohmann::json::array({point(0, 0.4), point(3000, 1.0)})}},
        {{"target", "pan"},
         {"points", nlohmann::json::array({point(0, -1.0), point(3000, 1.0)})}},
    });
    list.cues.push_back(std::move(loop));

    Cue vid = make_cue("tour-video-geom", "4",
                       "GO: video at half size, top-left, warped", "video");
    vid.target = media("clip.mp4");
    vid.params = {
        {"volume", 1.0}, {"loop", false}, {"play_count", 1}, {"rate", 1.0},
        {"sends", nlohmann::json::array({{{"bus", kMainBusId}, {"level", 1.0}}})},
        {"x", 120}, {"y", 80}, {"scale", 0.5}, {"rotation", 0.0},
        {"opacity", 0.9}, {"anchor", "center"}, {"fill", "fit"},
        // Corner-pin: bottom edge pulled in, so the warp is obvious on screen.
        {"corners", nlohmann::json::array({
            nlohmann::json::array({0.0, 0.0}), nlohmann::json::array({1.0, 0.0}),
            nlohmann::json::array({0.85, 1.0}), nlohmann::json::array({0.15, 1.0})})},
    };
    vid.next_action = NextAction::trigger_after_end;   // follows straight on
    list.cues.push_back(std::move(vid));

    Cue img = make_cue("tour-image-hold", "5",
                       "auto-follows: still image held for 5 s", "image");
    img.target = media("still.png");
    img.duration_override = Ms{5000};
    img.post_wait = Ms{500};
    img.params = {{"scale", 0.5}, {"opacity", 1.0},
                  {"anchor", "center"}, {"fill", "fit"}};
    list.cues.push_back(std::move(img));
```

- [ ] **Step 4: Regenerate and run the test**

```bash
cmake --build host/build --config Debug --target spectra-make-example-shows
./host/build/Debug/spectra-make-example-shows.exe "examples/shows"
cmake --build host/build --config Debug
./host/build/Debug/spectra-host-tests.exe "the tour covers playback, timing, fades, loop and automation"
```

Expected: PASS.

- [ ] **Step 5: Confirm every media path stayed relative**

```bash
grep -o '"target":"[^"]*"' examples/shows/01-tour.spectra | sort -u
```

Expected: only `media/...` paths. Any absolute path is a bug in this task.

- [ ] **Step 6: Run the whole suite and commit**

```bash
./host/build/Debug/spectra-host-tests.exe
git add examples/shows/01-tour.spectra host/tools/make_example_shows.cpp host/tests/test_example_shows.cpp
git commit -m "feat(examples): tour covers playback, timing, fades, loop and automation"
```

---

### Task 3: Groups, control cues, retrigger, choke, colour, disarmed

**Files:**
- Modify: `host/tools/make_example_shows.cpp` (`build_tour`)
- Modify: `host/tests/test_example_shows.cpp`
- Regenerate + commit: `examples/shows/01-tour.spectra`

**Interfaces:**
- Consumes: cue ids from Task 2 as `control` targets.
- Produces: cue id `tour-control-stop`, referenced by the `cue_ref` button in Task 4.

- [ ] **Step 1: Write the failing test**

```cpp
TEST_CASE("the tour covers groups, control cues and per-cue policies") {
    auto res = load_show(shows_dir() / "01-tour.spectra");
    REQUIRE(res.ok);
    const auto& cues = res.show.lists[0].cues;

    std::vector<GroupMode> modes;
    bool playlist_flags = false;
    for (const Cue& c : cues) {
        if (c.group_mode != GroupMode::none) {
            modes.push_back(c.group_mode);
            REQUIRE_FALSE(c.children.empty());
            if (c.playlist_repeat && c.playlist_shuffle) playlist_flags = true;
        }
    }
    // All four group modes appear.
    REQUIRE(modes.size() == 4);
    REQUIRE(playlist_flags);

    // Every control cue points at a cue that exists in this show. This is the
    // check that would catch a hand-edited id; the engine uses the same rule
    // (core/src/engine.cpp:1042).
    int control_cues = 0;
    for (const Cue& c : cues) {
        if (c.type != "control") continue;
        ++control_cues;
        REQUIRE(res.show.find_cue(c.target) != nullptr);
    }
    REQUIRE(control_cues >= 2);

    bool has_new_instance = false, has_ignore = false, has_disarmed = false;
    bool has_colour = false, has_choke = false;
    for (const Cue& c : cues) {
        if (c.retrigger == RetriggerPolicy::new_instance) has_new_instance = true;
        if (c.retrigger == RetriggerPolicy::ignore) has_ignore = true;
        if (!c.armed) has_disarmed = true;
        if (c.color != 0) has_colour = true;
        if (c.choke_group > 0) has_choke = true;
    }
    REQUIRE(has_new_instance);
    REQUIRE(has_ignore);
    REQUIRE(has_disarmed);
    REQUIRE(has_colour);
    REQUIRE(has_choke);
}
```

- [ ] **Step 2: Run it to verify it fails**

```bash
./host/build/Debug/spectra-host-tests.exe "the tour covers groups, control cues and per-cue policies"
```

Expected: FAIL — `modes.size() == 4` fails with 0.

- [ ] **Step 3: Add the cues to the generator**

Inside `build_tour`, after the Task 2 cues:

```cpp
    auto group = [&](const std::string& id, const std::string& number,
                     const std::string& name, GroupMode mode) {
        Cue g = make_cue(id, number, name, "group");
        g.group_mode = mode;   // a typed enum: an invented mode cannot compile
        return g;
    };

    Cue timeline = group("tour-group-timeline", "6",
                         "GO: timeline group, children on their own offsets",
                         GroupMode::timeline);
    timeline.children.push_back(
        audio_cue("tour-group-timeline-a", "6.1", "starts now", "beep.wav"));
    Cue late = audio_cue("tour-group-timeline-b", "6.2", "starts 1 s in", "beep.wav");
    late.pre_wait = Ms{1000};
    timeline.children.push_back(std::move(late));
    list.cues.push_back(std::move(timeline));

    Cue first_enter = group("tour-group-enter", "7",
                            "GO: group ends when the FIRST child ends",
                            GroupMode::start_first_enter);
    first_enter.children.push_back(
        audio_cue("tour-group-enter-a", "7.1", "short", "beep.wav"));
    first_enter.children.push_back(
        audio_cue("tour-group-enter-b", "7.2", "long", "loop.wav"));
    list.cues.push_back(std::move(first_enter));

    Cue first_exit = group("tour-group-exit", "8",
                           "GO: group ends when the LAST child ends",
                           GroupMode::start_first_exit);
    first_exit.children.push_back(
        audio_cue("tour-group-exit-a", "8.1", "short", "beep.wav"));
    first_exit.children.push_back(
        audio_cue("tour-group-exit-b", "8.2", "long", "loop.wav"));
    list.cues.push_back(std::move(first_exit));

    Cue playlist = group("tour-group-playlist", "9",
                         "GO: playlist, shuffled and repeating — GO again to stop",
                         GroupMode::playlist);
    playlist.playlist_repeat = true;
    playlist.playlist_shuffle = true;
    playlist.children.push_back(
        audio_cue("tour-group-playlist-a", "9.1", "one", "beep.wav"));
    playlist.children.push_back(
        audio_cue("tour-group-playlist-b", "9.2", "two", "loop.wav"));
    list.cues.push_back(std::move(playlist));

    // Choke: two cues in group 1, so firing the second cuts the first.
    Cue choke_a = audio_cue("tour-choke-a", "10",
                            "GO: choke group 1 — then fire 11 and hear this cut",
                            "loop.wav");
    choke_a.choke_group = 1;
    choke_a.color = 0xE0533A;
    list.cues.push_back(std::move(choke_a));

    Cue choke_b = audio_cue("tour-choke-b", "11",
                            "GO: same choke group, cuts 10", "beep.wav");
    choke_b.choke_group = 1;
    choke_b.color = 0xE0533A;
    list.cues.push_back(std::move(choke_b));

    Cue stacked = audio_cue("tour-retrigger-new", "12",
                            "GO twice: stacks a second voice (new_instance)",
                            "beep.wav");
    stacked.retrigger = RetriggerPolicy::new_instance;
    list.cues.push_back(std::move(stacked));

    Cue once = audio_cue("tour-retrigger-ignore", "13",
                         "GO twice: the second press does nothing (ignore)",
                         "loop.wav");
    once.retrigger = RetriggerPolicy::ignore;
    list.cues.push_back(std::move(once));

    Cue disarmed = audio_cue("tour-disarmed", "14",
                             "GO: nothing happens, this cue is disarmed",
                             "beep.wav");
    disarmed.armed = false;
    list.cues.push_back(std::move(disarmed));

    auto control = [&](const std::string& id, const std::string& number,
                       const std::string& name, const std::string& target,
                       const std::string& action, nlohmann::json extra) {
        Cue c = make_cue(id, number, name, "control");
        c.target = target;           // a cue id, not a number (engine.cpp:1042)
        c.params = {{"target_cue", target}, {"action", action}};
        for (auto& [k, v] : extra.items()) c.params[k] = v;
        return c;
    };

    // The fade length is the cue's own duration, NOT a "fade_time" param:
    // begin_control reads cue.duration_override (core/src/engine.cpp:431), and
    // the inspector's "Fade time" field edits that same value. Writing
    // fade_time into params would leave the fade at 0 ms — an instant jump,
    // while this cue's name promises three seconds.
    // stop_target also has to be explicit: the engine defaults it to false
    // (engine.cpp:435), even though default_params() offers true for new cues.
    Cue fade_cue = control("tour-control-fade", "15",
                           "GO: fades cue 3 down to silence over 3 s, then stops it",
                           "tour-audio-loop", "fade",
                           {{"to", 0.0}, {"param", "volume"},
                            {"curve", "ease_out"}, {"stop_target", true}});
    fade_cue.duration_override = Ms{3000};
    list.cues.push_back(std::move(fade_cue));
    list.cues.push_back(control("tour-control-stop", "16", "GO: stops cue 3",
                                "tour-audio-loop", "stop", nlohmann::json::object()));
    list.cues.push_back(control("tour-control-devamp", "17",
                                "GO: cue 3 leaves its loop and plays out",
                                "tour-audio-loop", "devamp", nlohmann::json::object()));
```

- [ ] **Step 4: Regenerate, test, commit**

```bash
cmake --build host/build --config Debug --target spectra-make-example-shows
./host/build/Debug/spectra-make-example-shows.exe "examples/shows"
cmake --build host/build --config Debug
./host/build/Debug/spectra-host-tests.exe
git add examples/shows/01-tour.spectra host/tools/make_example_shows.cpp host/tests/test_example_shows.cpp
git commit -m "feat(examples): tour covers groups, control cues and per-cue policies"
```

Expected: whole suite green.

---

### Task 4: Buses, sends, Action Buttons and a second list

**Files:**
- Modify: `host/tools/make_example_shows.cpp` (`build_tour`)
- Modify: `host/tests/test_example_shows.cpp`
- Regenerate + commit: `examples/shows/01-tour.spectra`

**Interfaces:**
- Consumes: `tour-control-stop` from Task 3, referenced by `cue_ref`.
- Produces: nothing later tasks depend on.

- [ ] **Step 1: Write the failing test**

```cpp
TEST_CASE("the tour covers buses, sends, buttons and a second list") {
    auto res = load_show(shows_dir() / "01-tour.spectra");
    REQUIRE(res.ok);

    // Three buses, and the monitor one carries routing or it does nothing
    // (host/src/bus_manager.cpp:50-55).
    REQUIRE(res.show.buses.size() == 3);
    const Bus* monitor = nullptr;
    for (const Bus& b : res.show.buses)
        if (b.name == "Monitor") monitor = &b;
    REQUIRE(monitor != nullptr);
    REQUIRE(monitor->routing.contains("monitoring"));

    // Every send names a bus that exists.
    bool multi_send = false;
    res.show.for_each_cue([&](const Cue& c) {
        auto it = c.params.find("sends");
        if (it == c.params.end() || !it->is_array()) return;
        if (it->size() > 1) multi_send = true;
        for (const auto& s : *it) {
            const std::string bus = s.value("bus", std::string());
            REQUIRE(res.show.find_bus(bus) != nullptr);
        }
    });
    REQUIRE(multi_send);

    REQUIRE(res.show.lists.size() == 2);
    REQUIRE_FALSE(res.show.active_list_id.empty());

    REQUIRE(res.show.button_sets.size() == 1);
    const ButtonSet& set = res.show.button_sets[0];
    REQUIRE(res.show.active_set_id == set.id);
    REQUIRE(set.layout.size() == 2);

    const ButtonSlot* owned = nullptr;
    const ButtonSlot* ref = nullptr;
    for (const ButtonSlot& s : set.layout) {
        if (s.cue.has_value()) owned = &s;
        if (!s.cue_ref.empty()) ref = &s;
    }
    REQUIRE(owned != nullptr);
    REQUIRE(ref != nullptr);
    REQUIRE_FALSE(owned->key.empty());
    REQUIRE_FALSE(ref->key.empty());
    // The owned cue carries no media on purpose: save_show and load_show walk
    // show.lists only, so an owned media path would be absolute and would not
    // resolve on another machine.
    REQUIRE(owned->cue->type == "control");
    REQUIRE(owned->cue->target.empty() == false);
    REQUIRE(res.show.find_cue(ref->cue_ref) != nullptr);
}
```

- [ ] **Step 2: Run it to verify it fails**

```bash
./host/build/Debug/spectra-host-tests.exe "the tour covers buses, sends, buttons and a second list"
```

Expected: FAIL — `res.show.buses.size() == 3` fails with 1.

- [ ] **Step 3: Add buses, a multi-bus send, the second list and the button set**

In `build_tour`, replace the single-bus setup with:

```cpp
    Bus fx;
    fx.id = "tour-bus-fx";
    fx.name = "FX";
    fx.volume = 0.8;
    s.buses.push_back(fx);

    Bus monitor;
    monitor.id = "tour-bus-monitor";
    monitor.name = "Monitor";
    monitor.balance = -0.5;                       // audibly off-centre
    monitor.routing = {{"monitoring", "monitor_only"}, {"tracks", 2}};
    s.buses.push_back(monitor);
```

and, before `s.lists.push_back(std::move(list));`, add a cue that feeds all three:

```cpp
    Cue sends = audio_cue("tour-sends", "18",
                          "GO: to Main at unity, FX at -6 dB, Monitor at -12 dB",
                          "loop.wav");
    sends.params["sends"] = nlohmann::json::array({
        {{"bus", kMainBusId}, {"level", 1.0}},
        {{"bus", "tour-bus-fx"}, {"level", 0.5}},
        {{"bus", "tour-bus-monitor"}, {"level", 0.25}},
    });
    list.cues.push_back(std::move(sends));
```

After the first list is pushed:

```cpp
    CueList spare;
    spare.id = "tour-list-spare";
    spare.name = "Second list";
    spare.cues.push_back(
        audio_cue("tour-spare-audio", "1", "a cue in the other list", "beep.wav"));
    s.lists.push_back(std::move(spare));

    ButtonSet set;
    set.id = "tour-set";
    set.name = "Tour buttons";
    set.rows = 4;
    set.cols = 6;
    set.pages = 1;

    ButtonSlot owned;
    owned.page = 0;
    owned.row = 0;
    owned.col = 0;
    owned.key = "q";
    // control, so the button owns no media: an owned media path is never
    // relativised (show_io.cpp:490) and would break on another machine.
    Cue panic = make_cue("tour-button-owned", "19", "Button: stop cue 3",
                         "control");
    panic.target = "tour-audio-loop";
    panic.params = {{"target_cue", "tour-audio-loop"}, {"action", "stop"}};
    owned.cue = std::move(panic);
    set.layout.push_back(std::move(owned));

    ButtonSlot ref;
    ref.page = 0;
    ref.row = 0;
    ref.col = 1;
    ref.key = "w";
    ref.cue_ref = "tour-control-stop";
    set.layout.push_back(std::move(ref));

    s.button_sets.push_back(std::move(set));
    s.active_set_id = "tour-set";
```

- [ ] **Step 4: Regenerate, test, commit**

```bash
cmake --build host/build --config Debug --target spectra-make-example-shows
./host/build/Debug/spectra-make-example-shows.exe "examples/shows"
cmake --build host/build --config Debug
./host/build/Debug/spectra-host-tests.exe
git add examples/shows/01-tour.spectra host/tools/make_example_shows.cpp host/tests/test_example_shows.cpp
git commit -m "feat(examples): tour covers buses, sends, buttons and a second list"
```

Expected: whole suite green.

---

### Task 5: The integrations show and the type-coverage guard

**Files:**
- Modify: `host/tools/make_example_shows.cpp` (add `build_integrations`, call it from `main`)
- Modify: `host/tests/test_example_shows.cpp`
- Generate + commit: `examples/shows/02-integrations.spectra`

**Interfaces:**
- Consumes: `make_cue` from Task 1.
- Produces: nothing later tasks depend on.

- [ ] **Step 1: Write the failing test**

```cpp
TEST_CASE("the integrations show names destinations that exist in it") {
    const auto path = shows_dir() / "02-integrations.spectra";
    REQUIRE(std::filesystem::exists(path));

    auto res = load_show(path);
    REQUIRE(res.ok);
    REQUIRE(res.show.format_version == kShowFormatVersion);

    int osc = 0, midi = 0, http = 0, obs = 0;
    res.show.for_each_cue([&](const Cue& c) {
        const std::string dest = c.params.value("destination", std::string());
        if (c.type == "osc") {
            ++osc;
            REQUIRE(res.show.find_osc_destination(dest) != nullptr);
        } else if (c.type == "midi") {
            ++midi;
            REQUIRE(res.show.find_midi_destination(dest) != nullptr);
        } else if (c.type == "http") {
            ++http;
            REQUIRE(res.show.find_http_destination(dest) != nullptr);
        } else if (c.type == "obs") {
            ++obs;
            REQUIRE(c.params.contains("action"));
        }
    });
    REQUIRE(osc >= 1);
    REQUIRE(midi >= 1);
    REQUIRE(http >= 1);
    REQUIRE(obs >= 1);

    REQUIRE_FALSE(res.show.triggers.empty());
    REQUIRE_FALSE(res.show.feedback.empty());
    // Feedback drives a MIDI destination that has to exist.
    for (const FeedbackBinding& f : res.show.feedback)
        REQUIRE(res.show.find_midi_destination(f.output.destination) != nullptr);
}

TEST_CASE("every cue type registered by the plugin appears in an example show") {
    // A reminder, not a proof: the registry is built in plugin_main.cpp with the
    // OBS backend, and this test does not link OBS, so the list is by hand.
    // Keep it in step with host/src/plugin_main.cpp:199-216.
    const std::vector<std::string> expected = {
        "audio", "video", "image", "control", "obs", "osc", "midi", "http"};

    std::set<std::string> seen;
    for (const char* file : {"01-tour.spectra", "02-integrations.spectra"}) {
        auto res = load_show(shows_dir() / file);
        REQUIRE(res.ok);
        res.show.for_each_cue([&](const Cue& c) { seen.insert(c.type); });
    }
    seen.insert("group");   // groups carry group_mode, not a registered type

    for (const std::string& t : expected) {
        INFO("cue type missing from both example shows: " << t);
        REQUIRE(seen.count(t) == 1);
    }
}
```

The includes this needs (`<set>`, `<string>`, `<vector>`, `spectra_host/audio_params.h`)
were added to the test file in Task 1.

- [ ] **Step 2: Run it to verify it fails**

```bash
./host/build/Debug/spectra-host-tests.exe "the integrations show names destinations that exist in it"
```

Expected: FAIL — the file does not exist.

- [ ] **Step 3: Write `build_integrations`**

Add to `make_example_shows.cpp`, above `main`:

```cpp
Show build_integrations() {
    Show s;
    s.name = "Spectra integrations";
    s.buses.push_back(Bus::main());

    OscDestination osc;
    osc.id = "int-osc-local";
    osc.name = "Local OSC receiver";
    osc.host = "127.0.0.1";
    osc.port = 9000;
    s.osc_destinations.push_back(osc);

    HttpDestination http;
    http.id = "int-http-local";
    http.name = "Local HTTP receiver";
    http.base_url = "http://127.0.0.1:8080";
    http.headers.push_back(HttpHeader{"X-Spectra-Example", "1"});
    s.http_destinations.push_back(http);

    MidiDestination midi;
    midi.id = "int-midi-loop";
    midi.name = "loopMIDI";
    midi.port_name = "loopMIDI Port";
    s.midi_destinations.push_back(midi);

    CueList list;
    list.id = "int-list-main";
    list.name = "Integrations";

    Cue osc_cue = make_cue("int-osc-cue", "1",
                           "GO: sends /spectra/example 1 to 127.0.0.1:9000", "osc");
    osc_cue.params = {{"destination", "int-osc-local"},
                      {"address", "/spectra/example"},
                      {"args", nlohmann::json::array({{{"type", "i"}, {"value", 1}}})}};
    list.cues.push_back(std::move(osc_cue));

    Cue http_cue = make_cue("int-http-cue", "2",
                            "GO: POSTs to 127.0.0.1:8080/example", "http");
    http_cue.params = {{"destination", "int-http-local"},
                       {"method", "POST"},
                       {"path", "/example"},
                       {"body", "{\"from\":\"spectra\"}"}};
    list.cues.push_back(std::move(http_cue));

    Cue midi_cue = make_cue("int-midi-cue", "3",
                            "GO: note on, channel 1, note 60", "midi");
    midi_cue.params = {{"destination", "int-midi-loop"},
                       {"messages", nlohmann::json::array({
                           {{"type", "note_on"}, {"channel", 1},
                            {"number", 60}, {"value", 127}}})}};
    list.cues.push_back(std::move(midi_cue));

    Cue obs_cue = make_cue("int-obs-cue", "4",
                           "GO: switches to a scene called Spectra Example", "obs");
    obs_cue.params = {{"action", "set_scene"}, {"scene", "Spectra Example"}};
    list.cues.push_back(std::move(obs_cue));

    s.lists.push_back(std::move(list));
    s.active_list_id = "int-list-main";

    TriggerBinding trig;
    trig.id = "int-trigger-note";
    trig.source.kind = "midi_note";
    trig.source.channel = 1;
    trig.source.number = 36;
    // The key is "op", not "command" (host/src/trigger_dispatch.cpp:21). A wrong
    // key here falls back to the default silently, so the binding would appear
    // to work for the wrong reason.
    trig.action.kind = "transport";
    trig.action.params = {{"op", "go"}};
    s.triggers.push_back(std::move(trig));

    FeedbackBinding fb;
    fb.id = "int-feedback-go";
    // Also "op" here (host/src/feedback.cpp:28): "pause" lights the LED while
    // the transport is paused, "resume"/"play" while it is running.
    fb.state.kind = "transport";
    fb.state.params = {{"op", "pause"}};
    fb.output.destination = "int-midi-loop";
    fb.output.type = "note_on";
    fb.output.channel = 1;
    fb.output.number = 40;
    fb.output.on_value = 127;
    fb.output.off_value = 0;
    s.feedback.push_back(std::move(fb));

    return s;
}
```

In `main`, after writing the tour:

```cpp
    if (!save_show(build_integrations(), g_dir / "02-integrations.spectra")) {
        std::cerr << "failed to write 02-integrations.spectra\n";
        return 1;
    }
    std::cout << "wrote 02-integrations.spectra\n";
```

- [ ] **Step 4: Regenerate and run the two new tests**

```bash
cmake --build host/build --config Debug --target spectra-make-example-shows
./host/build/Debug/spectra-make-example-shows.exe "examples/shows"
cmake --build host/build --config Debug
./host/build/Debug/spectra-host-tests.exe "the integrations show names destinations that exist in it"
./host/build/Debug/spectra-host-tests.exe "every cue type registered by the plugin appears in an example show"
```

Expected: both PASS.

- [ ] **Step 5: Prove the coverage test can fail**

Temporarily add `"nonexistent"` to `expected` in the coverage test, rebuild, run it, and confirm it FAILS naming that type. Then remove it. A test that has never been seen failing is not evidence.

- [ ] **Step 6: Run the whole suite and commit**

```bash
./host/build/Debug/spectra-host-tests.exe
git add examples/shows/02-integrations.spectra host/tools/make_example_shows.cpp host/tests/test_example_shows.cpp
git commit -m "feat(examples): integrations show plus the cue-type coverage guard"
```

---

### Task 6: README

**Files:**
- Create: `examples/shows/README.md`

**Interfaces:** none.

- [ ] **Step 1: Write the README**

````markdown
# Example shows

Two shows for exercising Spectra by hand. Open them from the panel's **Open**
button.

| File | What it is |
|------|------------|
| `01-tour.spectra` | A guided tour. Every cue's name says what to do and what to expect; press GO from the top and work down. Everything in it works with nothing but OBS. |
| `02-integrations.spectra` | The cues that talk to something else. They need that something else running. |

Start with the tour.

## What `02-integrations.spectra` needs

Each cue is valid whether or not the other end exists, so nothing shows as
broken: without a receiver the cue simply fires into silence. That is exactly
why these live in their own show.

| Cue | Needs | Without it |
|-----|-------|------------|
| 1, OSC | A receiver on UDP `127.0.0.1:9000` | The message goes nowhere; no error |
| 2, HTTP | A server on `http://127.0.0.1:8080` accepting `POST /example` | The request fails asynchronously and reports as a cue error |
| 3, MIDI | A virtual port named `loopMIDI Port` (loopMIDI creates one) | The destination does not resolve and the cue reports an error |
| 4, OBS | A scene named `Spectra Example` | The scene switch does nothing |

The triggers and feedback in that show also expect `loopMIDI Port`.

## Three things worth knowing

- **Opening a show leaves an autosave next to it.** You may be asked "A newer
  autosave of this show exists. Restore it?" the next time you open it.
  Answering **No** keeps the file as it is in git. Saving removes the autosave.
  These files are gitignored.
- **Saving rewrites the file that is committed.** Media paths are rewritten
  relative to the folder on the way out. If you were only exploring, do not save.
- **Opening the tour creates bus sources in your OBS scene collection**, named
  `Spectra Bus: Main`, `Spectra Bus: FX` and `Spectra Bus: Monitor`.

## Regenerating

These files are generated, not hand-written, so a value the parser would quietly
degrade cannot get in. Edit `host/tools/make_example_shows.cpp`, then:

```
cmake --build host/build --config Debug --target spectra-make-example-shows
./host/build/Debug/spectra-make-example-shows.exe examples/shows
```

Regenerating unchanged content produces a byte-identical file.
````

- [ ] **Step 2: Commit**

```bash
git add examples/shows/README.md
git commit -m "docs(examples): how to use the example shows and what the second one needs"
```

---

### Task 7: Live check in OBS

The tests prove the files parse and resolve. They cannot prove the tour is
worth following. This is the only step that does.

**Files:** none.

- [ ] **Step 1: Confirm the committed files match the generator**

```bash
cd "$(git rev-parse --show-toplevel)"
./host/build/Debug/spectra-make-example-shows.exe "examples/shows"
git diff --exit-code examples/shows
```

Expected: no output, exit 0. Anything else means a committed show is stale
against the generator, which is the drift this whole design exists to prevent.

- [ ] **Step 2: Open the tour in OBS and walk it**

Load `examples/shows/01-tour.spectra` from the panel's Open button and press GO
down the list. Confirm: no cue shows the broken marker; the four groups behave
differently from each other; the choke pair cuts; the two Action Buttons fire
from their keys.

**Watch the opaque-param cues in particular** — they are the ones no test in
this plan can validate, and a wrong key falls back silently rather than failing:

| Cue | What must actually happen |
|-----|---------------------------|
| 2, fades | Audible 2 s ramp in and 1 s ramp out, not a jump |
| 3, loop | Loops its middle three times, then plays to the end; volume rises and the image pans left to right over the first 3 s |
| 4, video | Half size, off-centre, bottom edge visibly narrower than the top |
| 15, control fade | Cue 3 takes **three seconds** to fall silent and then stops. An instant cut means the fade length is not reaching the engine |
| 18, sends | Present on all three buses, quieter on FX and Monitor |

- [ ] **Step 3: Open the integrations show**

Load `examples/shows/02-integrations.spectra`. With nothing running at the other
end, confirm the expected shape of the failure: the OSC and OBS cues fire and do
nothing quietly, while the HTTP and MIDI ones report a cue error. Nothing should
show as broken. If a cue does read as broken, the fixture is wrong, not the
environment.

- [ ] **Step 4: Record what was seen**

Add a History entry to `state.md` naming what was checked and anything that did
not match its own cue name, then commit. If a cue's name promises something the
product does not do, fix the name or the cue and regenerate — a tour that lies
is worse than no tour.
