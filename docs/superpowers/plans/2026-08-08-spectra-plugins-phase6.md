# Phase 6 — Declarative axes, reference plugin, documentation — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Close the plugin system. A plugin can declare a trigger and a feedback binding that the **host** owns, so they keep working with the panel closed; a manifest can declare which capabilities it uses and be refused legibly when one is missing; `ctx.store` becomes the sugar the spec always promised; the repo ships a reference plugin; and the three stale documents are corrected.

**Architecture:** A pure `DeclarationTable` holds what plugins declared, indexed by `(plugin, id)`. A `DeclareCapability` validates on the Qt thread and mutates the table through an injected `post`, so the table is only ever touched on the **engine thread** — the same thread `dispatch_trigger` and `FeedbackDriver::reevaluate` already run on. The capability honours only the plugin axis of `Capability::release`, which is what makes a declaration outlive the panel that made it.

**Tech Stack:** C++17, Catch2 (amalgamated), nlohmann::json, Qt6 Core (`QMetaObject::invokeMethod` only, indirectly), Node 20 (`node --test`) for the pure JS, Python 3 for `dev_server` and the CDP probe.

**Spec:** `docs/superpowers/specs/2026-08-03-spectra-plugin-system-design.md`, revision `[s90]`. Every `[hueco N]` below points at row N of one of the two tables in "Revisión 2026-08-08".

## Global Constraints

- Build: CMake is not on the session PATH — prepend `C:\Program Files\CMake\bin`. Use absolute `-S`/`-B` paths; the shell CWD varies between calls.
- Host tests: `cmake -S host -B host/build` + `cmake --build host/build --config Debug`, run `host\build\Debug\spectra-host-tests.exe`.
- **Baselines before this plan**: host **1818 assertions in 447 test cases**; core **916/246**; UI **220 tests in 29 files**. They only go up.
- A comma inside a Catch2 `TEST_CASE` name breaks the filter. Prefer running the whole suite and reading the totals.
- Every file starts with `// SPDX-License-Identifier: GPL-3.0` (`.cpp`/`.h`/`.js`/`.mjs`) or `# SPDX-License-Identifier: GPL-3.0` (`.py`).
- Comments explain *why*, in English, and never name other products.
- Commits: English, conventional prefixes, one per task minimum. Always on `master`, never a feature branch.
- Error strings come from the shared vocabulary in `capability_registry.h` only.
- **Declarations are not panel-ledger contributions.** `createContext`'s `dispose()` must NOT remove them — that is the whole point. Only `disable_plugin` / `reload_plugin` clear them, through `caps_.release("", id)`.
- **Namespacing is host-side.** The panel sends the plugin's raw id; the host stores `(plugin, id)` and the driver reads `plugin + ":" + id`. One place, not two.
- Do **not** add `declare` to `plugin_capability_needs_loopback` (`bridge_routes.cpp:127`) [hueco 18]. It is an allow-list; absence is what keeps it reachable from the LAN, which is the decided behaviour.

## Defects found in this plan before executing it

Gap-hunt over the plan itself, the s88/s89 habit. Five, corrected in place above; the first is the one that would have cost a session.

| # | Defect | Where |
|---|---|---|
| 1 | Probe check 7 conflated two opposite behaviours — the JS `dispose()` must **keep** declarations, `disable_plugin` must **clear** them. As written it would have failed against correct code or passed against broken code, depending on which route it took | Task 10 |
| 2 | The dev server has no `release`, so the "clearing" half of that check would have measured a stand-in that never clears: a probe passing on the fixture, the s86 trap | Task 8 |
| 3 | The live smoke's headline check — declare, close the panel, note still fires — was routed through the dock, which s88 recorded as unclosable from CDP. Rerouted to the LAN window, which `declare` is reachable from by decision | Task 12 |
| 4 | "Cross-check so the lists cannot drift" was a wish, not a test. Replaced by the enforceable property: every kind the validator accepts must yield a non-empty `cmd` from `action_to_command` | Task 1 |
| 5 | `FeedbackDriver` already has two constructors and the tests use the shorter one; a third overload would make every call site choose. Setter instead | Task 4 |

## File Structure

| File | Responsibility |
|---|---|
| `host/include/spectra_host/declarations.h` (create) | `DeclaredTrigger`, `DeclaredFeedback`, `DeclarationTable`, the two kind validators. Pure. |
| `host/src/declarations.cpp` (create) | Its implementation. Compiled into both targets. |
| `host/include/spectra_host/declare_capability.h` (create) | `DeclareCapability`. |
| `host/src/declare_capability.cpp` (create) | Dispatch, validation, `release` on the plugin axis only. |
| `host/tests/test_declarations.cpp` (create) | Table + validators. |
| `host/tests/test_declare_capability.cpp` (create) | Dispatch, limits, ownership axes. |
| `host/src/trigger_dispatch.cpp` (modify) | Walk declared triggers after show triggers. |
| `host/include/spectra_host/bridge_commands.h` (modify) | `BridgeContext` gains `declarations`. |
| `host/src/feedback.cpp` / `feedback.h` (modify) | Walk declared feedback; address by port name. |
| `host/src/plugin_manifest.cpp` / `.h` (modify) | `capabilities` field. |
| `host/src/plugin_registry.cpp` / `.h` (modify) | Validate it against the known names; expose in JSON. |
| `host/data/ui/plugin_api.js` (modify) | `declareTrigger`, `declareFeedback`, `undeclare`, `store`. |
| `host/data/ui/plugin_manifest.mjs` (modify) | Carry `capabilities` through, if the panel reads it. |
| `host/src/plugin_main.cpp` (modify) | Global table, `caps.add("declare", …)`, wire the three readers. |
| `host/tools/dev_server.py` (modify) | Fake `declare` for the offline probe [hueco: Verificación]. |
| `host/tools/fixtures/plugins/probe-plugin/main.mjs` (modify) | Probe hooks. |
| `examples/shot-log/` (create) | The reference plugin, tracked. |
| `tools/debug/probe_plugins_phase6.py` (create) | The offline CDP probe. |
| `documentation/plugin-api.md` (rewrite) | Stale since the phase 2 commit. |
| `documentation/control-api.md` (modify) | The `plugin_call` row is false. |
| `documentation/manual/11-plugins.md` (create) | The operator's page. |
| `documentation/manual/03-interface.md`, `README.md` (modify) | Plugins section, index. |

---

### Task 1: `DeclarationTable` and the two validators

**Files:** create `host/include/spectra_host/declarations.h`, `host/src/declarations.cpp`, `host/tests/test_declarations.cpp`; modify `host/CMakeLists.txt` (both targets).

**Interfaces:**
- Produces: `DeclaredTrigger{plugin,id,source,action}`, `DeclaredFeedback{plugin,id,state,port_name,type,channel,number,on_value,off_value}`, `DeclarationTable::{set_trigger,set_feedback,remove,remove_plugin,triggers,feedback,count_for}`, `trigger_source_kind_valid`, `trigger_action_kind_valid`, `kMaxDeclarationsPerPlugin`.
- Consumes: `spectra::TriggerSource`, `TriggerAction`, `FeedbackState` from `spectra/show.h` — reused as **types**, never persisted [hueco 13].

- [ ] **Step 1: Write the failing tests** in `test_declarations.cpp`:
  - `set_trigger` twice with the same `(plugin, id)` leaves **one** entry, the second [hueco 2].
  - Same `id` under two different plugins is two entries.
  - `remove_plugin("a")` leaves `b`'s entries untouched.
  - `count_for` refuses past `kMaxDeclarationsPerPlugin` and the table stays at the cap [hueco 15].
  - `trigger_source_kind_valid`: true for `midi_note`/`midi_cc`/`midi_pc`/`osc`, false for `""` and `"note"` [hueco 14].
  - `trigger_action_kind_valid`: true for `transport`/`cue`/`action_button`/`command`, false otherwise.
  - **The anti-drift test has to be enforceable, not a note.** "Cross-check against `action_to_command`" is a wish; a test is: **for every kind the validator accepts, `action_to_command` returns an object with a non-empty `cmd`**. That is the property that matters — a kind the validator blesses and the dispatcher then drops on `cmd.empty()` (`trigger_dispatch.cpp:62`) is a declaration accepted at the door and silently dead at the show, which is [hueco 14] reappearing one layer up.
  - `key()` yields `plugin + ":" + id` [hueco 6].

- [ ] **Step 2: Implement** the header and `.cpp`. A `std::vector` per kind with linear find is right: the cap is small and the read path walks the whole thing anyway.

- [ ] **Step 3: Verify** — whole host suite green, assertions above 1818.

- [ ] **Step 4: Commit** — `feat(plugins): a host-side table for what plugins declare`

---

### Task 2: `DeclareCapability`

**Files:** create `host/include/spectra_host/declare_capability.h`, `host/src/declare_capability.cpp`, `host/tests/test_declare_capability.cpp`; modify `host/CMakeLists.txt`.

**Interfaces:**
- Produces: `DeclareCapability(DeclarationTable*, Post)` where `Post = std::function<void(std::function<void()>)>`.
- Methods: `trigger`, `feedback`, `undeclare`, plus the registry's universal `close` (a no-op here — a declaration is not a ref).

- [ ] **Step 1: Write the failing tests.** Inject a synchronous `post` (calls the job immediately) so the tests stay deterministic:
  - `trigger` with a good body lands in the table under `(plugin, id)`.
  - Missing `id` → `bad_args`; unknown `source.kind` → `bad_args` naming the field; unknown `action.kind` → `bad_args` [hueco 14].
  - `feedback` with `state.kind` outside `cue`/`transport`/`action_button` → `bad_args`; empty `port` → `bad_args`.
  - Past the cap → `too_large` [hueco 15].
  - Unknown method → `unknown_method`.
  - **`release("client-1", "")` changes nothing** — a panel leaving keeps declarations alive [hueco 1].
  - **`release("", "plug-a")` removes every declaration of `plug-a` and none of `plug-b`** [hueco 1].
  - **Validation happens before the post**: with a `post` that never runs the job, a bad body still answers `bad_args` and a good body still answers `ok` [hueco 4].

- [ ] **Step 2: Implement.** Validate synchronously against the pure helpers; mutate inside the posted lambda. `release` also posts — note in a comment that this leaves a one-hop window in which a disabled plugin's trigger can still fire, which is accepted rather than paying a lock on the show thread [hueco 19].

- [ ] **Step 3: Verify** — whole suite.

- [ ] **Step 4: Commit** — `feat(capabilities): declare, owned by the plugin and not by the panel`

---

### Task 3: `dispatch_trigger` reads declarations

**Files:** modify `host/include/spectra_host/bridge_commands.h`, `host/src/trigger_dispatch.cpp`, `host/tests/test_trigger_dispatch.cpp`.

- [ ] **Step 1: Write the failing tests:**
  - A declared trigger matching the inbound source fires its command.
  - A show trigger and a declared trigger on the same source both fire (sources may be shared, and this is the intended behaviour).
  - `ctx.declarations == nullptr` dispatches show triggers exactly as before — every existing test constructs `BridgeContext` without the new field and must keep passing.
  - Learn mode captures and dispatches nothing, declared included.
  - The loopback gate applies to a declared `command` action just as it does to a show one (`!msg.from_loopback && command_needs_loopback(cmd)`).

- [ ] **Step 2: Implement.** Add `DeclarationTable* declarations{nullptr};` as the **last** member of `BridgeContext` so the existing aggregate initialisations (`plugin_main.cpp:359` and the tests) keep compiling. Walk the declared list after the show list, same body.

- [ ] **Step 3: Verify** — whole suite.

- [ ] **Step 4: Commit** — `feat(triggers): dispatch what plugins declared, alongside the show's`

---

### Task 4: `FeedbackDriver` reads declarations

**Files:** modify `host/include/spectra_host/feedback.h`, `host/src/feedback.cpp`, `host/tests/test_feedback_runtime.cpp`.

- [ ] **Step 1: Write the failing tests** against `FakeMidiSender`:
  - A declared feedback whose state is active sends its on-value **through `send_raw`, with the port name**, not through `send` with a destination id [hueco 13].
  - Its cache key is `plugin:id`, so a show binding with the id `x` and a declared one with the id `x` do not shadow each other [hueco 6].
  - `reevaluate(reset=true)` resends declared feedback too — the `show_loaded` path [hueco 16].
  - A null table leaves current behaviour untouched.

- [ ] **Step 2: Implement.** `FeedbackDriver` gains the table through a **setter**, not a third constructor: it already has two (live and test-only, `feedback.h`), and the tests build it as `FeedbackDriver drv{midi}` (`test_feedback_runtime.cpp:72`). A third overload would make every existing call site choose. Factor the per-binding body (evaluate → diff against `last_` → encode → send) so the show loop and the declared loop share it and cannot drift; the only difference is `send` vs `send_raw`. `FakeMidiSender` already records `send_raw` separately in `raw` (`fake_midi_sender.h`), so the test can assert the port name without touching the fake.

- [ ] **Step 3: Verify** — whole suite.

- [ ] **Step 4: Commit** — `feat(feedback): light surfaces from plugin declarations`

---

### Task 5: `capabilities` in the manifest

**Files:** modify `host/include/spectra_host/plugin_manifest.h`, `host/src/plugin_manifest.cpp`, `host/include/spectra_host/plugin_registry.h`, `host/src/plugin_registry.cpp`, `host/tests/test_plugin_manifest.cpp`, `host/tests/test_plugin_registry.cpp`.

- [ ] **Step 1: Write the failing tests:**
  - Manifest without `capabilities` parses fine — the field is optional.
  - `capabilities: "udp"` (not an array) → error naming the field; `["udp", 3]` → error.
  - `scan_plugins` with `known = {"udp","store"}` and a manifest asking for `["udp","laser"]` → `loadable:false`, error naming `laser`.
  - Same manifest with `known` empty (no registry wired) → **loadable**. An unwired registry must not brick every plugin.
  - `plugins_json` carries `capabilities`.

- [ ] **Step 2: Implement.** `PluginManifest.capabilities` as `std::vector<std::string>`; shape validation in `parse_plugin_manifest` (pure, no registry); name validation in `inspect`, which gains the known-name list through a new `scan_plugins` parameter.

- [ ] **Step 3: Verify** — whole suite.

- [ ] **Step 4: Commit** — `feat(plugins): manifests declare the capabilities they use`

---

### Task 6: The panel surface

**Files:** modify `host/data/ui/plugin_api.js`; modify `host/data/ui/plugin_manifest.mjs` only if it filters manifest fields.

- [ ] **Step 1: Implement** on `ctx`:
  - `declareTrigger({ id, source, action })` → `invoke("declare", "trigger", …)`.
  - `declareFeedback({ id, state, port, type, channel, number, on_value, off_value })` → `invoke("declare", "feedback", …)`.
  - `undeclare(id)` → `invoke("declare", "undeclare", { id })`.
  - `store` as a frozen object with `get()` / `set(data)` over `capability('store')` [hueco 8].
  - All four go through the existing `guard`, so calling them after `deactivate` throws with the name, like every other contribution.

- [ ] **Step 2: Comment the asymmetry where it will be read.** Above the three declare methods: these are the only `ctx` calls whose effect **survives** `dispose()`, because the host owns them and only `disable_plugin` clears them. A reader who assumes the ledger reverts everything is otherwise correct everywhere else in this file.

- [ ] **Step 3: Verify** — `cd host/data/ui && node --test *.test.mjs` still 220/29 (this file is not importable in Node; the probe covers it).

- [ ] **Step 4: Commit** — `feat(plugins): declareTrigger, declareFeedback and ctx.store`

---

### Task 7: Wiring

**Files:** modify `host/src/plugin_main.cpp`.

- [ ] **Step 1: Implement:**
  - A file-scope `DeclarationTable g_declarations;`.
  - `caps.add("declare", std::make_unique<DeclareCapability>(&g_declarations, post_to_engine));` where `post_to_engine` is the `g_engine->post` lambda already used for `MidiCapability`.
  - `BridgeContext` at `plugin_main.cpp:359` gains `&g_declarations`.
  - `FeedbackDriver` gains it.
  - `set_plugins_provider` passes `g_bridge->capabilities().names()` as the known list. **It can:** the provider is a lambda evaluated per request, so it runs long after the capability block, even though it is *installed* before it (`:274` vs `:292`).

- [ ] **Step 2: Verify** — configure and build the plugin target:
  `cmake --build host/build-plugin --config RelWithDebInfo --target spectra-obs`

- [ ] **Step 3: Commit** — `feat(plugins): wire the declaration table into the host`

---

### Task 8: `dev_server` fakes `declare`

**Files:** modify `host/tools/dev_server.py`, `host/tools/fixtures/plugins/probe-plugin/main.mjs`.

- [ ] **Step 1: Implement.** Add `declare` to the allow-list at `dev_server.py:95` and a handler keeping an in-process dict keyed by `(plugin, id)`, mirroring the real validation: `bad_args` for the same bodies, `too_large` past the cap, and **no removal on client departure**. Expose the current table on a dev-only read so the probe can assert content rather than absence.

- [ ] **Step 1b: And `disable_plugin` has to clear it there too**, or probe check 7 cannot exist. The dev server fakes the lifecycle commands but has no `CapabilityRegistry` and therefore no `release`, so the half of the check that asserts clearing would measure a stand-in that never clears — it would pass against any code at all, which is the s86 trap (a probe measuring the fixture). Wire the fake `disable_plugin` and `reload_plugin` to drop that plugin's rows, which is what `caps_.release("", id)` does in the host.

- [ ] **Step 2: Add probe hooks** to the fixture plugin: declare a trigger, declare a feedback, undeclare, read back, and a hook that reports what `ctx.store` returned. Keep the counters the existing hooks already use.

- [ ] **Step 3: Commit** — `test(probe): dev_server fakes the declare capability`

---

### Task 9: The reference plugin

**Files:** create `examples/shot-log/manifest.json`, `examples/shot-log/main.mjs`, `examples/shot-log/shot_list.mjs`, `examples/shot-log/shot_list.test.mjs`, `examples/shot-log/README.md`.

- [ ] **Step 1: Write `shot_list.test.mjs` first.** `shot_list.mjs` is the pure half [hueco: Plugin de referencia]: append an entry, trim to N, change N and re-trim, ignore events that are not cue starts. It takes no `ctx`, so Node can import it — which `main.mjs` cannot [s88].

- [ ] **Step 2: Implement `main.mjs`**: sidebar view listing the cues fired this session, a command that empties it, a settings view with how many to remember, `ctx.store` for that number, `ctx.onEvent` for the feed. Imports Preact and htm **from `/vendor/`** — the whole reason a reference plugin exists is to show that.

- [ ] **Step 3: `manifest.json`** with `"capabilities": ["store"]`, exercising task 5 for real.

- [ ] **Step 4: `README.md`** — what it demonstrates and the one-line install (copy the folder into the plugins dir). It is **not** in `enabled_plugins` until someone flips the switch.

- [ ] **Step 5: Verify** — `cd examples/shot-log && node --test *.test.mjs`.

- [ ] **Step 6: Commit** — `feat(examples): shot-log, the reference plugin`

---

### Task 10: The offline probe and the negative check

**Files:** create `tools/debug/probe_plugins_phase6.py`.

- [ ] **Step 1: Write the probe.** It starts its own `dev_server` [s85] and asserts, through the real panel:
  1. `ctx.declareTrigger` reaches the host and the table holds it.
  2. Declaring the same id twice leaves one entry [hueco 2].
  3. A bad `source.kind` answers `bad_args` and the table is unchanged.
  4. `ctx.declareFeedback` lands with its port name.
  5. `undeclare` removes it.
  6. Past the cap, `too_large`.
  7. **Two separate checks, because "deactivating" means two different things and conflating them would assert the wrong one.** The panel-side `dispose()` (what the plugin host runs when it drops an instance) **must leave declarations standing** — that is [hueco 1] and the whole design. The bridge command `disable_plugin` **must clear them**, because it reaches `caps_.release("", id)`. A single check phrased as "deactivating leaves them in place" would fail against correct code the moment it went through the plugins-screen switch, and pass against broken code if it went through the JS path. Drive each one by its own route and assert opposite outcomes.
  8. `ctx.store.get()` / `set()` round-trip through the sugar [hueco 8].
  9. A manifest naming an unknown capability appears with `loadable:false` and the name in the reason.
  - Header states plainly what it does **not** measure: it does not touch `dispatch_trigger`, `FeedbackDriver` or a MIDI port — those are host tests and the live smoke.
  - Every `window.__…` read defaults with `|| 0` [s84]; every evaluate keeps `timeout: 8000` [s85]; port `:8765` is the dev server, `:9333` is CDP [s85].

- [ ] **Step 2: Negative check.** `python tools/debug/negcheck.py <sha> tools/debug/probe_plugins_phase6.py host/data/ui host/tools/dev_server.py` — **both** paths [s90]: the product is half panel and half host, and offline the host's stand-in is `dev_server.py`. Never `host/tools/fixtures/` [s81]. Commit first: `negcheck` refuses to start on a dirty path, which is the s85 guard working.

- [ ] **Step 3: Record** how many checks fall against the old tree. Predict before running, then compare — in s88 the prediction was 2 and 16 fell, and the gap taught that one check was passing on nothing.

- [ ] **Step 4: Commit** — `test(probe): offline probe for the declarative axes`

---

### Task 11: Documentation

**Files:** rewrite `documentation/plugin-api.md`; modify `documentation/control-api.md`, `documentation/manual/03-interface.md`, `documentation/manual/README.md`; create `documentation/manual/11-plugins.md`.

- [ ] **Step 1: Rewrite `plugin-api.md`.** It is not incomplete, it is **wrong**: its "Not available yet" table lists phases 3, 4 and 5 as unbuilt [hueco 9]. New content: the capability catalogue (nine names) with its methods, the shared error vocabulary, the size ceilings and why there are two, the event queue and `payload.dropped`, `ctx.local`, the loopback gate per capability, `ctx.store`, the declarative axis with its rule and its **three limits** [huecos 5, 7, 12], safe mode, and the manifest's `capabilities`.

- [ ] **Step 2: Fix `control-api.md`.** The `plugin_call` row says "Dispatch is not implemented yet" — false since s86 — and omits `client` and `ref` [hueco 21].

- [ ] **Step 3: Write `manual/11-plugins.md`** for the operator, not the author: what a plugin is, install by copying a folder, the Plugins section of Settings, that enabling is booth-only, safe mode and how to reach it, and that a broken plugin is reported and left running for the person in front to decide.

- [ ] **Step 4: Fix `03-interface.md:104`** — the Application block lists only **Network**; the Plugins section has existed since s85 [hueco 22]. Add `11-plugins.md` to `manual/README.md`.

- [ ] **Step 5: Audit each document twice** before committing, the s76 rule: pass one for filler, pass two for provenance — every claim traced to code read this session or to a command run this session.

- [ ] **Step 6: Commit** — `docs: capabilities, declarations and the plugins page`

---

### Task 12: Live smoke

- [ ] **Step 1: Deploy** to `%ProgramData%\obs-studio\plugins\spectra-obs\`, archiving the replaced files to `.archive/deploy-backups/2026-08-08-plugins-phase6/`. Install `examples/shot-log/` into the plugins config dir.

- [ ] **Step 2: Relaunch OBS** with `--disable-updater --remote-debugging-port=9222`, CWD in `...\bin\64bit`. Reload the panel with `Page.reload{ignoreCache:true}` — the CEF caches [s33].

- [ ] **Step 3: What only the live run can show**, and the reason each is here:
  - A declared trigger firing from a **real MIDI note** through loopMIDI [s75], hitting GO.
  - **The panel then closed, and the same note still firing it** — the entire point of the phase, and unreachable offline. **Route it through the LAN panel, not the dock.** s88 recorded that the dock cannot be closed from CDP, so "declare from the dock, close the dock" is not executable and the headline check of this phase would quietly become "declared, then nothing". A second window on the LAN URL closes fine, and `declare` is reachable from the LAN by decision [hueco 18], so: declare there, close that window, send the note, watch GO. If it turns out the dock must be the declarer, the fallback is `Page.navigate` to `about:blank` on the dock target, which ends that panel's session as far as presence is concerned — but prefer the LAN window, because closing a window is what an operator actually does.
  - A declared feedback lighting a real port by name.
  - Disabling the plugin, and the note going dead.
  - **Two panels**: both activate, the declaration is single, one GO per note; closing one changes nothing.
  - Safe mode with the plugin enabled: no view, declaration still live, switch still works [hueco 17].
  - `shot-log` painting in the sidebar, its command clearing, its setting surviving a reload.
  - A manifest naming a bogus capability, listed with its reason.

- [ ] **Step 4: Note the honest limit** the smoke cannot reach, whatever it turns out to be, the way s88 recorded the presence-grace path.

- [ ] **Step 5: Close clean** — OBS closed, test plugin archived, `enabled_plugins` back to `[]`.

- [ ] **Step 6: Commit** — `docs: record phase 6`
