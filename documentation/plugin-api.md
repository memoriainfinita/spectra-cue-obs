# Spectra Plugin API

A Spectra plugin is a folder with a manifest and one ES module. The panel imports
that module and calls `activate(ctx)`; everything the plugin registers through
`ctx` is undone by Spectra when the plugin is switched off.

This reference is verified against the source, not against design docs. Anchors:
`host/src/plugin_manifest.cpp`, `host/src/plugin_registry.cpp`,
`host/src/capability_registry.cpp`, `host/src/declare_capability.cpp`,
`host/data/ui/plugin_host.js`, `host/data/ui/plugin_api.js`.

For the commands and routes a plugin can drive, see `control-api.md`. For a
working plugin to read, see `examples/shot-log/`.

## Where a plugin lives

```
<module config dir>/plugins/<id>/
    manifest.json
    main.mjs
```

The module config directory is the one that already holds `settings.json` and
`logs/`. Spectra creates `plugins/` on load if it is not there.

Installing a plugin is copying its folder in. Uninstalling is deleting it: a
plugin's own data lives inside its folder, so nothing is left behind elsewhere.

Which plugins are switched on is stored in `settings.json` under
`enabled_plugins`. It belongs to the machine, not to the show — opening a show
never turns software on.

## `manifest.json`

```json
{
  "id": "shot-log",
  "name": "Shot log",
  "version": "1.0.0",
  "author": "someone",
  "description": "Lists the cues fired this session",
  "entrypoint": "main.mjs",
  "api": 1,
  "min_spectra": "0.1.0",
  "capabilities": ["store"]
}
```

| Field | Required | Notes |
|-------|----------|-------|
| `id` | yes | Lowercase letters, digits and dashes. It is a folder name and a URL segment, so it cannot carry a separator. Must match the folder. |
| `name`, `version` | yes | Shown on the plugins screen. |
| `entrypoint` | yes | A relative path inside your folder, forward slashes, no `..`, no leading slash, no drive letter. |
| `api` | yes | The plugin contract version. This build implements **1**; anything else is refused with the number in the reason. |
| `author`, `description` | no | Shown on the plugins screen. |
| `min_spectra` | no | Dotted compare against the app version. Absent means no floor. |
| `capabilities` | no | Host capabilities you use, by name. |

**`capabilities` is not a permission.** Nothing consults it at call time: declare
nothing and call `udp`, and `udp` still works. What it does is fail early and
legibly — the scan checks each name against what this build actually registers,
and an unknown one makes the plugin unloadable with the name in the reason. That
turns "this Spectra does not have what I need" into a line on the plugins screen
when you install, instead of an `unknown_capability` in the middle of a show. It
is the same job `api` and `min_spectra` already do.

There is deliberately no way to ask, at runtime, what capabilities exist. A list
you can query invites branching on it, and it changes between versions; a field
in the manifest is written once, is readable by whoever installs the plugin, and
is checked by the machine.

## The entrypoint

An **ES module**, not a bundle. The panel is ESM throughout and the browser
inside OBS supports it, so a plugin can be one hand-written `.mjs` file with no
build step at all. That is what makes it editable: open the file, change it,
reload the plugin.

```js
export function activate(ctx) { … }   // may be async
export function deactivate() { … }    // optional
```

### Import Preact and htm from `/vendor/`

```js
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
```

Never bundle your own copy. Two Preact instances in one page make hooks fail in
ways that do not point at the cause.

### Keep your logic out of the entrypoint

`main.mjs` receives `ctx` and imports by absolute URL, so Node cannot load it and
nothing inside it can be unit tested. Put anything that is a decision rather than
a rendering in a plain sibling module with no imports, and test that.
`examples/shot-log/` is laid out this way for exactly this reason.

## The context object

Everything registered through `ctx` is written to Spectra's ledger and reverted
when the plugin is disabled or reloaded — **except the three declare methods**,
which are the whole point of that exception and are described in their own
section. You do not clean up what you registered through `ctx`; `deactivate()` is
for whatever you built on your own.

### Contributions

| Call | What it does |
|------|--------------|
| `ctx.addCommand({ id, label, run })` | Registers a named action. `run` must be a function. |
| `ctx.addView({ id, label, slot, render })` | Registers a view. `slot` is one of `sidebar`, `bottom`, `settings`; anything else throws naming the slot. `render({ st })` must be a function. |
| `ctx.onEvent(handler)` | Called with every event from the show. |
| `ctx.registerInterval(handle)` | Hand it what `setInterval` returned; Spectra clears it on unload. Returns the handle. |
| `ctx.registerDomEvent(target, type, fn, opts)` | Adds the listener and removes it on unload. |

Each contribution is addressed as `<pluginId>:<contributionId>`, so two plugins
can both register a `clear` command without colliding. Registering the same id
twice within one plugin throws, naming the key.

A view that throws is replaced by a notice and the rest of the panel stays alive.

### The show

| Call | What it does |
|------|--------------|
| `ctx.command(cmd, args)` | Sends a bridge command. The vocabulary is `control-api.md`. |
| `ctx.show()` | The current show snapshot the panel holds. |

### Panel surface

| Call | What it does |
|------|--------------|
| `ctx.id` | Your plugin id. |
| `ctx.local` | `true` when this panel is served over loopback, from the machine running OBS. |
| `ctx.notice(message, severity)` | A toast. `info` (default) clears itself after 3 s; `error` stays until dismissed. |
| `ctx.report(message)` | Writes a line to the Log tab as an error, with your plugin id in front. |
| `ctx.ui` | `{ h, html, icon, Dropdown, Modal, strings() }` — the panel's own Preact, its tagged-template `html`, its icon set, its dropdown and dialog components, and the current UI strings. |
| `ctx.store` | Your own `data.json`. `await ctx.store.get()` and `await ctx.store.set(obj)`. |

`ctx.local` matters because `fs`, `process` and `serial` are refused from
anywhere but loopback. A plugin that checks it can degrade on purpose instead of
finding out by failing. It is a boolean and not a list of reachable names, on
purpose — see `capabilities` above.

## Capabilities

Things the panel's JavaScript cannot do by itself: there is no Node in here, so a
plugin cannot open a socket, run a program or read a file without the host.

```js
const udp = ctx.capability("udp");
await udp.send({ host: "10.0.0.7", port: 6454, data: [65, 114] });
```

Two shapes. A **one-shot** call returns its result. A call that **opens
something** takes a handler as its second argument, returns `{ ref }`, and
delivers everything afterwards to that handler:

```js
const { ref } = await udp.listen({ port: 5568 }, (payload) => { … });
await udp.close({ ref });
```

`close({ ref })` works on every capability — one verb to learn.

| Capability | Methods | Reachable from the LAN |
|------------|---------|------------------------|
| `obs` | `enumerate`, `source_kinds`, `last_recording`, `set_scene`, `set_source_visible`, `set_muted`, `set_filter_enabled`, `trigger_transition`, `set_recording`, `set_streaming`, `trigger_hotkey`, `create_source`, `remove_source`, `set_source_settings`, `set_source_monitoring`, `restart_media` | yes |
| `midi` | `send`, `listen`, `ports` | yes |
| `http` | `request` | yes |
| `udp` | `send`, `listen`, `join`, `leave` | yes |
| `tcp` | `connect`, `write` | yes |
| `store` | `get`, `set` | yes |
| `fs` | `read`, `write`, `list` | **no — loopback only** |
| `process` | `spawn`, `write`, `kill` | **no — loopback only** |
| `serial` | `list`, `open`, `write` | **no — loopback only** |

### Arguments and events

A `?` marks what can be left out. Where there is an "Events" entry, the call takes a
handler and returns `{ ref }`.

| Call | Arguments | Result or events |
|------|-----------|------------------|
| `obs.enumerate` | | `{ scenes, program_scene, scene_sources, audio_sources, source_filters, hotkeys }` |
| `obs.source_kinds` | | `{ kinds }` |
| `obs.last_recording` | | `{ path }` |
| `obs.set_scene`, `obs.trigger_transition` | `scene` | |
| `obs.set_source_visible` | `scene`, `source`, `visible` | |
| `obs.set_muted` | `source`, `muted` | |
| `obs.set_filter_enabled` | `source`, `filter`, `enabled` | |
| `obs.set_recording`, `obs.set_streaming` | `active` | |
| `obs.trigger_hotkey` | `hotkey`, the `name` of one in `enumerate` | |
| `obs.create_source` | `scene`, `name`, `kind`, `settings`, `visible?` | |
| `obs.remove_source` | `name` | |
| `obs.set_source_settings` | `name`, `settings` | |
| `obs.set_source_monitoring` | `source`, `monitoring` | |
| `obs.restart_media` | `source` | |
| `midi.ports` | | `{ ports }`, output names |
| `midi.send` | `port`, `bytes` | |
| `midi.listen` | `port?`, an input name; without it, all of them | Events: `{ port, bytes }` |
| `http.request` | `url`, `method?` (`GET`), `headers?` as an object, `body?` as text | One event: `{ status, body, error }` |
| `udp.send` | `host`, `port`, `data`, `broadcast?`, `iface?` | |
| `udp.listen` | `port`, `iface?`, `group?` for multicast | Events: `{ host, port, data }` |
| `udp.join`, `udp.leave` | `ref`, `group`, and `iface?` to join | |
| `tcp.connect` | `host`, `port` | Events: `{ event, data?, error? }`; `event` is `connected`, `data` or `closed` |
| `tcp.write` | `ref`, `data` | |
| `fs.list` | `path` | `{ entries }`, each `{ name, dir, size }` |
| `fs.read` | `path` | Events: `{ path, seq, data }` per chunk, then `{ path, eof, total }`; or `{ path, error }` |
| `fs.write` | `path`, `data`, `append?` | One event: `{ path, written }` or `{ path, error }` |
| `process.spawn` | `program`, `args?` as a list of texts, `cwd?` | Events: `started` with `pid`, `stdout` and `stderr` with `data`, `exited` with `code`; `error` if it could not start |
| `process.write` | `ref`, `data`, for its standard input | |
| `process.kill` | `ref` | No `exited` event follows |
| `serial.list` | | `{ ports }`, each `{ path, name }` |
| `serial.open` | `path` and the options below | Events: `{ event, data?, error? }`; `event` is `open`, `data` or `closed` |
| `serial.write` | `ref`, `data` | An event on the same `ref`: `{ written }` or `{ error }` |

`iface` is the local address to use, on a machine with more than one network.
Use absolute paths. For `store`, use `ctx.store`.

**Bytes always cross as arrays of integers 0-255**, never as strings. One
encoding on the wire, everywhere.

**`obs.create_source` puts a source in a scene and leaves it there.** Nothing
removes it when your plugin is disabled or the panel reloads: what you create
belongs to the user's collection until somebody calls `remove_source`.

```js
const obs = ctx.capability("obs");
await obs.create_source({
  scene: "Main", name: "tone", kind: "ffmpeg_source",
  settings: { local_file: "C:/tmp/tone.wav", is_local_file: true },
});
await obs.set_source_monitoring({ source: "tone", monitoring: "monitor_only" });
await obs.restart_media({ source: "tone" });
await obs.remove_source({ name: "tone" });
```

`enumerate` also names the scene on program (`program_scene`), and
`last_recording` gives the path OBS wrote the last finished recording to --
empty until there is one, and worth polling after `set_recording({active:
false})`, because OBS finishes the file after the stop returns.

`settings` is the same object OBS writes in its scene collection, passed
through untouched; `kind` must be one of `obs.source_kinds()`, and anything
else is `bad_args`. Source names are one namespace across the whole
collection, so a name already taken comes back as `busy` rather than creating
a second source nobody can address by name. `visible` is optional and defaults
to true. `monitoring` is `none`, `monitor_only` or `monitor_and_output`.

**`midi.send` takes an output port by name, and a name that is not there is
`not_found`.** Take the name from `midi.ports`, which lists the output side.
Input and output are two different lists and a device usually appears in both
under **different names** — loopMIDI shows up as `loopMIDI Port 0` on the way in
and `loopMIDI Port 1` on the way out. Sending to the input spelling reaches
nothing, which is why it is refused rather than accepted and dropped.

**`serial.open` answers before the port is open.** Take the path from
`serial.list` (`COM3`), and wait for the `open` event before writing:

```js
const serial = ctx.capability("serial");
const { ports } = await serial.list();          // [{ path, name }]

let ready;
const opened = new Promise((resolve) => { ready = resolve; });
const { ref } = await serial.open({ path: "COM3", baud: 115200 }, (e) => {
  if (e.event === "open") ready();
  if (e.event === "data") console.log("received", e.data);
  if (e.event === "closed") ctx.notice("Port closed: " + e.error, "error");
});
await opened;
await serial.write({ ref, data: [0x50, 0x0d] });
```

| Option | Values | Default |
|--------|--------|---------|
| `baud` | a whole number | 9600 |
| `data_bits` | 5 to 8 | 8 |
| `parity` | `none`, `even`, `odd` | `none` |
| `stop_bits` | 1, 2 | 1 |
| `flow` | `none`, `hardware`, `software` | `none` |

A port that cannot be opened arrives as `closed` with `busy`, `not_found` or
`denied`. Each write is answered by an event of its own: `{ written }` with the
number of bytes, or `{ error }`. `timeout` means that the device stopped taking
data (2 s, plus 1 ms a byte) and that part of it may have gone out; `closed`, that
the port is gone. One write takes up to 64 KB.

**There is no folder restriction on `fs` and `process`.** A plugin reads, writes
and runs whatever it likes, with the privileges of OBS. Spectra trusts the
plugins you installed; the controls are the switch and safe mode, not a sandbox.
`store` is convenience for the common case, not a barrier.

### Errors

Failures come back as one of a fixed vocabulary, so you can branch on them:

`bad_args`, `bad_call`, `unknown_capability`, `unknown_method`, `busy`,
`not_found`, `denied`, `timeout`, `too_large`, `closed`.

A failed call **both** throws in your code and writes a line to the Log. Throwing
alone would leave an unhandled rejection nobody running the show can see;
logging alone would let the plugin carry on as if it had worked.

### Limits worth knowing before you hit them

- **A `plugin_call` body is capped at 1 MB.** A byte costs about four characters
  as a JSON integer, so `fs.write` bites at roughly **250 KB** of real payload.
  The panel measures the body and refuses with `too_large` before sending,
  because the server cannot answer legibly once the upload is already in flight.
- **`fs.read` stops at 4 MB** and arrives in 64 KB chunks, numbered, with a final
  `eof`. One event per file would be a frame four times the size of the file.
- **Incoming events are rate-governed.** They are queued per `(client, ref)` and
  drained on a 20 ms tick. If one ref backs up past 256 unwritten events the
  oldest are dropped and you are told how many, as an ordinary event carrying
  `payload.dropped`. Dropping is a last resort, not a mechanism.
- **`declare` allows 64 declarations per plugin**, counting both kinds.

### Ownership

Everything a plugin opens is tagged with your plugin id **and the panel that
asked for it**. It is closed when the plugin is disabled, and also when that
panel goes away — which is what stops one panel's close from taking down a socket
another panel is using. A spawned child process is killed by the same rule, and
by a Windows Job Object if the host dies without unloading.

## Declarations: the half that survives the panel

A plugin runs in the panel. Close the panel and its JavaScript stops, while the
show keeps playing. So anything that must keep working in performance cannot live
in your `activate`.

**The rule: if it has to work with the panel closed, declare it.**

| | Lifetime |
|---|---|
| `ctx.capability(…)` | The panel. Authoring, monitoring, UI, preparation. |
| `ctx.declareTrigger(…)`, `ctx.declareFeedback(…)` | The host. Survives the panel closing. |

```js
await ctx.declareTrigger({
  id: "go-on-60",
  source: { kind: "midi_note", channel: 1, number: 60 },
  action: { kind: "transport", params: { op: "go" } },
});

await ctx.declareFeedback({
  id: "pause-lamp",
  state: { kind: "transport", params: { op: "pause" } },
  port: "My Control Surface", type: "note_on", channel: 1, number: 40,
});

await ctx.undeclare("pause-lamp");
```

`source.kind` is `midi_note`, `midi_cc`, `midi_pc` or `osc` (which needs an
`address`). `action.kind` is `transport`, `cue`, `action_button` or `command`,
with the same `params` the Triggers screen writes. `state.kind` is `cue`,
`transport` or `action_button`. Feedback names an **output port directly**, not
one of the show's MIDI destinations: your MIDI is yours, and routing it through
show configuration you did not write would break the moment someone renamed a
destination.

Anything the host cannot actually run is refused as `bad_args` when you declare
it, not silently ignored when it fires.

**The feedback port is not checked when you declare it**, on purpose: a control
surface that is plugged in halfway through setup would otherwise be impossible to
declare against. It is checked every time the lamp changes, and a port that is
not reachable puts one error in the Log naming your plugin, the declaration and
the port. One per port, not one per state change and not one per declaration — an
absent surface must not narrate the show. If it comes back and works, a later
disappearance is reported again.

**Declarations are keyed by `(your plugin, id)` and the last write wins.** The
`id` is yours to choose and is required. This is what makes two open panels
harmless: both activate your plugin, both declare the same thing, and the result
is one binding, so one note is one GO.

Four limits, all of them real in performance:

1. **A declaration does not exist until a panel has been opened once.** Your
   JavaScript only runs in a panel. A machine that booted OBS and never opened
   the dock has declared nothing. Opening it once is part of setting up a
   machine that will run unattended.
2. **A declared trigger cannot call back into your plugin.** Its actions are show
   commands only. That is what surviving the panel *means*: if the action needed
   your JavaScript, closing the dock would kill it. Use `ctx.onEvent` for your own
   logic, and accept that it is panel-lifetime.
3. **Loading another show can leave a declaration pointing at nothing.** A `cue`
   action names a cue id, and ids belong to the show. Declarations are not
   cleared on load — the only thing that can restore them is a panel activating
   your plugin, and there may never be another one this session. If you bind to
   specific cues, re-declare when you see `show_loaded`.
4. **They are not persisted.** They live in the host's memory and are gone when
   OBS closes. Keep what you need in `ctx.store` and declare it again on activate.

Disabling or reloading a plugin clears its declarations. Closing a panel does
not.

## Errors in plugin code

Every call into plugin code is wrapped. When your code throws:

- The failure is written to the **Log** tab with severity `error` and your plugin
  id in front (`shot-log: activate failed: …`).
- If `activate` threw, whatever it had already registered is rolled back, so a
  half-activated plugin never leaves live contributions behind.
- **The plugin is not switched off.** A plugin that disables itself mid-show
  without being asked is worse than a broken widget; the person in front decides.

## Reloading

`reload_plugin` deactivates the plugin, bumps an internal revision and imports the
entrypoint again with a changed URL. The changed URL matters twice over: without
it the browser hands back the module it already imported, and the browser inside
OBS hands back the bytes it already cached. Editing the file and reloading the
plugin is the whole development loop — no OBS restart.

It also closes everything the plugin had open and clears its declarations; the
fresh instance opens its own.

Enabling, disabling and reloading are **loopback-only**. A panel opened
from another machine lists plugins but cannot change what runs on the show
machine, and its controls are drawn disabled rather than failing when pressed.

## Safe mode

Adding `?safe=1` to the panel URL starts it with no plugins activated, for when
one of them makes the panel unusable. The switches on the plugins screen still
work — turning the offender off is the entire point.

Safe mode is a property of one panel, not of the machine. A declaration another
panel already made is still live in the host and its trigger still fires; what
stops it is disabling the plugin.

## Not available yet

| Surface | Status |
|---------|--------|
| Native plugins with a stable ABI | Designed separately, not built. Everything above is the JavaScript level. |
| Invoking a plugin command from an Action Button | Deliberately absent: a button is saved in the show, and a show must not depend on which software is installed. Invoke commands from your own view or settings section, or declare a trigger. |
| A command palette | Absent. |
