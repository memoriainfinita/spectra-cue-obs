# Spectra Control API

The bridge is Spectra's control surface: an HTTP server the panel UI talks to, and
the same surface any external tool (an assistant, a show-control system, a script)
can drive. Everything the UI does goes through it.

This reference is verified against the source, not against design docs. Anchors:
`host/src/bridge_routes.cpp`, `host/src/bridge_server.cpp`,
`host/src/bridge_commands.cpp`, `core/include/spectra/events.h`.

## Transport

- `BridgeServer` (`host/src/bridge_server.cpp`) is a `QTcpServer` bound to
  `AnyIPv4`. It listens on the configured `network_port`; if that port is taken it
  falls back to an **ephemeral** port and logs a warning. Never assume a fixed
  port: read it from the OBS log (`spectra: panel on <url>`) or the panel URL.
- All protocol decisions live in pure modules (`bridge_routes`, `bridge_commands`,
  `bridge_snapshot`); the server only moves bytes and hops threads.
- Commands run on the **engine thread** (posted from the socket thread); the reply
  is marshalled back. No exception escapes the protocol layer.

## Connection and security

- **Token**: a 32-hex-char token is generated per run and injected into
  `index.html` as `window.SPECTRA_TOKEN` (placeholder `__SPECTRA_TOKEN__`). Read it
  from the served page. It dies with the run that minted it: a client holding a
  token from a previous OBS session gets `403` on everything, so re-read the page
  rather than caching the token. `index.html` is served `Cache-Control: no-store`
  for that reason.
- **Header** `X-Spectra-Token` authenticates every `/api/*` route **except**
  `/api/events`, which takes `?token=<token>` (an `EventSource` cannot set
  headers). Static files need no token (the page carries it, same-origin).
- **Host allowlist**: the `Host` request header must be `127.0.0.1`, `localhost`,
  or one of the machine's own enumerated IPv4 addresses (anti DNS-rebinding).
  A bad host → `403 forbidden`.
- **Loopback gating**: ten commands are refused (`403 local only`) from
  non-loopback peers — `open_show`, `save_show`, `pick_file`, `import_media`
  (file dialogs / client-given filesystem paths), `set_network_port`,
  `set_osc_input_port`, `set_app_settings` (loopback-only host config) and `enable_plugin`,
  `disable_plugin`, `reload_plugin` (what software runs on this machine). See
  `command_needs_loopback` (`bridge_routes.cpp`).
- `plugin_call` is gated by the capability it names rather than by the command
  name, via `plugin_capability_needs_loopback`. Only `udp`, `tcp`, `http`,
  `midi`, `obs` and `store` are reachable from a non-loopback peer; everything
  else, including an unknown or missing capability, is loopback-only. The check is
  an allow-list so that a capability added later is refused by default rather
  than exposed by omission.

## Plugins and trust

A plugin runs with the privileges of the panel: it can send any command in this
document. There is no permission system. The controls are enabling/disabling a
plugin and safe mode, which starts with none of them loaded.

The loopback gating above limits **where a capability can be asked from**, not
what an enabled plugin may do. A plugin acting on the show machine's filesystem,
processes or serial ports is only reachable over loopback.

Writing a plugin — the manifest, the lifecycle and the context object it is
handed — is `plugin-api.md`.

## HTTP routes

| Route | Method | Token | Returns |
|-------|--------|-------|---------|
| `/…` (static) | GET | none | UI files from the plugin's `ui/` dir, path-confined; `/` → `index.html`. |
| `/api/cmd` | POST | `X-Spectra-Token` header | Runs one command (see below). |
| `/api/snapshot` | GET | `X-Spectra-Token` header | Full resync document: `show`, `live[]`, `playheads`, `active_list_id`, `active_set_id`, `broken`, `transport_paused`, `armed`, `durations`, `natural_durations`, `modified`, `undo_label`, `redo_label`, `show_path`, `bus_levels`. (Button layout lives inside `show`.) |
| `/api/events` | GET | `?token=` query | Server-Sent Events stream (held open). |
| `/api/descriptors` | GET | `X-Spectra-Token` header | Inspector descriptors for every registered cue-type. |
| `/api/obs_environment` | GET | `X-Spectra-Token` header | OBS environment: `{scenes, scene_sources, audio_sources, source_filters, hotkeys:[{name,description}]}`. |
| `/api/midi_ports` | GET | `X-Spectra-Token` header | Output MIDI ports: `{ports:[name,…]}`. |
| `/api/host_status` | GET | `X-Spectra-Token` header | What the host could not do at startup, and this installation's settings: `{osc_input:{active,port}, settings:{panic_fade_ms, autosave_interval_ms, default_monitoring, network_port, osc_input_port}}`. `active:false` means the OSC port was already taken, so every OSC trigger is dead until it is freed and OBS restarts. Ask on connect: a startup failure has no panel to notify. The two ports under `settings` are the configured ones, in use from the next start; `osc_input.port` is the one in use now. |
| `/api/media?cue=<id>` | GET | `X-Spectra-Token` header | Raw bytes of the media file the given cue targets. |
| `/api/peaks?cue=<id>` | GET | `X-Spectra-Token` header | Waveform of the media the given cue targets: `{version, rate, length, channels, bins:[[min,max],…]}`, `length` in frames. `version` changes when the file is replaced or saved again: compare it, do not read it. Optional `bins` (1..20000, default 800), `from` / `to` (frames; default the whole file) and `ch` (one channel; default all of them mixed). `{error}` when the file cannot be decoded. |
| `/api/plugins` | GET | `X-Spectra-Token` header | Installed plugins: `[{id,name,version,author,description,entrypoint,loadable,error,enabled},…]`, sorted by id. A plugin that cannot load is listed too, with `loadable:false` and the reason in `error`. |
| `/plugins/<id>/<file>` | GET | none | A file from that plugin's folder, path-confined to it like the static UI files. |

## Commands (`POST /api/cmd`)

Body is a JSON object with a `"cmd"` field plus per-command args. Response is
`{"ok":true}` (with an optional `"data"` object) or `{"ok":false,"error":"…"}`.
`ok:true` means accepted and executed; actual results arrive as events — the
client never assumes success from the reply alone.

Unless noted, `cue_id`, `bus_id`, etc. are required and refer to existing objects.

### Transport

| cmd | Args | Notes |
|-----|------|-------|
| `go` | — | Fire the standby cue, advance. |
| `next` / `prev` | — | Move selection without firing. |
| `pause` / `resume` | — | Whole-transport pause / resume. |
| `panic` | — | Stop everything. |
| `press_button` | `page`, `row`, `col` | Fire the cue at a button cell (direct trigger). |

### Cue transport (per cue)

| cmd | Args | Notes |
|-----|------|-------|
| `select` | `cue_id` | Set the inspector / standby target. |
| `play_cue` | `cue_id` | Fire this cue directly, out of sequence (honours its retrigger policy). |
| `stop_cue` | `cue_id` | Stop this cue's live instances. |
| `pause_cue` / `resume_cue` | `cue_id` | Act on this cue's instances only, without touching the transport. |
| `seek_cue` | `cue_id`, `position_ms` | Seek live playback. Playing time from the in-point, not a position in the file: at speed 2, 1000 is two seconds into it. |
| `devamp_cue` | `cue_id` | Leave a loop; tail plays out to the out-point. |

### Preview and warp

| cmd | Args | Returns |
|-----|------|---------|
| `preview_play` / `preview_pause` | — | |
| `preview_seek` | `position_ms` | |
| `preview_state` | — | `{active, cue_id, playing, position_ms?, duration_ms?}` |
| `preview_corner_pin` | `cue_id`, `on` (bool) | Toggle live corner-pin preview (video/image only; no-op success otherwise). |
| `set_corner_pin_live` | `cue_id`, `corners` (4 × `[x,y]`) | Push live warp corners. |

### Cue editing (undoable)

| cmd | Args | Returns / notes |
|-----|------|-----------------|
| `add_cue` | `type` (required), `location?` `{list_id, parent_id, index}`, `mode?` (group only) | `{cue_id}`. Location defaults to the end of the active list. |
| `remove_cue` | `cue_id` | |
| `edit_cue` | `cue` (full cue object) | Type is immutable (delete + recreate to change it); a changed number must be unique. |
| `move_cue` | `cue_id`, `location` | |
| `renumber` | `list_id?` (default: active), `start?` (1), `step?` (1) | |
| `color_cue` | `cue_id` **or** `cue_ids`, `color` (integer `0xRRGGBB`, `0` = none) | Applies the colour to the cue and, for a group, to its whole descendance, as a single undoable step. |
| `undo` / `redo` | — | `{undo_label, redo_label}` |

#### Plural forms

Each of these edits N cues as **one** undoable step, so a twelve-cue change costs
one press of undo rather than twelve. The singular commands above are kept and
unchanged.

`cue_ids` is validated as a whole before anything is applied: an id that names no
cue rejects the entire call (`no such cue: <id>`). A cue listed next to one of its
own ancestors is dropped from the list, since a group already carries its
descendance.

| cmd | Args | Returns / notes |
|-----|------|-----------------|
| `add_cues` | `cues` (array of full cue objects), `location?` | `{cue_ids}`. Every cue needs an `id` that is not already in the show and a `number` that is neither empty nor already taken — descendants included, and counting the cues in the same call against each other (`cue id missing or already in the show`, `cue number missing or already in the show`). Both rejections leave the show untouched, which is what forces a paste to mint fresh ids and numbers rather than quietly merging two cues into one or leaving two cues sharing a number. Inserted cues are revalidated, so one whose target did not travel with it reads as broken immediately. |
| `remove_cues` | `cue_ids` | |
| `move_cues` | `cue_ids`, `location` | The cues land together and contiguous, in visible order, wherever they came from. `location.index` is read against the tree **without** the moved cues. |
| `edit_cues` | `cue_ids`, `patch?`, `unset?`, `params_patch?`, `params_unset?` | See below. All or nothing: if any cue fails validation, none are changed. |

**`edit_cues` sections.** `patch` is a shallow merge into the top level of each
cue, in the JSON vocabulary of a cue object. `unset` is a list of top-level keys
to remove, which is how you express "no duration of its own" — a merge cannot
say "delete this", and `null` would be ambiguous.

**`duration_ms` on audio and video cues.** These hold no duration of their own, so
`edit_cue`, `edit_cues` and `add_cues` turn it into `params.media_out_ms`
(`media_in_ms` + duration × `rate`), replacing the one the cue had. With `loop` on
it is the length of one pass. `unset: ["duration_ms"]` removes `media_out_ms`. Zero
or less is refused (`a media cue needs a duration above zero`).

The two ways to write the opaque per-type `params` section differ, and the
difference matters:

- `patch.params` **replaces the whole section**. Across several cues this copies
  the same file path, in-point and everything else onto all of them.
- `params_patch` **merges by key**, leaving every key it does not name alone, and
  `params_unset` removes named keys. This is what lets one shared value be set
  across a block while each cue keeps what is its own.

They are mutually exclusive in one call (`params and params_patch are
exclusive`): both write the same section with no defined order between them.

Across cues of **different types**, `patch.params` is refused (`params patch
across mixed cue types`), because `params` is only meaningful to the cue-type
that owns it. `params_patch` and `params_unset` accept the keys that every
selected type declares the same way, such as `volume` or `media_in_ms` for audio
and video, and refuse any other (`params key not shared by the selected cue
types`).

A cue's `number` cannot be changed here (`cue number is per-cue`): numbers are
unique per show, so they stay a one-cue edit through `edit_cue`. The cue type is
immutable in both forms (`cue type is immutable`).

### Show

Dialog-capable commands run on the Qt thread; several are loopback-gated.

| cmd | Args | Returns / notes |
|-----|------|-----------------|
| `new_show` | `force?` (bool) | `unsaved_changes` if modified and not forced. |
| `open_show` | `path?` (else a file dialog), `force?` | Offers autosave recovery when a newer autosave exists. |
| `save_show` | `path?` or `save_as?` (bool) | `{path}`. Plain save on a never-saved show falls through to Save As. |
| `pick_file` | `filters?` | `{path}` — opens a file dialog, returns the chosen path. |
| `import_media` | `show_path` (required), `filters?` | `{target, name, copied}` — copies media into the show folder. |

### Buses

| cmd | Args | Returns / notes |
|-----|------|-----------------|
| `add_bus` | `name?` | `{bus_id}` |
| `edit_bus` | `bus` `{id, name?, routing?}` | Volume/mute stay native-owned while live. |
| `remove_bus` | `bus_id` | The default (main) bus cannot be removed. |
| `set_bus_level` | `bus_id`, `volume?`, `mute?`, `balance?` | `balance` clamped to −1..+1. Applies to the native bus (not undoable). |

### OSC / MIDI / HTTP destinations

Named destinations at show level; the cue-types (`osc`, `midi`, `http`) reference
them by id. Add returns `{destination_id}`.

| cmd | Args |
|-----|------|
| `add_osc_destination` | `name?`, `host` (required), `port` (1..65535) |
| `edit_osc_destination` | `destination` `{id, name?, host, port}` |
| `remove_osc_destination` | `destination_id` |
| `add_http_destination` | `name?`, `base_url` (must start `http://`/`https://`), `headers?` `[{name,value}]` |
| `edit_http_destination` | `destination` `{id, name?, base_url, headers?}` |
| `remove_http_destination` | `destination_id` |
| `add_midi_destination` | `name?`, `port_name?` |
| `edit_midi_destination` | `destination` `{id, name?, port_name?}` |
| `remove_midi_destination` | `destination_id` |

### Feedback (surface lighting)

| cmd | Args | Returns |
|-----|------|---------|
| `add_feedback` | `state` `{kind (required), params?}`, `output` `{destination, type?, channel?, number?, on_value?, off_value?}`, `enabled?` | `{feedback_id}` |
| `edit_feedback` | `feedback` `{id, state, output, enabled?}` | |
| `remove_feedback` | `feedback_id` | |

Output defaults: `type="note_on"`, `channel=1`, `number=0`, `on_value=127`,
`off_value=0`.

### Triggers (MIDI / OSC input) and Learn

| cmd | Args | Returns |
|-----|------|---------|
| `add_trigger` | `source` `{kind, channel?, number?, address?}`, `action` `{kind, params?}`, `enabled?` | `{trigger_id}` |
| `edit_trigger` | `trigger` `{id, source, action, enabled?}` | |
| `remove_trigger` | `trigger_id` | |
| `learn_start` / `learn_stop` | — | Arm / disarm capture of the next inbound message. While armed, inbound messages fire no trigger. |
| `learn_poll` | — | `{captured, learning, source?{kind,channel,number,address}}`. Each poll keeps the capture armed; without one for 5 s it disarms by itself. `learning` is false once it is disarmed. |

### Cue lists

| cmd | Args | Returns |
|-----|------|---------|
| `add_list` | — | `{list_id, name}` (auto-named) |
| `rename_list` | `list_id`, `name` | |
| `reorder_list` | `list_id`, `index` | |
| `set_active_list` | `list_id` | |
| `remove_list` | `list_id` | A show keeps at least one list. |

### Button sets

| cmd | Args | Returns |
|-----|------|---------|
| `add_set` | — | `{set_id, name}` (auto-named) |
| `rename_set` | `set_id`, `name` | |
| `reorder_set` | `set_id`, `index` | |
| `set_active_set` | `set_id` | |
| `remove_set` | `set_id` | A show keeps at least one set. |

### Buttons

`set_button` takes `action` plus `page`, `row`, `col`, and optional `set_id`
(defaults to the active set):

| `action` | Extra args | Effect |
|----------|-----------|--------|
| `assign_ref` | `cue_id` | Point the cell at an existing cue. |
| `create` | `type` | Create an owned cue of that type in the cell. |
| `remove` | — | Clear the cell. |
| `set_key` | `key` | Bind a keyboard key (unique; steals it from any other cell). |
| `move` | `to_page`, `to_row`, `to_col` | Move/swap with the target cell. |

`set_button_grid` takes `set_id?`, `rows?`, `cols?`, `pages?` (each defaults to the
set's current value).

### Network config

Handled directly in the transport layer, not on the engine thread:

| cmd | Args | Notes |
|-----|------|-------|
| `set_network_port` | `port` (1..65535) | Persists the bridge port for next run. |
| `set_osc_input_port` | `port` (1..65535) | Persists the OSC input listener port. |
| `set_app_settings` | any of `panic_fade_ms` (0..60000), `autosave_interval_ms` (5000..3600000), `default_monitoring` (`none` \| `monitor_only` \| `monitor_and_output`) | Persists and applies at once. All or nothing: `invalid <key>` changes none of them. |

### Plugins

Also handled in the transport layer: what is installed and enabled belongs to
this machine, not to the show, so none of it reaches the engine thread. The
three lifecycle commands are loopback-gated; `plugin_call` is gated by the
capability it names instead of by the command name (see Connection and
security).

| cmd | Args | Notes |
|-----|------|-------|
| `enable_plugin` | `id` | Switches a plugin on and persists the id in app settings. `{"ok":false,"error":"unknown_plugin"}` for an empty id or a failed write. |
| `disable_plugin` | `id` | Switches it off and persists. |
| `reload_plugin` | `id` | Leaves the enabled list untouched; the panel re-imports the entrypoint. |
| `plugin_call` | `client`, `plugin`, `capability`, `method`, `ref`, `args` | Invokes a host capability. Answers `{ok, result}` or `{ok:false, error}` rather than the plain `{ok, error}` every other command uses, because a capability has a value to hand back. `client` and `plugin` are both required and the call fails closed without them: a resource nobody owns could never be closed. `ref` is minted by the panel and names one open resource; `method: "close"` closes it, on any capability. |

Plugins are folders under the module config dir (beside `settings.json` and
`logs/`), each with a `manifest.json` and its entrypoint:

```json
{
  "id": "artnet-out",
  "name": "Art-Net output",
  "version": "1.0.0",
  "author": "…",
  "description": "…",
  "entrypoint": "main.mjs",
  "api": 1,
  "min_spectra": "0.1.0"
}
```

`id`, `name`, `version`, `entrypoint` and `api` are required. The id must match
the folder name and may contain only lowercase letters, digits and dashes: it
becomes a URL segment as well as a folder name. `api` must equal the contract
version this build implements (currently `1`); anything else is refused with a
reason rather than loaded. `min_spectra` is compared against the running version
as dotted numbers, and may be omitted to declare no floor.

## Response format

```json
{ "ok": true }
{ "ok": true, "data": { "cue_id": "…" } }
{ "ok": false, "error": "no such cue" }
```

`result_json` (`bridge_commands.cpp`) shapes it. A `true` reply means the command
was accepted; observable results (a cue started, an error, a value changed) arrive
as events on `/api/events`, never inferred from the reply.

## Events (SSE)

`GET /api/events?token=<token>` holds an `EventStream` open. Each frame carries an
`EventType` name and the relevant fields of the `Event` struct
(`core/include/spectra/events.h`). `show_edited` is the one the UI reacts to by
re-fetching `/api/snapshot`; `cue_progress` is throttled.

| Event | Key fields |
|-------|-----------|
| `cue_started`, `cue_stopped`, `cue_finished` | `cue_id` |
| `cue_progress` | `cue_id`, `progress`, `position`, `loops_done`, `loops_total`, `media_pos` |
| `cue_paused`, `cue_resumed` | `cue_id` |
| `cue_broken` | `cue_id`, `message` |
| `cue_error` | `cue_id`, `message` (async failure of `osc`/`midi`/`http`) |
| `cue_devamped` | `cue_id` (a looping cue left its loop) |
| `cue_armed` | `cue_id`, `position` (Load to Time armed/cleared a start offset; empty `cue_id` = cleared) |
| `playhead_moved` | `cue_id`, `list_id` |
| `active_list_changed` | `list_id` |
| `active_set_changed` | `set_id` |
| `transport_paused`, `transport_resumed` | — |
| `panic` | — |
| `show_edited` | — (triggers a snapshot re-fetch) |
| `show_loaded` | — |
| `show_modified_changed` | `modified` |
| `bus_level` | `bus_id`, `volume`, `mute` |
| `plugins_changed` | — (what is installed or enabled changed: re-fetch `/api/plugins`) |

## Examples

Fire GO:

```bash
curl -X POST http://127.0.0.1:<port>/api/cmd \
  -H "X-Spectra-Token: <token>" \
  -d '{"cmd":"go"}'
```

Add an audio cue, then inspect the returned id:

```bash
curl -X POST http://127.0.0.1:<port>/api/cmd \
  -H "X-Spectra-Token: <token>" \
  -d '{"cmd":"add_cue","type":"audio"}'
# -> {"ok":true,"data":{"cue_id":"…"}}
```

Listen to the event stream:

```bash
curl -N "http://127.0.0.1:<port>/api/events?token=<token>"
```

Read the full state (for a fresh client to sync):

```bash
curl http://127.0.0.1:<port>/api/snapshot -H "X-Spectra-Token: <token>"
```
