# Cue Color and Row States Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Cue color becomes a real colour of the row (palette of 6 + None + Custom, applied to a group and its descendants in one undo step), with text contrast computed from the resulting background and every playback state moved out of the row background into a dedicated status column.

**Architecture:** One new core command (`ColorCuesCommand`) walks a cue and its descendants and restores every previous colour on revert, mirroring `RenumberCommand`. The bridge exposes it as `color_cue`. On the UI side two pure ES modules carry the logic — `cue_color.mjs` (palette, sRGB mixing, WCAG luminance, foreground choice) and `cue_status.mjs` (which markers a row shows) — and the render layer only sets custom properties (`--cue-bg`, `--cue-fg`, `--cue-fg-dim`) on the `<tr>`, so state classes keep winning over the cue colour instead of losing to an inline `background`.

**Tech Stack:** C++17 + Catch2 (core, host), Preact + htm via `/vendor` (UI, no build step), Node's built-in test runner for pure `.mjs` modules, CDP probe against `host/tools/dev_server.py`.

## Global Constraints

- Spec: `docs/superpowers/specs/2026-08-01-spectra-ux-slice-design.md` §4. This plan is phase 4+5 of its implementation order.
- Palette, verbatim from the spec: red `#d1495b`, orange `#e07a3f`, yellow `#d9c04a`, green `#4aa96c`, blue `#4a8fd1`, violet `#8a6ad1`. Six, plus None (`color = 0`) and Custom.
- The model does not change: `cue.color` stays a `std::uint32_t` `0xRRGGBB` (`core/include/spectra/cue.h:66`), `0` means no colour. No `format_version` bump.
- Cue colour paints **row background only** — never text, never state.
- No product names in code comments (project rule). QLab may be named in `docs/`, not in source.
- Every commit message in English, imperative, `feat:` / `fix:` / `test:` / `refactor:` prefix. Commit after each task.
- Comments explain *why*, matching the density of the surrounding file. No comment restating what the line does.
- All UI files carry `// SPDX-License-Identifier: GPL-3.0` as the first line (`/* */` in CSS).

## Verified facts this plan relies on

Read from the tree at plan time, so no task has to rediscover them:

- `EditCell` freezes **its own** cell width from `e.currentTarget.offsetWidth` (`host/data/ui/app.js:463`). Adding a column does **not** break that calculation — the spec's warning at §4 "Cómo se aplica el color" is wrong on this point. Only `<thead>` (`app.js:645-652`) and the row template need the extra cell.
- `Show::find_cue` searches recursively — `RenumberCommand::revert` (`core/src/commands.cpp:217-220`) restores nested children through it, so `ColorCuesCommand::revert` can do the same.
- `Engine::execute_command` (`core/src/engine.cpp:944-956`) emits `show_edited` for **every** command. The new command needs no event work of its own; the panel repaints from the snapshot as it does after `renumber`.
- `core/src/commands.cpp` already has an anonymous namespace at lines 186-202 holding `renumber_children`. New file-local helpers go **inside it**, not in a second one.
- The bridge test file uses `EngineFixture f; f.engine.load_show(two_cue_show()); apply_command(f.ctx, {...})` and reads `.ok` / `.error` / `.data` off `CommandResult` (`host/include/spectra_host/bridge_commands.h:31-35`). There is no `f.dispatch`.
- `.dd-cell .dd-btn` already declares `color: inherit` (`styles.css:295-296`), so the next-action dropdown follows the row automatically. The spec lists it as needing rework; it does not.
- The `dev_server.py` fixture already contains a group `g1` with two children `g1a`/`g1b` (`host/tools/dev_server.py:73-84`), placed after `c1`/`c2`. No fixture work is needed, and `probe_inspector_groups.py`'s assumption that the first cue is `c1` of type `audio` stays true.
- `documentation/manual/` contains no mention of cue colour (checked with grep) — this plan does not invalidate the manual. `documentation/control-api.md` **does** list every bridge command, verified exact in session 77, so a new command must be added there or the reference goes stale.
- The status markers this plan introduces are text glyphs. Audit item B4 (phase 8 of the slice) converts the panel's remaining text glyphs to SVG; these are on its list.
- The UI test suite is at 145 tests in 20 files (session 78). Run it with `cd host/data/ui && node --test *.test.mjs`. Passing the directory instead of the glob fails.
- Core tests: `cmake -S core -B core/build && cmake --build core/build --config Debug`, then `core\build\Debug\spectra-core-tests.exe`. Host tests: same with `host`. CMake needs `C:\Program Files\CMake\bin` prepended to `PATH`.
- New `.cpp` test files must be added by hand to the `tests/...` list in `core/CMakeLists.txt` (line 27 onward) / `host/CMakeLists.txt`. There is no glob.

---

### Task 1: Core command that colours a cue and its descendants

A group is coloured by colouring its children too. Doing that from the client would be N `edit_cue` commands and therefore N undo entries: removing the colour from a 12-cue group would take 12 undo presses. One command, one undo step.

**Files:**
- Modify: `core/include/spectra/commands.h:98` (declare next to `RenumberCommand`)
- Modify: `core/src/commands.cpp:204` (implement next to `RenumberCommand::apply`)
- Test: `core/tests/test_undo.cpp` (append)

**Interfaces:**
- Consumes: `Cue::color` (`core/include/spectra/cue.h:66`), `Cue::children` (`:81`), `Show::find_cue`.
- Produces: `spectra::ColorCuesCommand(std::string cue_id, std::uint32_t color)` — a `Command` that sets `color` on the cue and every descendant, restoring each previous value on revert. Task 2 constructs it.

- [ ] **Step 1: Write the failing test**

Append to `core/tests/test_undo.cpp`:

```cpp
TEST_CASE("colouring a group reaches every descendant and undoes in one step", "[undo]") {
    Fixture f;
    Cue g = Cue::make("1", "group");
    g.group_mode = GroupMode::playlist;
    g.color = 0x111111;
    Cue child = Cue::make("1.1", "fake");
    child.color = 0x222222;
    Cue sub = Cue::make("1.2", "group");
    sub.group_mode = GroupMode::timeline;
    Cue grandchild = Cue::make("1.21", "fake");
    grandchild.color = 0x333333;
    sub.children.push_back(grandchild);
    g.children.push_back(child);
    g.children.push_back(sub);
    Cue other = Cue::make("2", "fake");
    other.color = 0x444444;
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, g));
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 1}, other));

    f.engine.execute_command(std::make_unique<ColorCuesCommand>(g.id, 0xd1495bu));
    const Show& s = f.engine.show();
    REQUIRE(s.find_cue(g.id)->color == 0xd1495bu);
    REQUIRE(s.find_cue(child.id)->color == 0xd1495bu);
    REQUIRE(s.find_cue(sub.id)->color == 0xd1495bu);
    REQUIRE(s.find_cue(grandchild.id)->color == 0xd1495bu);
    REQUIRE(s.find_cue(other.id)->color == 0x444444u);   // outside the subtree

    f.engine.undo();
    REQUIRE(f.engine.show().find_cue(g.id)->color == 0x111111u);
    REQUIRE(f.engine.show().find_cue(child.id)->color == 0x222222u);
    REQUIRE(f.engine.show().find_cue(sub.id)->color == 0u);
    REQUIRE(f.engine.show().find_cue(grandchild.id)->color == 0x333333u);
}

TEST_CASE("colouring a leaf cue touches only that cue", "[undo]") {
    Fixture f;
    Cue a = Cue::make("1", "fake");
    Cue b = Cue::make("2", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, a));
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 1}, b));

    f.engine.execute_command(std::make_unique<ColorCuesCommand>(a.id, 0x4aa96cu));
    REQUIRE(f.engine.show().find_cue(a.id)->color == 0x4aa96cu);
    REQUIRE(f.engine.show().find_cue(b.id)->color == 0u);
    f.engine.undo();
    REQUIRE(f.engine.show().find_cue(a.id)->color == 0u);
}

TEST_CASE("colouring an unknown cue is a no-op, not a crash", "[undo]") {
    Fixture f;
    f.engine.execute_command(std::make_unique<ColorCuesCommand>("nope", 0xd1495bu));
    REQUIRE(f.engine.undo());
}
```

- [ ] **Step 2: Run the test to verify it fails**

```
set PATH=C:\Program Files\CMake\bin;%PATH%
cmake --build core/build --config Debug
```

Expected: compile error, `ColorCuesCommand` is not a member of `spectra`.

- [ ] **Step 3: Declare the command**

In `core/include/spectra/commands.h`, immediately after the closing brace of `RenumberCommand` (line 112):

```cpp
// Colours a cue and, when it is a group, its whole descendance in one
// undoable step: N edit_cue commands would mean N undo entries, so removing
// a group's colour would cost one undo press per child.
class ColorCuesCommand : public Command {
public:
    ColorCuesCommand(std::string cue_id, std::uint32_t color)
        : cue_id_(std::move(cue_id)), color_(color) {}
    void apply(Show& show) override;
    void revert(Show& show) override;
    std::string label() const override { return "Color cue"; }

private:
    std::string cue_id_;
    std::uint32_t color_;
    std::vector<std::pair<std::string, std::uint32_t>> old_colors_;  // cue id -> color
};
```

- [ ] **Step 4: Implement it**

In `core/src/commands.cpp`, add the helper **inside the anonymous namespace that already exists** at lines 186-202, after `renumber_children`:

```cpp
void color_subtree(Cue& c, std::uint32_t color,
                   std::vector<std::pair<std::string, std::uint32_t>>& old) {
    old.emplace_back(c.id, c.color);
    c.color = color;
    for (Cue& child : c.children) color_subtree(child, color, old);
}
```

Then, after `RenumberCommand::revert` (line 220):

```cpp
void ColorCuesCommand::apply(Show& show) {
    old_colors_.clear();
    if (Cue* c = show.find_cue(cue_id_)) color_subtree(*c, color_, old_colors_);
}

void ColorCuesCommand::revert(Show& show) {
    for (const auto& [id, color] : old_colors_)
        if (Cue* c = show.find_cue(id)) c->color = color;
}
```

- [ ] **Step 5: Run the tests to verify they pass**

```
cmake --build core/build --config Debug
core\build\Debug\spectra-core-tests.exe
```

Expected: whole suite green, 3 cases more than the 243-case baseline.

- [ ] **Step 6: Commit**

```bash
git add core/include/spectra/commands.h core/src/commands.cpp core/tests/test_undo.cpp
git commit -m "feat(core): color a cue and its descendants in one undo step"
```

---

### Task 2: Bridge command `color_cue`

**Files:**
- Modify: `host/src/bridge_commands.cpp:298` (add the branch before `renumber`)
- Test: `host/tests/test_bridge_commands.cpp` (append)

**Interfaces:**
- Consumes: `spectra::ColorCuesCommand` from Task 1.
- Produces: bridge command `color_cue` with body `{"cue_id": "<id>", "color": <int 0..0xFFFFFF>}`. Returns `{"ok": false, "error": "no such cue"}` for an unknown id. Tasks 5 and 10 post it.

- [ ] **Step 1: Write the failing test**

Append to `host/tests/test_bridge_commands.cpp`, in the idiom that file already uses (`EngineFixture` + the free function `apply_command`, group built through `add_cue` exactly as the "add_cue accepts an explicit location and a group with mode" case at line 300 does):

```cpp
TEST_CASE("color_cue colours the cue and its children in one undo step") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    auto g = apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "group"},
                                   {"mode", "timeline"},
                                   {"location", {{"list_id", "L"}, {"index", 0}}}});
    REQUIRE(g.ok);
    const std::string gid = g.data["cue_id"];
    auto child = apply_command(f.ctx, {{"cmd", "add_cue"}, {"type", "audio"},
                                       {"location", {{"list_id", "L"},
                                                     {"parent_id", gid}, {"index", 0}}}});
    REQUIRE(child.ok);
    const std::string cid = child.data["cue_id"];

    REQUIRE(apply_command(f.ctx, {{"cmd", "color_cue"},
                                  {"cue_id", gid}, {"color", 0xd1495b}}).ok);
    REQUIRE(f.engine.show().find_cue(gid)->color == 0xd1495bu);
    REQUIRE(f.engine.show().find_cue(cid)->color == 0xd1495bu);
    REQUIRE(f.engine.show().find_cue("c1")->color == 0u);   // outside the subtree

    REQUIRE(f.engine.undo());
    REQUIRE(f.engine.show().find_cue(gid)->color == 0u);
    REQUIRE(f.engine.show().find_cue(cid)->color == 0u);
}

TEST_CASE("color_cue on an unknown cue reports an error") {
    EngineFixture f;
    f.engine.load_show(two_cue_show());
    CommandResult r = apply_command(f.ctx, {{"cmd", "color_cue"},
                                            {"cue_id", "nope"}, {"color", 1}});
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == "no such cue");
}
```

- [ ] **Step 2: Run the test to verify it fails**

```
cmake --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe "[bridge]"
```

Expected: FAIL, `color_cue` falls through to the unknown-command branch.

- [ ] **Step 3: Implement the branch**

In `host/src/bridge_commands.cpp`, immediately before `if (cmd == "renumber")` (line 298):

```cpp
        if (cmd == "color_cue") {
            std::string id = need_cue();
            if (id.empty() || !engine.show().find_cue(id)) return {false, "no such cue"};
            const auto color = static_cast<std::uint32_t>(body.value("color", 0)) & 0xFFFFFFu;
            engine.execute_command(std::make_unique<spectra::ColorCuesCommand>(id, color));
            return {true, {}};
        }
```

`need_cue()` is the helper already used by `move_cue` (line 291): reuse it rather than reading `body["cue_id"]` by hand.

- [ ] **Step 4: Run the tests to verify they pass**

```
cmake --build host/build --config Debug
host\build\Debug\spectra-host-tests.exe
```

Expected: whole host suite green, 2 cases above the 312-case baseline.

- [ ] **Step 5: Document the command**

`documentation/control-api.md` lists every bridge command, and session 77 verified the list matches the code exactly. Add a row after `renumber` (line 100):

```markdown
| `color_cue` | `cue_id`, `color` (integer `0xRRGGBB`, `0` = none) | Applies the colour to the cue and, for a group, to its whole descendance, as a single undoable step. |
```

- [ ] **Step 6: Commit**

```bash
git add host/src/bridge_commands.cpp host/tests/test_bridge_commands.cpp documentation/control-api.md
git commit -m "feat(bridge): color_cue command applies a color to a cue subtree"
```

---

### Task 3: `cue_color.mjs` — palette, mixing and readable foreground

All the colour arithmetic lives here so rows, Action Buttons and the inspector agree, and so it is testable without a browser.

The foreground is **not** picked from a luminance threshold but by comparing the WCAG contrast ratio of the two candidates and keeping the better one. A fixed threshold gets the yellow swatch wrong: mixed with the row background it lands at relative luminance ≈0.29, where light text gives 2.7:1 and dark text gives 5.9:1.

**Files:**
- Create: `host/data/ui/cue_color.mjs`
- Test: `host/data/ui/cue_color.test.mjs`

**Interfaces:**
- Consumes: nothing.
- Produces:
  - `PALETTE` — array of `{ name, value }`, `value` an integer, in spec order.
  - `hex(color)` → `"#rrggbb"` for an integer.
  - `rowColors(color, base)` → `null` when `color` is falsy, otherwise `{ bg, fg, dim }`, all `"#rrggbb"`. `base` defaults to the row background `#23272f`.
  - `ROW_BASE` — `"#23272f"`, the `--row` value from `styles.css:3`.
  - Tasks 5, 6 and 9 import these.

- [ ] **Step 1: Write the failing test**

Create `host/data/ui/cue_color.test.mjs`:

```javascript
// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { PALETTE, hex, rowColors, ROW_BASE } from "./cue_color.mjs";

test("the palette is the six spec colors, in order", () => {
  assert.deepEqual(PALETTE.map((p) => hex(p.value)),
    ["#d1495b", "#e07a3f", "#d9c04a", "#4aa96c", "#4a8fd1", "#8a6ad1"]);
});

test("hex pads short values to six digits", () => {
  assert.equal(hex(0), "#000000");
  assert.equal(hex(0x4a8fd1), "#4a8fd1");
});

test("no color means no custom properties at all", () => {
  assert.equal(rowColors(0), null);
  assert.equal(rowColors(null), null);
  assert.equal(rowColors(undefined), null);
});

test("the row background is the cue color mixed into the row base", () => {
  // Pure white at 70% over the #23272f base: 0.7*255 + 0.3*35 = 189 -> bd.
  assert.equal(rowColors(0xffffff, ROW_BASE).bg, "#bdbec1");
});

test("dark backgrounds get light text, light backgrounds get near-black", () => {
  assert.equal(rowColors(0xd1495b).fg, "#f0f2f5");   // red mix, luminance ~0.11
  assert.equal(rowColors(0xd9c04a).fg, "#101010");   // yellow mix, luminance ~0.29
  assert.equal(rowColors(0xffffff).fg, "#101010");
  assert.equal(rowColors(0x000000 | 0x010101).fg, "#f0f2f5");
});

test("the dim variant sits between the text and its background", () => {
  const { bg, fg, dim } = rowColors(0x4a8fd1);
  assert.notEqual(dim, fg);
  assert.notEqual(dim, bg);
  // Halfway-ish: every channel is between the two, inclusive.
  const ch = (s) => [1, 3, 5].map((i) => parseInt(s.slice(i, i + 2), 16));
  const [b, f, d] = [ch(bg), ch(fg), ch(dim)];
  d.forEach((v, i) => assert.ok(v >= Math.min(b[i], f[i]) && v <= Math.max(b[i], f[i])));
});
```

- [ ] **Step 2: Run the test to verify it fails**

```
cd host/data/ui && node --test cue_color.test.mjs
```

Expected: FAIL, cannot find module `./cue_color.mjs`.

- [ ] **Step 3: Write the module**

Create `host/data/ui/cue_color.mjs`:

```javascript
// SPDX-License-Identifier: GPL-3.0
// Cue colour arithmetic, shared by the cue rows, the Action Buttons and the
// inspector picker so all three agree on what a colour looks like.
//
// The row is not tinted with a translucent wash any more: the colour is mixed
// into the row base at full strength, which is why the text colour has to be
// computed instead of fixed -- a custom colour can be white.

export const ROW_BASE = "#23272f";   // --row in styles.css
const FG_LIGHT = "#f0f2f5";
const FG_DARK = "#101010";
const MIX = 0.7;    // how much of the cue colour survives over the row base
const DIM = 0.45;   // how far the dim variant travels from the text to the background

export const PALETTE = [
  { name: "red", value: 0xd1495b },
  { name: "orange", value: 0xe07a3f },
  { name: "yellow", value: 0xd9c04a },
  { name: "green", value: 0x4aa96c },
  { name: "blue", value: 0x4a8fd1 },
  { name: "violet", value: 0x8a6ad1 },
];

export function hex(color) {
  return "#" + ((color || 0) & 0xffffff).toString(16).padStart(6, "0");
}

const channels = (s) => [1, 3, 5].map((i) => parseInt(s.slice(i, i + 2), 16));
const toHex = (rgb) =>
  "#" + rgb.map((v) => Math.round(Math.min(255, Math.max(0, v)))
    .toString(16).padStart(2, "0")).join("");

const mix = (a, b, t) => {
  const [x, y] = [channels(a), channels(b)];
  return toHex(x.map((v, i) => v * t + y[i] * (1 - t)));
};

// WCAG relative luminance, then the candidate with the better contrast ratio.
// A fixed luminance threshold picks light text on the mixed yellow, where dark
// text is more than twice as legible.
const luminance = (s) => {
  const [r, g, b] = channels(s).map((v) => {
    const c = v / 255;
    return c <= 0.03928 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4);
  });
  return 0.2126 * r + 0.7152 * g + 0.0722 * b;
};
const contrast = (a, b) => {
  const [x, y] = [luminance(a), luminance(b)];
  return (Math.max(x, y) + 0.05) / (Math.min(x, y) + 0.05);
};

export function rowColors(color, base = ROW_BASE) {
  if (!color) return null;
  const bg = mix(hex(color), base, MIX);
  const fg = contrast(bg, FG_DARK) >= contrast(bg, FG_LIGHT) ? FG_DARK : FG_LIGHT;
  return { bg, fg, dim: mix(bg, fg, DIM) };
}
```

- [ ] **Step 4: Run the test to verify it passes**

```
cd host/data/ui && node --test cue_color.test.mjs
```

Expected: PASS, 6 tests.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/cue_color.mjs host/data/ui/cue_color.test.mjs
git commit -m "feat(ui): cue color palette with contrast-picked foreground"
```

---

### Task 4: `cue_status.mjs` — which markers a row shows

The status column replaces three mechanisms that fight a coloured row: the blue playhead background, the green bold text in the number cell and the red badges next to the name.

**Files:**
- Create: `host/data/ui/cue_status.mjs`
- Test: `host/data/ui/cue_status.test.mjs`

**Interfaces:**
- Consumes: nothing (plain data in, plain data out).
- Produces: `rowMarkers({ playhead, live, broken, armed })` → array of marker keys, in fixed render order: `"playhead"`, then one of `"running"` / `"paused"`, then `"broken"`, then `"disarmed"`. Task 7 maps the keys to glyphs.

- [ ] **Step 1: Write the failing test**

Create `host/data/ui/cue_status.test.mjs`:

```javascript
// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { rowMarkers } from "./cue_status.mjs";

test("a quiet row shows nothing", () => {
  assert.deepEqual(rowMarkers({}), []);
});

test("the playhead marker comes first", () => {
  assert.deepEqual(rowMarkers({ playhead: true, live: { paused: false } }),
    ["playhead", "running"]);
});

test("a paused instance is not a running one", () => {
  assert.deepEqual(rowMarkers({ live: { paused: true } }), ["paused"]);
});

test("broken and disarmed stack after playback", () => {
  assert.deepEqual(rowMarkers({ live: { paused: false }, broken: true, armed: false }),
    ["running", "broken", "disarmed"]);
});

test("armed defaults to true: only an explicit false disarms", () => {
  assert.deepEqual(rowMarkers({ armed: undefined }), []);
  assert.deepEqual(rowMarkers({ armed: false }), ["disarmed"]);
});
```

- [ ] **Step 2: Run the test to verify it fails**

```
cd host/data/ui && node --test cue_status.test.mjs
```

Expected: FAIL, cannot find module `./cue_status.mjs`.

- [ ] **Step 3: Write the module**

Create `host/data/ui/cue_status.mjs`:

```javascript
// SPDX-License-Identifier: GPL-3.0
// What the status column shows for a row. State used to be spread over the row
// background, the number cell's text colour and badges beside the name, all of
// which compete with a user-chosen row colour; here it is one ordered list of
// markers and the row background is left to the user.

export function rowMarkers({ playhead, live, broken, armed } = {}) {
  const out = [];
  if (playhead) out.push("playhead");
  if (live) out.push(live.paused ? "paused" : "running");
  if (broken) out.push("broken");
  if (armed === false) out.push("disarmed");
  return out;
}
```

- [ ] **Step 4: Run the test to verify it passes**

```
cd host/data/ui && node --test cue_status.test.mjs
```

Expected: PASS, 5 tests.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/cue_status.mjs host/data/ui/cue_status.test.mjs
git commit -m "feat(ui): pure module for the cue row status markers"
```

---

### Task 5: Colour picker in the inspector

Replaces the bare `<input type="color">` at `inspector.js:90-92`. Colour changes stop going through `edit_cue` and go through `color_cue`, so a group and its children move together in one undo step.

**Files:**
- Modify: `host/data/ui/inspector.js:14` (import), `:72-93` (`IdentityFields`)
- Modify: `host/data/ui/strings.json`
- Modify: `host/data/ui/styles.css` (append near the inspector rules)

**Interfaces:**
- Consumes: `PALETTE`, `hex` from Task 3; bridge command `color_cue` from Task 2.
- Produces: nothing other tasks import. The probe in Task 10 asserts on `.color-swatch` / `.color-swatch.none` / `.color-custom`.

- [ ] **Step 1: Add the strings**

In `host/data/ui/strings.json`, beside `"f_color"` (line 69):

```json
  "f_color_none": "None",
  "f_color_custom": "Custom",
```

- [ ] **Step 2: Write the picker**

In `host/data/ui/inspector.js`, extend the import list at line 14:

```javascript
import { chokeOptions } from "/choke_groups.mjs";
import { PALETTE, hex } from "/cue_color.mjs";
```

Add above `IdentityFields` (module scope — a component declared inside a render function is remounted on every draw and loses focus, the rule already written at `inspector.js:65-71`):

```javascript
// Colour goes through color_cue, not edit_cue: on a group the command carries
// the whole descendance, so clearing a twelve-cue group is one undo press.
function ColorField({ cue }) {
  const set = (color) => postCmd("color_cue", { cue_id: cue.id, color });
  return html`<div class="color-field">
    <button type="button" class=${"color-swatch none" + (cue.color ? "" : " on")}
      title=${S.f_color_none} onClick=${() => set(0)}></button>
    ${PALETTE.map((p) => html`<button type="button" key=${p.name}
      class=${"color-swatch" + (cue.color === p.value ? " on" : "")}
      style=${`background:${hex(p.value)}`} title=${p.name}
      onClick=${() => set(p.value)}></button>`)}
    <input type="color" class="color-custom" title=${S.f_color_custom}
      key=${cue.id + ":color:" + cue.color} value=${hex(cue.color)}
      onChange=${(e) => set(parseInt(e.target.value.slice(1), 16))} />
  </div>`;
}
```

Replace the colour `<label>` inside `IdentityFields` (`inspector.js:90-92`) with:

```javascript
    <label>${S.f_color}<${ColorField} cue=${cue} /></label>
```

- [ ] **Step 3: Style it**

Append to `host/data/ui/styles.css`:

```css
.color-field { display: flex; align-items: center; gap: 4px; flex-wrap: wrap; }
.color-swatch { width: 18px; height: 18px; padding: 0; border-radius: 3px;
  border: 1px solid var(--border); cursor: pointer; }
.color-swatch.on { border-color: var(--text); box-shadow: 0 0 0 1px var(--text); }
/* "no colour" is a swatch too, or it cannot be chosen at all */
.color-swatch.none { background: var(--row);
  background-image: linear-gradient(45deg, transparent 44%, var(--broken) 44%,
    var(--broken) 56%, transparent 56%); }
.color-custom { width: 26px; height: 20px; padding: 0; background: none;
  border: 1px solid var(--border); border-radius: 3px; cursor: pointer; }
```

- [ ] **Step 4: Run the UI suite**

```
cd host/data/ui && node --test *.test.mjs
```

Expected: PASS, still 156 (145 baseline + 6 + 5 from Tasks 3 and 4). No test covers `inspector.js` directly; the picker is exercised by the probe in Task 10.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/inspector.js host/data/ui/strings.json host/data/ui/styles.css
git commit -m "feat(ui): cue color palette picker posting color_cue"
```

---

### Task 6: The row wears the colour

**Files:**
- Modify: `host/data/ui/app.js:540-543` (colour computation), `:571-577` (the `<tr>` and the icon cell)
- Modify: `host/data/ui/styles.css:34-41`

**Interfaces:**
- Consumes: `rowColors` from Task 3.
- Produces: rows carry `--cue-bg` / `--cue-fg` / `--cue-fg-dim` when the cue has a colour, and no inline `background` ever. Tasks 7 and 8 build on those properties.

- [ ] **Step 1: Replace the tint computation**

In `host/data/ui/app.js`, add to the import block at the top (next to the other `/`-rooted module imports):

```javascript
import { rowColors } from "/cue_color.mjs";
```

Replace lines 539-542 (the comment, `color` and `rowStyle`):

```javascript
  // The colour rides on custom properties, never on an inline background: an
  // inline style beats every class, which is why the playhead row used to have
  // to drop the cue colour entirely.
  const paint = rowColors(cue.color);
  const rowStyle = paint
    ? `--cue-bg:${paint.bg};--cue-fg:${paint.fg};--cue-fg-dim:${paint.dim}` : "";
```

The stylesheet needs to know whether a row is coloured (the zebra must not alternate a chosen colour). Add a class rather than sniffing the `style` attribute with `[style*="--cue-bg"]`, which would silently stop matching the day the property order changes. In the `cls` array at line 538:

```javascript
  const cls = ["cue", isPlayhead ? "playhead" : "", live ? "running" : "",
               paint ? "colored" : ""].join(" ");
```

`cls` is built before `paint` today, so move the `paint` line above it.

- [ ] **Step 2: Drop the stripe**

In the icon cell (`app.js:575-577`), remove the `style` attribute — the left border existed to show the true colour when the row was only a faint wash, and the border edge is now needed by the playhead pointer:

```javascript
      <td class="cue-icon" data-icon=${iconKey} title=${iconKey}
        dangerouslySetInnerHTML=${{ __html: ICONS[iconKey] || ICONS.unknown }}></td>
```

- [ ] **Step 3: Teach the stylesheet the properties**

In `host/data/ui/styles.css`, replace lines 34-41 (`tr.cue` through `tr.cue.drop-into`):

```css
tr.cue { background: var(--cue-bg, var(--row)); color: var(--cue-fg, var(--text));
  cursor: default; position: relative; }
/* zebra only where the user has not chosen a colour: alternating a chosen
   colour would misreport it */
tr.cue:not(.colored):nth-child(odd) { background: var(--row-alt); }
body.dragging { user-select: none; }
tr.cue.drop-before td { box-shadow: inset 0 2px 0 0 var(--accent); }
tr.cue.drop-after td { box-shadow: inset 0 -2px 0 0 var(--accent); }
/* an accent wash would vanish under a strong row colour: outline instead */
tr.cue.drop-into td { box-shadow: inset 0 2px 0 0 var(--accent), inset 0 -2px 0 0 var(--accent); }
```

The green bold number (`tr.cue.running td:nth-child(2)`, old line 37) is **deleted**, not renumbered: it is one of the three state mechanisms the spec moves out of the row, and the status column takes it over in Task 7. Leave the `running` class on the `<tr>` — the drag and probe code keys off it.

Then make the descendants that hard-code their own colour derive from the row instead. Replace `td.target { color: var(--dim); }` (line 61), the icon cell colour (line 72) and the actions button colour (line 67):

```css
td.target { color: var(--cue-fg-dim, var(--dim)); }
```

```css
td.actions button { background: none; border: none; color: var(--cue-fg-dim, var(--dim));
  cursor: pointer; font-size: 11px; padding: 0 3px; visibility: hidden; }
```

The icon cell (line 72) and the group toggle (line 55):

```css
td.cue-icon { width: 1%; padding: 4px 6px; color: var(--cue-fg-dim, var(--dim));
  white-space: nowrap; }
```

```css
.group-toggle { cursor: pointer; margin-right: 4px; color: var(--cue-fg-dim, var(--dim)); }
```

The next-action dropdown needs **no change**: `.dd-cell .dd-btn` already declares `color: inherit` (line 296) and picks the row's `--cue-fg` up on its own. The spec lists it as pending; verify the declaration is still there and move on.

- [ ] **Step 4: Check the suite still passes**

```
cd host/data/ui && node --test *.test.mjs
```

Expected: PASS, 156.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/app.js host/data/ui/styles.css
git commit -m "feat(ui): paint the cue row from custom properties, not an inline tint"
```

---

### Task 7: Status column

**Files:**
- Modify: `host/data/ui/app.js` (import, `CueRow` cell, `<thead>` at `:645-652`, badges at `:597-598`)
- Modify: `host/data/ui/styles.css` (append)
- Modify: `host/data/ui/strings.json`

**Interfaces:**
- Consumes: `rowMarkers` from Task 4; `st.broken`, `st.live`, `isPlayhead`, `cue.armed` already in `CueRow`.
- Produces: a leading `<td class="cue-status">` on every row and a matching `<th></th>`. The probe in Task 10 asserts the column exists and holds the playhead marker.

- [ ] **Step 1: Add the strings**

In `host/data/ui/strings.json`, beside `"badge_broken"` (line 30):

```json
  "st_playhead": "playhead",
  "st_running": "running",
  "st_paused": "paused",
```

`badge_broken` and `badge_disarmed` stay: they become the titles of the status markers.

- [ ] **Step 2: Render the column**

In `host/data/ui/app.js`, extend the imports:

```javascript
import { rowMarkers } from "/cue_status.mjs";
```

Add at module scope, next to the other render helpers:

```javascript
// Glyphs are deliberately plain text: the codebase's SVG icon set is per cue
// type, and a state marker is not a cue type.
const STATUS_GLYPH = { playhead: "▶", running: "●", paused: "❚❚", broken: "✕", disarmed: "○" };
const STATUS_TITLE = {
  playhead: "st_playhead", running: "st_running", paused: "st_paused",
  broken: "badge_broken", disarmed: "badge_disarmed",
};
```

Inside `CueRow`, immediately before the icon cell, add:

```javascript
      <td class="cue-status">${rowMarkers(
        { playhead: isPlayhead, live, broken: st.broken.has(cue.id), armed: cue.armed })
        .map((m) => html`<span key=${m} class=${"st st-" + m}
          title=${S[STATUS_TITLE[m]]}>${STATUS_GLYPH[m]}</span>`)}</td>
```

Remove the two badges from the name cell (`app.js:595-596`), leaving:

```javascript
      <${EditCell} cue=${cue} field="name" start=${cue.name}
        onCommit=${(v) => commitCue({ name: v })}
        display=${html`${cue.name}`} />
```

Add the header cell in `CueList` (`app.js:646`), before the existing empty one:

```javascript
      <th></th>
      <th></th>
      <th>${S.col_number}</th><th>${S.col_name}</th>
```

- [ ] **Step 3: Style the column**

Append to `host/data/ui/styles.css`:

```css
td.cue-status { width: 1%; padding: 4px 2px 4px 5px; white-space: nowrap;
  font-size: 10px; line-height: 1; }
td.cue-status .st { margin-right: 2px; }
.st-playhead { color: var(--accent); }
.st-running, .st-paused { color: var(--running); }
.st-paused { color: var(--accent); }
.st-broken { color: var(--broken); }
.st-disarmed { color: var(--cue-fg-dim, var(--dim)); }
```

Delete the now-unused `.badge`, `.badge.broken` and `.badge.disarmed` rules (`styles.css:52-54`). Checked at plan time: the only uses in the tree are the two lines this task removes from `app.js`; the remaining `badge` hit is the word inside a comment at `styles.css:259`, unrelated.

- [ ] **Step 4: Run the suite**

```
cd host/data/ui && node --test *.test.mjs
```

Expected: PASS, 156.

- [ ] **Step 5: Commit**

```bash
git add host/data/ui/app.js host/data/ui/styles.css host/data/ui/strings.json
git commit -m "feat(ui): status column carries playback state out of the row background"
```

---

### Task 8: Playhead treatment

One treatment for every row, coloured or not: a 2 px accent outline plus a lift of whatever background that row already has.

**Files:**
- Modify: `host/data/ui/styles.css:36`

**Interfaces:**
- Consumes: `--cue-bg` from Task 6.
- Produces: nothing imported. Task 10's probe asserts the playhead row keeps its `--cue-bg`.

- [ ] **Step 1: Replace the playhead rule**

In `host/data/ui/styles.css`, replace `tr.cue.playhead { background: var(--playhead); }`:

```css
/* One treatment whether the cue has a colour or not: the background lifts from
   whatever base the row already has, so a coloured row keeps its colour. */
tr.cue.playhead { background: color-mix(in srgb, var(--cue-bg, var(--row)) 84%, #ffffff); }
tr.cue.playhead td { box-shadow: inset 0 2px 0 0 var(--accent), inset 0 -2px 0 0 var(--accent); }
tr.cue.playhead td:first-child { box-shadow: inset 0 2px 0 0 var(--accent),
  inset 0 -2px 0 0 var(--accent), inset 2px 0 0 0 var(--accent); }
tr.cue.playhead td:last-child { box-shadow: inset 0 2px 0 0 var(--accent),
  inset 0 -2px 0 0 var(--accent), inset -2px 0 0 0 var(--accent); }
```

Place these rules **before** the `drop-before` / `drop-after` / `drop-into` rules so a drag indicator still wins on the playhead row (equal specificity, later rule wins).

- [ ] **Step 2: Verify by reading the cascade**

Confirm in the file that the four `playhead` rules sit above the three `drop-*` rules. This is a stylesheet-only change with no Node coverage; it is validated by the probe (Task 10) and by the live smoke.

- [ ] **Step 3: Run the suite**

```
cd host/data/ui && node --test *.test.mjs
```

Expected: PASS, 156.

- [ ] **Step 4: Commit**

```bash
git add host/data/ui/styles.css
git commit -m "feat(ui): playhead is an accent outline over the row's own color"
```

---

### Task 9: Action Buttons obey the same contrast rule

`action_buttons.js:103` composes `--ab-tint` at full strength and `styles.css:248` uses it as the cell background with the text colour fixed — the same illegibility the rows had.

**Files:**
- Modify: `host/data/ui/action_buttons.js:103` and the cell `style` attribute
- Modify: `host/data/ui/styles.css:248` (`.ab-cell`) and `:256` (`.ab-num`)

**Interfaces:**
- Consumes: `rowColors` from Task 3.
- Produces: nothing imported.

- [ ] **Step 1: Compute the trio**

In `host/data/ui/action_buttons.js`, add the import beside the existing ones:

```javascript
import { rowColors } from "/cue_color.mjs";
```

Replace line 103:

```javascript
  const paint = cue && cue.color ? rowColors(cue.color) : null;
```

Then find the `style` attribute on the filled `.ab-cell` (search for `--ab-tint`) and replace whatever it sets with:

```javascript
    style=${paint ? `--ab-tint:${paint.bg};--ab-fg:${paint.fg};--ab-fg-dim:${paint.dim}` : ""}
```

Leave the tint variable named `--ab-tint`: the stylesheet already consumes it and the cells are a different surface from the rows.

- [ ] **Step 2: Consume them in the stylesheet**

In `host/data/ui/styles.css`, in `.ab-cell` (line 248) add the colour, and in `.ab-num` (line 256) switch the dim:

```css
.ab-cell { position: relative; border: 1px solid var(--border); border-radius: 6px;
  background: var(--ab-tint, var(--row)); color: var(--ab-fg, var(--text));
  display: flex; flex-direction: column;
  justify-content: center; align-items: center; overflow: hidden; padding: 4px;
  text-align: center; cursor: pointer; user-select: none; }
```

```css
.ab-num { font-size: 11px; color: var(--ab-fg-dim, var(--dim)); }
```

Also switch `.ab-ref` (line 260) to `var(--ab-fg-dim, var(--dim))` — it sits inside the tinted cell and has the same problem.

- [ ] **Step 3: Run the suite**

```
cd host/data/ui && node --test *.test.mjs
```

Expected: PASS, 156. `action_buttons.test.mjs` covers the pure `.mjs` module, not the `.js` renderer, so no case changes.

- [ ] **Step 4: Commit**

```bash
git add host/data/ui/action_buttons.js host/data/ui/styles.css
git commit -m "feat(ui): action button text follows the same contrast rule as rows"
```

---

### Task 10: `dev_server` support and the offline CDP probe

Without the `color_cue` branch in `dev_server.py` the probe cannot exercise the picker at all: the panel would post and nothing would change. Same extension every command since session 72 has needed.

**Files:**
- Modify: `host/tools/dev_server.py:428` (add the branch after `edit_cue`)
- Create: `tools/debug/probe_cue_color.py`

**Interfaces:**
- Consumes: everything from Tasks 5-9.
- Produces: `PROBE OK` on success.

- [ ] **Step 1: Teach `dev_server` the command**

In `host/tools/dev_server.py`, after the `edit_cue` branch (which ends at line 432 with `GENERATION += 1`):

```python
            elif cmd.get("cmd") == "color_cue":
                # Mirrors ColorCuesCommand: the whole subtree, so the probe can
                # check that colouring a group reaches its children.
                def _paint(cues, cue_id, color):
                    for c in cues:
                        if c["id"] == cue_id:
                            _paint_all([c], color)
                            return True
                        if _paint(c.get("children", []), cue_id, color):
                            return True
                    return False

                def _paint_all(cues, color):
                    for c in cues:
                        c["color"] = color
                        _paint_all(c.get("children", []), color)

                for lst in SNAPSHOT["show"]["lists"]:
                    if _paint(lst["cues"], cmd.get("cue_id", ""), cmd.get("color", 0)):
                        break
                GENERATION += 1
```

- [ ] **Step 2: Write the probe**

Create `tools/debug/probe_cue_color.py`. Copy the launcher block verbatim from `tools/debug/probe_inspector_groups.py:15-45` (server + Chrome + `Page.reload{ignoreCache:true}` + the wait for `tr.cue`; the reload is not optional — Chrome is started with the URL, so the first load happens before `setCacheDisabled` takes effect and a stale `strings.json` produces misleading failures), then:

```python
        # 1. The status column exists and is the first cell of every row.
        first = ev(ws, "document.querySelector('tr.cue td').className")
        assert first == "cue-status", f"first cell is not the status column: {first}"

        # 2. A colourless row carries no custom property and no inline background.
        style = ev(ws, "document.querySelector('tr.cue').getAttribute('style') || ''")
        assert "--cue-bg" not in style and "background" not in style, \
            f"uncoloured row is styled inline: {style}"

        # 3. Pick a palette swatch in the inspector and the row wears it.
        ev(ws, "document.querySelector('tr.cue').click(); true")
        time.sleep(0.6)
        swatches = ev(ws, "document.querySelectorAll('.color-swatch').length")
        assert swatches == 7, f"expected None + 6 palette swatches, got {swatches}"
        ev(ws, "document.querySelectorAll('.color-swatch')[1].click(); true")
        time.sleep(0.8)
        style = ev(ws, "document.querySelector('tr.cue').getAttribute('style') || ''")
        assert "--cue-bg" in style and "--cue-fg" in style, f"row not painted: {style}"
        assert "background:" not in style, f"row still painted inline: {style}"

        # 4. The playhead row keeps its colour (the old code dropped it).
        cls = ev(ws, "document.querySelector('tr.cue').className")
        assert "playhead" in cls, f"clicked row is not the playhead: {cls}"
        bg = ev(ws, "getComputedStyle(document.querySelector('tr.cue'))"
                    ".getPropertyValue('--cue-bg').trim()")
        assert bg, "playhead row lost its cue colour"

        # 5. The status column shows the playhead marker.
        marks = ev(ws, "[...document.querySelectorAll('tr.cue.playhead .cue-status .st')]"
                       ".map(e => [...e.classList].find(c => c.startsWith('st-'))).join(',')")
        assert "st-playhead" in marks, f"no playhead marker: {marks}"

        # 6. Colouring a group reaches its children, in one command.
        gid = ev(ws, """(() => {
          const rows = [...document.querySelectorAll('tr.cue')];
          const g = rows.find(r => r.querySelector('.group-toggle'));
          return g ? g.dataset.cueId : '';
        })()""")
        assert gid, "fixture has no group row"
        ev(ws, f"document.querySelector('tr.cue[data-cue-id=\\'{gid}\\']').click(); true")
        time.sleep(0.6)
        ev(ws, "document.querySelectorAll('.color-swatch')[4].click(); true")
        time.sleep(0.9)
        painted = ev(ws, f"""(() => {{
          const rows = [...document.querySelectorAll('tr.cue')];
          const i = rows.findIndex(r => r.dataset.cueId === '{gid}');
          const child = rows[i + 1];
          return child ? (child.getAttribute('style') || '') : 'no child row';
        }})()""")
        assert "--cue-bg" in painted, f"group child not coloured: {painted}"

        # 7. Clearing with the None swatch removes the properties again.
        ev(ws, "document.querySelectorAll('.color-swatch')[0].click(); true")
        time.sleep(0.8)
        style = ev(ws, f"document.querySelector('tr.cue[data-cue-id=\\'{gid}\\']')"
                       ".getAttribute('style') || ''")
        assert "--cue-bg" not in style, f"None did not clear the colour: {style}"

        print("PROBE OK")
```

Close with the same `finally` block as `probe_inspector_groups.py` (kill Chrome, kill the server).

- [ ] **Step 3: Run the probe**

```
python tools/debug/probe_cue_color.py
```

Expected: `PROBE OK`. If it fails on the swatch index, print `[...document.querySelectorAll('.color-swatch')].map(e => e.title)` and fix the index against the real order rather than loosening the assertion.

- [ ] **Step 4: Run every suite**

```
cd host/data/ui && node --test *.test.mjs
core\build\Debug\spectra-core-tests.exe
host\build\Debug\spectra-host-tests.exe
```

Expected: UI 156, core 246 cases, host 314 cases. Record the real numbers; do not assume.

- [ ] **Step 5: Commit**

```bash
git add host/tools/dev_server.py tools/debug/probe_cue_color.py
git commit -m "test(ui): CDP probe for cue color, status column and group coloring"
```

---

### Task 11: Build, deploy and live smoke

The spec leaves one question open that only the real panel can answer: whether the accent outline reads as clearly as today's solid blue playhead. Plan B is already decided — restore a solid playhead background, accepting that the selected cue loses its colour while selected.

**Files:** none (build and verification only).

- [ ] **Step 1: Rebuild the plugin**

The plan touches C++ (Tasks 1 and 2), so unlike the three previous UX plans this one needs a build:

```
set PATH=C:\Program Files\CMake\bin;%PATH%
cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs
```

Expected: clean build. Confirm the new command reached the binary before deploying:

```
strings host/build-plugin/RelWithDebInfo/spectra-obs.dll | grep -i "color_cue"
```

(If `strings` is unavailable, `grep -a "color_cue" host/build-plugin/RelWithDebInfo/spectra-obs.dll`.)

- [ ] **Step 2: Deploy**

Close OBS first — the dll is locked while it runs. Copy `spectra-obs.dll` to `%ProgramData%\obs-studio\plugins\spectra-obs\bin\64bit\` and the changed UI files (`app.js`, `inspector.js`, `action_buttons.js`, `styles.css`, `strings.json`, `cue_color.mjs`, `cue_status.mjs`) to `...\data\`. Archive each replaced file into `.archive/deploy-backups/2026-08-01-color/` — the project rule is archive, never delete. Verify by hash that repo and installed copies match.

- [ ] **Step 3: Live smoke in OBS**

Relaunch with `obs64.exe --disable-updater --remote-debugging-port=9222` (CWD in `...\bin\64bit`), then drive the panel over CDP (`suppress_origin=True`, target titled "Spectra"). Check, and report each as a separate result:

1. A coloured cue reads as its colour, not as a dark wash — the reported bug.
2. Text stays legible on the yellow swatch (the dark-text case) and on the violet (the light-text case).
3. The playhead row keeps its colour and is clearly identifiable. **This is the open question**; if it is not clear enough, apply plan B.
4. A running cue is visible from the status column with no help from the row background.
5. Colouring a group colours its children, and one undo clears all of them.
6. A broken cue shows the broken marker in the status column and no badge beside the name.

- [ ] **Step 4: Commit any smoke fixes separately**

```bash
git add <files>
git commit -m "fix(ui): <what the smoke found>"
```

---

## Self-review

**Spec coverage (§4):** palette of 6 + None + Custom (Task 5); full-strength row background replacing `${color}40` (Task 6); luminance-derived text (Task 3, consumed in 6 and 9); stripe removed (Task 6); group colouring as a core command (Tasks 1-2); status column (Task 7); progress bar untouched (no task edits `.progress`); colour never paints text or state (Tasks 6-7); `--cue-color`-style custom properties instead of inline background (Task 6 — the properties are named `--cue-bg`/`--cue-fg`/`--cue-fg-dim`, computed in JS because the foreground choice cannot be expressed in CSS); descendants that hard-coded `--dim` rederived (Task 6); `.drop-into` turned into an outline (Task 6); zebra only for uncoloured rows (Task 6); Action Buttons under the same rule (Task 9); playhead outline + pointer + lift (Tasks 7-8); the open playhead question deferred to the live smoke with plan B recorded (Task 11).

**Spec correction:** §4 claims the status column forces a change to `EditCell`'s width freeze (`app.js:470`). It does not — the freeze reads the width of the cell being edited, not a column index. No task changes it.

**Verification the slice drags:** `dev_server.py` extended for the new command (Task 10). `layout.test.mjs` is not touched by this plan (it changed in plan 2). `action_buttons.test.mjs` and `cue_icons.test.mjs` cover pure modules this plan does not change.
