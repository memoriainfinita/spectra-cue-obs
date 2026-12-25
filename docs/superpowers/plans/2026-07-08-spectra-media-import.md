# Spectra 3c-1: Media Import (copy-on-add) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** When the user browses for a media file, copy it into the show's `media/` folder so the show is portable, and clear the broken badge live when a cue is relinked.

**Architecture:** A pure host helper (`import_into_show`) does the filesystem copy; the plugin's Qt-thread bridge command `import_media` opens the dialog and calls it; the inspector's Browse uses it for the target file field and shows a transient notice; the core gains `revalidate_cue` so relinking clears the broken set, surfaced through the existing `show_edited` → resync path.

**Tech Stack:** C++17 (core + host), Qt6/libobs (plugin only), Preact + htm (UI, no build step), Catch2 v3.

## Global Constraints

- Every new source file starts with `// SPDX-License-Identifier: GPL-3.0`.
- No product names (e.g. "QLab") in code or code comments; docs may use them.
- Core stays free of OBS/Qt; host test target stays free of OBS/Qt; anything touching libobs/Qt goes only into the `spectra-obs` target gated by `BUILD_SPECTRA_PLUGIN`.
- CMake is not on the session PATH: prefix `C:\Program Files\CMake\bin`. Use absolute paths or explicit `-S`/`-B`.
- In-memory `cue.target` for media cues is an absolute path; `save_show` relativizes it. `import_media` therefore returns an absolute target.

Build/test recipes used below:

- Core tests: `cmake -S core -B core/build` then `cmake --build core/build --config Debug`, run `core\build\Debug\spectra-core-tests.exe`.
- Host tests: `cmake -S host -B host/build` then `cmake --build host/build --config Debug`, run `host\build\Debug\spectra-host-tests.exe`.
- A single Catch2 case: pass its name as an argument, e.g. `spectra-host-tests.exe "case name"`.
- Plugin (Tasks 4/7): `cmake -S host -B host/build-plugin -G "Visual Studio 17 2022" -A "x64,version=10.0.22621" -D BUILD_SPECTRA_PLUGIN=ON -D "CMAKE_PREFIX_PATH=<repo>/poc/.deps/obs-deps-2025-07-11-x64;<repo>/poc/.deps/obs-deps-qt6-2025-07-11-x64;<repo>/poc/.deps"` then `cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs`.

---

### Task 1: Core `Engine::revalidate_cue`

**Files:**
- Modify: `core/include/spectra/engine.h` (add declaration next to `validate_all`, ~line 100)
- Modify: `core/src/engine.cpp` (add implementation next to `validate_all`, ~line 699)
- Test: `core/tests/test_robustness.cpp` (already compiled; add a local type + one case)

**Interfaces:**
- Produces: `void Engine::revalidate_cue(const std::string& id);` — re-checks one cue's validity and updates `broken_` (insert/erase). Emits nothing.

- [ ] **Step 1: Write the failing test**

Add near the top of the anonymous namespace in `core/tests/test_robustness.cpp` (after the existing `#include`s, add `#include <memory>` if not present):

```cpp
// A cue-type whose validity depends on target, to exercise revalidate_cue.
class PathValidatedType : public CueType {
public:
    std::string id() const override { return "pathval"; }
    PropertyDescriptor descriptor() const override { return {}; }
    bool validate(const Cue& c) const override { return !c.target.empty(); }
    std::unique_ptr<CueInstance> create_instance(const Cue&, CueTypeCallbacks) override {
        return nullptr;
    }
};
```

Add this case at the end of the file:

```cpp
TEST_CASE("revalidate_cue clears and sets broken on target change", "[robustness]") {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    registry.register_type(std::make_shared<PathValidatedType>());
    Engine engine{clock, registry, bus};

    Cue c = Cue::make("1", "pathval");
    c.id = "c1";                                   // empty target -> invalid
    engine.show().active_list()->cues.push_back(c);
    engine.validate_all();
    REQUIRE(engine.is_broken("c1"));

    engine.show().find_cue("c1")->target = "some/file.wav";
    engine.revalidate_cue("c1");
    REQUIRE_FALSE(engine.is_broken("c1"));

    engine.show().find_cue("c1")->target = "";
    engine.revalidate_cue("c1");
    REQUIRE(engine.is_broken("c1"));
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build core/build --config Debug`
Expected: FAIL to compile — `revalidate_cue` is not a member of `Engine`.

- [ ] **Step 3: Declare and implement**

In `core/include/spectra/engine.h`, directly after `void validate_all();`:

```cpp
    // Re-check one cue after an edit (e.g. relink); updates broken_ without
    // emitting. The badge refreshes via the show_edited resync.
    void revalidate_cue(const std::string& id);
```

In `core/src/engine.cpp`, directly after the closing brace of `validate_all()`:

```cpp
void Engine::revalidate_cue(const std::string& id) {
    const Cue* c = show_.find_cue(id);
    if (!c) return;
    bool ok = true;   // groups carry no target; treat as valid
    if (c->group_mode == GroupMode::none) {
        if (c->type == "fade") {
            ok = show_.find_cue(c->target) != nullptr;
        } else if (CueType* type = registry_.find(c->type)) {
            try { ok = type->validate(*c); } catch (...) { ok = false; }
        } else {
            ok = false;
        }
    }
    if (ok) broken_.erase(id);
    else    broken_.insert(id);
}
```

- [ ] **Step 4: Run test to verify it passes**

Run: `cmake --build core/build --config Debug` then `core\build\Debug\spectra-core-tests.exe "revalidate_cue clears and sets broken on target change"`
Expected: PASS. Then run the full suite `core\build\Debug\spectra-core-tests.exe` — all green.

- [ ] **Step 5: Commit**

```bash
git add core/include/spectra/engine.h core/src/engine.cpp core/tests/test_robustness.cpp
git commit -m "feat(core): revalidate_cue to clear broken on relink"
```

---

### Task 2: Bridge `edit_cue` revalidates the edited cue

**Files:**
- Modify: `host/src/bridge_commands.cpp:146-168` (the `edit_cue` block)
- Test: `host/tests/test_bridge_commands.cpp` (add a local type + one case)

**Interfaces:**
- Consumes: `Engine::revalidate_cue` (Task 1); `cue_to_json` (`spectra/show_io.h`, already included in the test).

- [ ] **Step 1: Write the failing test**

Add to the anonymous namespace in `host/tests/test_bridge_commands.cpp` (next to `StubType`/`HoldType`):

```cpp
// Validity depends on target, so relinking can flip broken.
class PathType : public CueType {
public:
    std::string id() const override { return "pathtype"; }
    PropertyDescriptor descriptor() const override { return {}; }
    bool validate(const Cue& c) const override { return !c.target.empty(); }
    std::unique_ptr<CueInstance> create_instance(const Cue&, CueTypeCallbacks) override {
        return nullptr;
    }
};
```

Add this case at the end of the file:

```cpp
TEST_CASE("edit_cue revalidates the cue so relinking clears broken") {
    EngineFixture f;
    f.registry.register_type(std::make_shared<PathType>());
    Show s;
    s.name = "P";
    s.buses.push_back(Bus::main());
    CueList l; l.id = "L";
    Cue a = Cue::make("1", "pathtype"); a.id = "c1";   // empty target -> broken
    l.cues = {a};
    s.lists = {l};
    s.active_list_id = "L";
    f.engine.load_show(std::move(s));
    REQUIRE(f.engine.is_broken("c1"));

    nlohmann::json cue = cue_to_json(*f.engine.show().find_cue("c1"));
    cue["target"] = "some/file.wav";
    REQUIRE(apply_command(f.ctx, {{"cmd", "edit_cue"}, {"cue", cue}}).ok);
    REQUIRE_FALSE(f.engine.is_broken("c1"));
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe "edit_cue revalidates the cue so relinking clears broken"`
Expected: FAIL — the cue stays broken (assertion on the last line fails).

- [ ] **Step 3: Add the revalidation call**

In `host/src/bridge_commands.cpp`, change the tail of the `edit_cue` block from:

```cpp
            engine.execute_command(
                std::make_unique<spectra::EditCueCommand>(*current, std::move(after)));
            return {true, {}};
```

to:

```cpp
            const std::string cue_id = after.id;
            engine.execute_command(
                std::make_unique<spectra::EditCueCommand>(*current, std::move(after)));
            engine.revalidate_cue(cue_id);   // relinking a media target clears broken
            return {true, {}};
```

- [ ] **Step 4: Run test to verify it passes**

Run: `cmake --build host/build --config Debug` then `host\build\Debug\spectra-host-tests.exe` — all green.

- [ ] **Step 5: Commit**

```bash
git add host/src/bridge_commands.cpp host/tests/test_bridge_commands.cpp
git commit -m "feat(host): revalidate cue after edit_cue so relink clears broken"
```

---

### Task 3: Host helper `import_into_show`

**Files:**
- Create: `host/include/spectra_host/media_import.h`
- Create: `host/src/media_import.cpp`
- Test: `host/tests/test_media_import.cpp`
- Modify: `host/CMakeLists.txt` (add source + test to `spectra-host-tests`; add source to `spectra-obs`)

**Interfaces:**
- Produces:
```cpp
namespace spectra::host {
struct ImportResult {
    std::filesystem::path target;   // absolute path to reference from the cue
    std::string name;               // final filename (for the notice)
    bool copied{false};             // true if a copy was made into media/
    bool ok{true};                  // false if the copy failed
};
ImportResult import_into_show(const std::filesystem::path& src,
                              const std::filesystem::path& show_dir);
}
```

- [ ] **Step 1: Write the failing test**

Create `host/tests/test_media_import.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/media_import.h>

#include <filesystem>
#include <fstream>

using namespace spectra::host;
namespace fs = std::filesystem;

namespace {
int g_counter = 0;
fs::path fresh_dir() {
    fs::path p = fs::temp_directory_path() /
                 ("spectra_media_test_" + std::to_string(g_counter++));
    fs::remove_all(p);
    fs::create_directories(p);
    return p;
}
void write_file(const fs::path& p, const std::string& body) {
    fs::create_directories(p.parent_path());
    std::ofstream(p) << body;
}
}  // namespace

TEST_CASE("import copies an external file into media/") {
    fs::path show = fresh_dir();
    fs::path ext = fresh_dir() / "clip.wav";
    write_file(ext, "A");

    ImportResult r = import_into_show(ext, show);
    REQUIRE(r.ok);
    REQUIRE(r.copied);
    REQUIRE(r.name == "clip.wav");
    REQUIRE(r.target == fs::absolute(show / "media" / "clip.wav"));
    REQUIRE(fs::exists(show / "media" / "clip.wav"));
}

TEST_CASE("import references a file already under the show folder without copying") {
    fs::path show = fresh_dir();
    fs::path inside = show / "media" / "loop.wav";
    write_file(inside, "B");

    ImportResult r = import_into_show(inside, show);
    REQUIRE(r.ok);
    REQUIRE_FALSE(r.copied);
    REQUIRE(r.target == fs::absolute(inside));
}

TEST_CASE("import gives a colliding name a unique suffix") {
    fs::path show = fresh_dir();
    write_file(show / "media" / "clip.wav", "existing");
    fs::path ext = fresh_dir() / "clip.wav";
    write_file(ext, "new");

    ImportResult r = import_into_show(ext, show);
    REQUIRE(r.ok);
    REQUIRE(r.copied);
    REQUIRE(r.name == "clip-1.wav");
    REQUIRE(fs::exists(show / "media" / "clip.wav"));
    REQUIRE(fs::exists(show / "media" / "clip-1.wav"));
}
```

- [ ] **Step 2: Add the files to the build and run to verify it fails**

In `host/CMakeLists.txt`, add `src/media_import.cpp` to the `spectra-host-tests` source list (after `src/bridge_snapshot.cpp`, line ~31) and `tests/test_media_import.cpp` to the test list (after `tests/test_bridge_snapshot.cpp`, line ~48). Also add `src/media_import.cpp` to the `spectra-obs` `add_library` list (after `src/bridge_snapshot.cpp`, line ~88).

Run: `cmake -S host -B host/build` then `cmake --build host/build --config Debug`
Expected: FAIL to compile — `media_import.h` not found.

- [ ] **Step 3: Write the header and implementation**

Create `host/include/spectra_host/media_import.h`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <filesystem>
#include <string>

namespace spectra::host {

// Result of importing a picked media file into a show. `target` is absolute
// (the in-memory cue target convention); save relativizes it under the show.
struct ImportResult {
    std::filesystem::path target;
    std::string name;
    bool copied{false};
    bool ok{true};
};

// Copy `src` into `show_dir/media/` and return an absolute target, unless the
// file already lives under `show_dir` (then reference it in place). Names that
// collide with a different existing file get a `-N` suffix; never overwrites.
ImportResult import_into_show(const std::filesystem::path& src,
                              const std::filesystem::path& show_dir);

}  // namespace spectra::host
```

Create `host/src/media_import.cpp`:

```cpp
// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/media_import.h>

namespace fs = std::filesystem;

namespace spectra::host {

// Same rule save uses to decide relative-vs-absolute (show_io relativize_media),
// so import and save can never disagree.
static bool under_dir(const fs::path& src, const fs::path& dir) {
    std::error_code ec;
    fs::path rel = fs::relative(src, dir, ec);
    return !ec && !rel.empty() && rel.native()[0] != '.';
}

ImportResult import_into_show(const fs::path& src, const fs::path& show_dir) {
    ImportResult r;
    r.name = src.filename().string();

    if (under_dir(src, show_dir)) {          // already portable: reference in place
        r.target = fs::absolute(src);
        return r;
    }

    std::error_code ec;
    fs::path media = show_dir / "media";
    fs::create_directories(media, ec);

    fs::path dest = media / src.filename();
    if (fs::exists(dest)) {                   // collision with a different file
        std::string stem = src.stem().string();
        std::string ext = src.extension().string();
        for (int n = 1; ; ++n) {
            dest = media / (stem + "-" + std::to_string(n) + ext);
            if (!fs::exists(dest)) break;
        }
    }

    bool done = fs::copy_file(src, dest, ec);
    if (!done || ec) { r.ok = false; return r; }
    r.target = fs::absolute(dest);
    r.name = dest.filename().string();
    r.copied = true;
    return r;
}

}  // namespace spectra::host
```

- [ ] **Step 4: Run tests to verify they pass**

Run: `cmake --build host/build --config Debug` then the full suite `host\build\Debug\spectra-host-tests.exe`
Expected: PASS, all green (the three new import cases included).

- [ ] **Step 5: Commit**

```bash
git add host/include/spectra_host/media_import.h host/src/media_import.cpp host/tests/test_media_import.cpp host/CMakeLists.txt
git commit -m "feat(host): import_into_show helper (copy media into show folder)"
```

---

### Task 4: Plugin transport `begin_import_media`

**Files:**
- Modify: `host/src/bridge_server.h` (declare `begin_import_media`)
- Modify: `host/src/bridge_server.cpp` (implement; register `import_media` in dispatch; add includes)

**Interfaces:**
- Consumes: `import_into_show` (Task 3).
- Produces: bridge command `import_media` with body `{ show_path, filters }` → `{ ok, data:{ target, name, copied } }` or `{ ok:false, error }`.

No automated test (Qt/dialog). Verified by the plugin build here and the smoke checklist (Task 7).

- [ ] **Step 1: Declare the method**

In `host/src/bridge_server.h`, add after the `begin_pick_file` declaration (line ~51):

```cpp
    void begin_import_media(QPointer<QTcpSocket> sock, const nlohmann::json& body);
```

- [ ] **Step 2: Register the command in dispatch**

In `host/src/bridge_server.cpp`, in `handle`, next to the other `begin_*` dispatch lines (~146-148), add:

```cpp
        if (cmd == "import_media") { begin_import_media(QPointer<QTcpSocket>(sock), body); return; }
```

- [ ] **Step 3: Add includes and implement**

At the top of `host/src/bridge_server.cpp`, add with the other includes:

```cpp
#include <filesystem>
#include <spectra_host/media_import.h>
```

Add the implementation next to `begin_pick_file` (after line ~257):

```cpp
void BridgeServer::begin_import_media(QPointer<QTcpSocket> sock, const nlohmann::json& body) {
    std::string show_path = body.value("show_path", std::string());
    if (show_path.empty()) { respond(sock, {false, "unsaved"}); return; }
    std::string filters = body.value("filters", std::string());
    QString qf = filters.empty() ? "All files (*.*)"
                                 : QString::fromStdString("Files (" + filters + ")");
    QWidget* main = static_cast<QWidget*>(obs_frontend_get_main_window());
    QString sel = QFileDialog::getOpenFileName(main, "Import media", QString(), qf);
    if (sel.isEmpty()) { respond(sock, {false, "cancelled"}); return; }

    std::filesystem::path show_dir = std::filesystem::path(show_path).parent_path();
    ImportResult res = import_into_show(sel.toStdString(), show_dir);
    if (!res.ok) { respond(sock, {false, "copy_failed"}); return; }

    CommandResult r{true, {}};
    r.data = {{"target", res.target.string()},
              {"name", res.name},
              {"copied", res.copied}};
    respond(sock, r);
}
```

- [ ] **Step 4: Build the plugin to verify it compiles**

Run (with `<repo>` = project root, CMake on PATH per Global Constraints):
`cmake -S host -B host/build-plugin -G "Visual Studio 17 2022" -A "x64,version=10.0.22621" -D BUILD_SPECTRA_PLUGIN=ON -D "CMAKE_PREFIX_PATH=<repo>/poc/.deps/obs-deps-2025-07-11-x64;<repo>/poc/.deps/obs-deps-qt6-2025-07-11-x64;<repo>/poc/.deps"`
then `cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs`
Expected: builds, produces `host/build-plugin/RelWithDebInfo/spectra-obs.dll`.

- [ ] **Step 5: Commit**

```bash
git add host/src/bridge_server.h host/src/bridge_server.cpp
git commit -m "feat(plugin): import_media bridge command (dialog + copy)"
```

---

### Task 5: UI infrastructure — transient notice + confirm-modal Discard toggle

**Files:**
- Modify: `host/data/ui/store.js` (add `notice` state + `setNotice`)
- Modify: `host/data/ui/app.js` (`ConfirmModal` `discardButton` flag; `Notice` component; mount in `App`)
- Modify: `host/data/ui/strings.json` (new strings)
- Modify: `host/data/ui/styles.css` (notice style)

**Interfaces:**
- Produces: `store.setNotice(message)` (auto-clears after 3s); `ConfirmModal` honours `confirm.discardButton === false` and `confirm.saveAs === true`; a `Notice` element bound to `st.notice`.

- [ ] **Step 1: Add notice state to the store**

In `host/data/ui/store.js`, inside `createStore` before `let state = {...}`, add:

```js
  let noticeTimer = null;
```

Add `notice: null,` to the `state` object (next to `confirm: null,`).

Add this action to the returned object (next to `setConfirm`):

```js
    setNotice(message) {
      state = { ...state, notice: message }; notify();
      clearTimeout(noticeTimer);
      noticeTimer = setTimeout(() => { state = { ...state, notice: null }; notify(); }, 3000);
    },
```

- [ ] **Step 2: Extend ConfirmModal and add Notice in app.js**

In `host/data/ui/app.js`, change the `ConfirmModal` destructure, the Save handler (so `saveAs:true` opens Save As — needed when the show was never saved), and the Discard button:

```js
  const { message, action, saveButton, discardButton, saveAs } = st.confirm;
```
```js
        ${saveButton !== false ? html`<button onClick=${async () => {
          const r = await postCmd("save_show", saveAs ? { save_as: true } : {});
          if (r.ok) { close(); action(false); }
        }}>${S.save_and_continue}</button>` : null}
        ${discardButton !== false ? html`<button onClick=${() => { close(); action(true); }}>${S.discard}</button>` : null}
```

Add a `Notice` component (above `App`):

```js
function Notice({ st }) {
  if (!st.notice) return null;
  return html`<div class="notice">${st.notice}</div>`;
}
```

Mount it in `App` (after `<${RenumberModal} />`):

```js
    <${Notice} st=${st} />
```

- [ ] **Step 3: Add strings and style**

In `host/data/ui/strings.json`, add (before the closing brace; add a comma to the previous last entry):

```json
  "confirm_save_before_import": "Save the show before importing media.",
  "notice_copied": "Copied to media:",
  "notice_linked": "Linked:",
  "notice_import_failed": "Could not import the file."
```

In `host/data/ui/styles.css`, append:

```css
.notice { position: fixed; bottom: 12px; left: 50%; transform: translateX(-50%);
  background: var(--panel); color: var(--text); border: 1px solid var(--border);
  padding: 6px 12px; border-radius: 4px; z-index: 50; }
```

- [ ] **Step 4: Syntax-check the JS**

Run: `node --check host/data/ui/store.js` and `node --check host/data/ui/app.js`
Expected: no output (valid). Confirm `strings.json` parses: `node -e "require('./host/data/ui/strings.json')"` (expect no error).

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/store.js host/data/ui/app.js host/data/ui/strings.json host/data/ui/styles.css
git commit -m "feat(ui): transient notice and confirm-modal discard toggle"
```

---

### Task 6: UI wiring — Browse imports media

**Files:**
- Modify: `host/data/ui/inspector.js` (`Inspector` + `TypeField` signatures; file/isTarget Browse)
- Modify: `host/data/ui/app.js` (pass `store` to `Inspector`)
- Modify: `host/tools/dev_server.py` (`import_media` stub)

**Interfaces:**
- Consumes: `store.setNotice`, `store.setConfirm({discardButton:false})` (Task 5); `st.showPath`; the `import_media` command (Task 4, stubbed offline by dev_server).

- [ ] **Step 1: Pass the store into the inspector**

In `host/data/ui/app.js`, change the inspector mount:

```js
      <${Inspector} st=${st} store=${store} />
```

In `host/data/ui/inspector.js`, change `Inspector` to accept and forward `store`:

```js
export function Inspector({ st, store }) {
```

and the `TypeField` mapping inside it:

```js
        ${desc.properties.map((p) =>
          html`<${TypeField} cue=${cue} prop=${p} buses=${st.show.buses || []}
                             st=${st} store=${store} />`)}
```

Change the `TypeField` signature:

```js
function TypeField({ cue, prop, buses, st, store }) {
```

- [ ] **Step 2: Replace the file-field Browse handler**

In `host/data/ui/inspector.js`, replace the `case "file":` Browse `<button>` `onClick` with a branch on `isTarget`:

```js
          <button onClick=${async () => {
            if (!isTarget) {                       // non-target file field: plain pick
              const r = await postCmd("pick_file", { filters: prop.extra?.filters || "" });
              if (r.ok && r.data && r.data.path) set(r.data.path);
              return;
            }
            if (!st.showPath) {                    // no folder yet: save first (Save As)
              store.setConfirm({ message: S.confirm_save_before_import,
                                 discardButton: false, saveAs: true, action: () => {} });
              return;
            }
            const r = await postCmd("import_media",
              { show_path: st.showPath, filters: prop.extra?.filters || "" });
            if (r.ok && r.data && r.data.target) {
              set(r.data.target);
              store.setNotice((r.data.copied ? S.notice_copied : S.notice_linked)
                              + " " + r.data.name);
            } else if (r.error && r.error !== "cancelled") {
              store.setNotice(S.notice_import_failed);
            }
          }}>${S.browse}</button>
```

- [ ] **Step 3: Stub import_media in the dev server**

In `host/tools/dev_server.py`, after the `pick_file` branch (line ~131-132), add:

```python
        elif cmd.get("cmd") == "import_media":
            resp["data"] = {"target": "C:/shows/demo/media/example.wav",
                            "name": "example.wav", "copied": True}
```

- [ ] **Step 4: Syntax-check and offline verify**

Run: `node --check host/data/ui/inspector.js` and `node --check host/data/ui/app.js`
Expected: no output (valid).

Offline visual (optional but recommended): start `python host/tools/dev_server.py`, open the UI in Chrome, select an audio cue, click Browse on the file field, confirm the target fills in and the "Copied to media: example.wav" notice appears and fades. (The dev server has no saved-show state, so `st.showPath` is whatever the stub snapshot provides; the copy path is what the stub exercises.)

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/inspector.js host/data/ui/app.js host/tools/dev_server.py
git commit -m "feat(ui): Browse imports media into the show folder"
```

---

### Task 7: Smoke test in OBS

**Files:**
- Create: `docs/archive/smoke-test-media-import.md`

No code. Build the plugin, install, drive it in OBS 32.1.1, record results.

- [ ] **Step 1: Build and install the plugin**

Build per Task 4 Step 4. Close OBS (the dll is locked while it runs). Copy `host/build-plugin/RelWithDebInfo/spectra-obs.dll` to `%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\` (archive the previous dll with a timestamp suffix first), and copy `host/data\` over `%ProgramData%\obs-studio\plugins\spectra-obs\data\`. Launch OBS.

- [ ] **Step 2: Write the checklist**

Create `docs/archive/smoke-test-media-import.md` with these items (mark PASS/FAIL with the observed result):

```
# Smoke test — 3c-1 media import

1. New show (unsaved), add an audio cue, Browse on the file field
   -> confirm modal "Save the show before importing media" with Save only (no Discard).
2. Save the show to a fresh folder. Browse again, pick an external .wav
   -> notice "Copied to media: <name>"; the target field shows an absolute path;
      the cue plays (GO); a `media/` folder with the file exists next to the .spectra.
3. Save the show, reopen the .spectra in a text editor
   -> the cue target is stored relative (`media/<name>`).
4. Browse and pick the file that is already in `media/`
   -> notice "Linked: <name>"; no duplicate copy appears in `media/`.
5. Browse and pick a different file whose name already exists in `media/`
   -> a `<name>-1.<ext>` copy appears; the original is untouched.
6. Take a cue whose media file is missing (rename the file on disk, reload) so it
   shows the red "broken" badge; Browse and pick a valid file
   -> the badge clears immediately, without reloading the show.
7. (Known-limitation check) Import a file with a non-ASCII name (e.g. accents/CJK)
   -> note whether it copies and plays. `QString::toStdString` decodes as the native
      code page on MSVC (same convention as the existing Browse target), so this may
      mis-handle non-ASCII names; record the result, no fix in this slice.
```

- [ ] **Step 3: Run the checklist and record results**

Drive each item in OBS. Fill PASS/FAIL and any notes into the file.

- [ ] **Step 4: Commit**

```bash
git add docs/archive/smoke-test-media-import.md
git commit -m "docs: smoke-test checklist and results for 3c-1 media import"
```

---

## Notes for the executor

- Tasks 1→2 and 3→4 and 5→6 are ordered dependencies; 7 is last. Within those, Task 1/2 (core+bridge revalidation) and Task 3/4 (import helper+transport) are independent tracks that both land before the UI tracks (5/6) consume them.
- The plugin only needs a full build at Task 4 and Task 7. Tasks 1-3 and 5-6 are covered by fast core/host test builds and `node --check`.
- Keep `cue.target` absolute in memory; never write a relative target from the UI — the import command already returns the absolute path.
- Known limitation (accepted for this slice): `begin_import_media` runs `fs::copy_file` on the Qt/OBS main thread, so a large file (multi-GB video) briefly freezes the OBS UI during the copy. The dialog already blocks that thread, and the engine/audio thread is untouched (the whole point of the Qt-thread placement). Async copy with progress is out of scope; revisit only if large-file freezes prove annoying in the smoke test.
