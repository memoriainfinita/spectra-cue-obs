# External control (MIDI / OSC / HTTP)

Spectra both **receives** external control (fire cues from a MIDI or OSC surface)
and **sends** it (drive other gear with OSC, MIDI, and HTTP cues), and can **light
up** a control surface from show state.

For driving Spectra over its HTTP control surface from a script or another tool,
see [`../control-api.md`](../control-api.md).

## Receiving: triggers (Settings → Control)

**Settings → Control** holds **trigger bindings** — each maps an incoming message
(the **source**) to an **action**.

**Source** — pick a kind and either **Learn** it or type it:

- Kinds: MIDI note, MIDI CC, MIDI program change, or OSC.
- **Learn** listens for the next incoming message ("Listening…") and captures it.
- Or enter it by hand: **Channel** (1–16) and **Note / CC #** (0–127) for MIDI, or
  an **/address** for OSC.

**Action** — what the source does:

| Action | Options |
|--------|---------|
| **Transport** | `go`, `panic`, `pause`, `resume`, `next`, `prev`. |
| **Cue** | A target cue + mode: **Go** (fire) or **Standby** (select). |
| **Action Button** | A button cell (page, row, col). |
| **Command** | A raw control command name + JSON args (advanced; see the control API). |

Each binding has an **On** toggle; several bindings can share one source.

If another program already holds the OSC input port when OBS starts, Spectra
cannot listen on it and **Settings → Control** says so above the bindings,
naming the port. Every OSC binding is dead until you free that port (or change
it, see **Ports** below) and restart OBS. MIDI input is unaffected.

## Sending: named destinations

Output cues (`osc`, `midi`, `http`) send to **named destinations** you configure
once and reuse:

- **Settings → OSC** — **Name**, **Host (IP)**, **Port**.
- **Settings → MIDI** — **Name** and **Output port** (type it, or pick from the
  detected ports offered as suggestions).
- **Settings → HTTP** — **Name**, **Base URL**, and default **Headers** (a cue's
  own headers merge over these).

The cue then picks a destination and fills in the message — see
[Cue types in depth](05-cue-types.md).

## Feedback (lighting a surface)

**Settings → Feedback** maps show **state** to a MIDI **output**, so a controller's
LEDs track what Spectra is doing.

- **State**: a **cue** (by id), an **Action Button** (page/row/col), or the
  **transport** (paused / running).
- **Output**: a MIDI **destination**, message **type** (`note_on` or `cc`),
  **channel** (1–16), **number** (0–127), and the **on** / **off** values sent
  when the state is active or not (0–127).

If the destination's device is not connected, the first time a lamp should have
changed you get one error in the **Log**, naming the destination and its port —
one per device, not per binding, so a surface you did not bring to the venue does
not fill the Log during the show. Plug it in and the LEDs resync by themselves;
if it disappears again, that is reported again.

## Ports

- The panel's **network port** (for the UI and the HTTP control surface) is set in
  **Settings → Network**, under the **Application** block; restart OBS to apply.
- Incoming OSC is received on a configurable OSC input port. There is no field
  for it in the panel: it is set with the `set_osc_input_port` control command
  (see [`../control-api.md`](../control-api.md)), from the machine that runs OBS,
  and applies on the next start.
