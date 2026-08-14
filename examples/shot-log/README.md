# shot-log — reference plugin

A log of the cues fired this session, in the sidebar. It is here as executable
documentation: small enough to read in one sitting, complete enough to cover the
parts of the plugin contract you will actually use.

## What it demonstrates

| Part | Where |
|------|-------|
| A sidebar view | `ctx.addView({ slot: "sidebar" })` |
| A section in the Settings dialog | `ctx.addView({ slot: "settings" })` |
| A named action | `ctx.addCommand` |
| Reacting to the show | `ctx.onEvent` |
| Per-plugin data that survives a restart | `ctx.store` |
| Declaring what the plugin needs | `"capabilities": ["store"]` in the manifest |
| Importing the panel's Preact | `import { h } from "/vendor/preact.mjs"` |
| Keeping logic testable | `shot_list.mjs` + `shot_list.test.mjs` |

Two things it does **not** demonstrate, both on purpose:

- **Host-side declarations** (`ctx.declareTrigger`, `ctx.declareFeedback`). The
  only example that needs no hardware would be "this MIDI note fires GO", which
  the Triggers screen already does with two clicks and no plugin. See
  `documentation/plugin-api.md`.
- **Machine capabilities** (`fs`, `process`, `serial`). They only work on the
  machine running OBS, and would make this plugin fail in a way that looks like a
  bug when opened from another device.

## Why the logic is in a separate file

`main.mjs` takes `ctx` and imports the panel's Preact by absolute URL, so Node
cannot load it — no unit test can reach anything inside it. Everything that is a
decision rather than a rendering lives in `shot_list.mjs`, which is plain
JavaScript with no imports:

```
cd examples/shot-log
node --test *.test.mjs
```

Worth copying into your own plugin.

## Installing it

Copy this folder into the plugins directory beside `settings.json`:

```
<OBS module config dir>/plugins/shot-log/
```

Then open **Settings → Plugins** in the panel and switch it on. Copying the
folder does not enable it; nothing runs until someone switches it on from the
machine running OBS.
