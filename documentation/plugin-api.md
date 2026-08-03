# Spectra Plugin API

A Spectra plugin is a folder with a manifest and one ES module. The panel imports
that module and calls `activate(ctx)`; everything the plugin registers through
`ctx` is undone by Spectra when the plugin is switched off.

This reference is verified against the source, not against design docs. Anchors:
`host/src/plugin_manifest.cpp`, `host/src/plugin_registry.cpp`,
`host/data/ui/plugin_host.js`, `host/data/ui/plugin_api.js`,
`host/data/ui/plugin_manifest.mjs`, `host/data/ui/plugin_registry.mjs`.

For the commands and routes a plugin can drive, see `control-api.md`.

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
  "id": "artnet-out",
  "name": "Art-Net output",
  "version": "1.0.0",
  "author": "someone",
  "description": "Sends Art-Net from cue triggers",
  "entrypoint": "main.mjs",
  "api": 1,
  "min_spectra": "0.1.0"
}
```

| Field | Required | Rules |
|-------|----------|-------|
| `id` | yes | Lowercase letters, digits and dashes only. It becomes a folder name and a URL segment, so nothing else is accepted. **It must equal the folder name.** |
| `name` | yes | Shown in the plugins list. |
| `version` | yes | Free-form string; also used to cache-bust the module URL. |
| `entrypoint` | yes | Relative path inside the plugin folder. Forward slashes only; no leading `/`, no `..` segment, no backslash, no drive letter. Subfolders are fine (`src/main.mjs`). |
| `api` | yes | Plugin contract version. This build implements **1**. Any other value is refused. |
| `author` | no | Free-form. |
| `description` | no | Free-form. |
| `min_spectra` | no | Minimum app version, compared numerically per dotted component. Empty means no floor. |

A plugin whose manifest is unreadable, invalid, mismatched with its folder, or
whose entrypoint is missing **still appears in the plugins list**, marked as not
loadable and carrying the reason. It never disappears silently.

## The entrypoint

An ES module. No build step, no bundler, no CommonJS: write the `.mjs`, save it,
reload the plugin.

```js
export function activate(ctx) { … }
export function deactivate() { … }   // optional
```

`activate` may be async; Spectra awaits it. A module without an exported
`activate` is refused with that reason.

### Import Preact and htm from `/vendor/`

```js
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
```

Never bundle your own copy. The panel loads Preact from `/vendor/`, and a second
copy means two Preact instances: hooks then fail in ways that point nowhere near
the cause. `ctx.ui` hands you the same instances, which is the simpler route.

## The context object

Everything registered through `ctx` is written to Spectra's ledger and reverted
when the plugin is disabled or reloaded. You do not clean up what you registered
through `ctx`; `deactivate()` is for whatever you built on your own.

### Contributions

| Call | What it does |
|------|--------------|
| `ctx.addCommand({ id, label, run })` | Registers a named action. `run` must be a function. |
| `ctx.addView({ id, label, slot, render })` | Registers a view. `slot` is one of `sidebar`, `bottom`, `settings`; anything else throws naming the slot. `render` must be a function. |
| `ctx.onEvent(handler)` | Called with every event from the show, including the ones the panel itself only uses to resync. |
| `ctx.registerInterval(handle)` | Hand it what `setInterval` returned; Spectra clears it on unload. Returns the handle. |
| `ctx.registerDomEvent(target, type, fn, opts)` | Adds the listener and removes it on unload. |

Each contribution is addressed as `<pluginId>:<contributionId>`, so two plugins
can both register a `clear` command without colliding. Registering the same id
twice within one plugin throws, naming the key.

### The show

| Call | What it does |
|------|--------------|
| `ctx.command(cmd, args)` | Sends a bridge command. The vocabulary is `control-api.md`. Returns the parsed reply. |
| `ctx.show()` | The current show snapshot the panel holds. |

### Panel surface

| Call | What it does |
|------|--------------|
| `ctx.notice(message, severity)` | A toast. `info` (default) clears itself after 3 s; `error` stays until dismissed. |
| `ctx.report(message)` | Writes a line to the Log tab as an error, with your plugin id in front. |
| `ctx.ui` | `{ h, html, icon, Dropdown, Modal, strings() }` — the panel's own Preact, its tagged-template `html`, its icon set, its dropdown and dialog components, and the current UI strings. |
| `ctx.id` | Your plugin id. |

## Errors

Every call into plugin code is wrapped. When your code throws:

- The failure is written to the **Log** tab with severity `error` and your plugin
  id in front (`shot-log: activate failed: …`).
- If `activate` threw, whatever it had already registered is rolled back, so a
  half-activated plugin never leaves live contributions behind.
- **The plugin is not switched off.** A plugin that disables itself mid-show
  without being asked is worse than a broken widget; the person in front decides.

## Reloading

`reload_plugin` deactivates the plugin, bumps an internal revision and imports
the entrypoint again with a changed URL. The changed URL matters twice over:
without it the browser hands back the module it already imported, and the CEF
inside OBS hands back the bytes it already cached. Editing the file and
reloading the plugin is the whole development loop — no OBS restart.

Enabling, disabling and reloading are **booth-only** (loopback). A panel opened
from another machine lists plugins but cannot change what runs on the show
machine.

## Not available yet

These are designed but not built. They are named here so nothing is written
against a surface that is not there:

| Surface | Phase |
|---------|-------|
| `ctx.capability(name)` — UDP, TCP, serial, filesystem, process, and the existing OBS/MIDI/HTTP runtimes | 4 and 5 |
| `ctx.store` — per-plugin `data.json` | 4 |
| `ctx.declareTrigger(…)` / `ctx.declareDestination(…)` — host-side bindings that keep working with the panel closed | 6 |
| Plugin views actually painted in the sidebar, bottom panel and settings dialog | 3 |
| The plugins screen and safe mode | 3 |

Until phase 3, contributions are registered and reverted correctly but no slot
paints them yet.
