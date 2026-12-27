# External control (MIDI / OSC / HTTP)

Spectra both **receives** external control (fire cues from a MIDI or OSC surface)
and **sends** it (drive other gear with OSC, MIDI, and HTTP cues), and can **light
up** a control surface from show state.

For driving Spectra over its HTTP control surface from a script or another tool,
see [`../control-api.md`](../control-api.md).

## Receiving: triggers (Settings → Control)

![Settings, Control: two MIDI notes and an OSC address bound to GO, a cue and PANIC](../images/settings-control.png)

**Settings → Control** holds **trigger bindings** — each maps an incoming message
(the **source**) to an **action**. **Add binding** creates one.

**Source** — pick a kind and type it, or let **Learn** fill it in:

- Kinds: MIDI note, MIDI CC, MIDI program, or OSC.
- **Learn** is the button that names the source. Press it and it listens for the
  next incoming message ("Listening…") and captures it; press it again to cancel.
  While it listens, incoming messages fire nothing. It also stops when you leave
  the section, and by itself within seconds if the panel is closed.
- By hand: **Channel** (1–16) and **Note / CC #** (0–127) for MIDI, or
  an **/address** for OSC.

**Action** — what the source does:

| Action | Options |
|--------|---------|
| **Transport** | GO, PANIC, Pause, Resume, Next, Previous. |
| **Cue** | The cue, chosen from the list + mode: **Go** (fire) or **Standby** (select). |
| **Action Button** | A button cell: page, row and column, counted from 0. |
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
  detected ports offered as suggestions). Windows may add a number to the name
  (`loopMIDI Port 1`) that changes when you plug in something else; Spectra
  ignores it, so the name alone is enough. With two identical devices it does not
  guess: write the full name of the one you want. On a Mac the name has to match
  exactly, final number included: `IAC Driver Bus 1` and `IAC Driver Bus 2` are two
  ports.
- **Settings → HTTP** — **Name**, **Base URL**, and default **Headers** (a cue's
  own headers merge over these).

![Settings, OSC: a destination with its name, address and port](../images/settings-osc.png)

The cue then picks a destination and fills in the message — see
[Cue types in depth](05-cue-types.md).

## Feedback (lighting a surface)

**Settings → Feedback** maps show **state** to a MIDI **output**, so a controller's
LEDs track what Spectra is doing.

![Settings, Feedback: a cue bound to a MIDI note](../images/settings-feedback.png)

- **State**: a **cue**, an **Action Button** (page, row and column, counted from 0), or the
  **transport** (paused / running).
- **Output**: a MIDI **destination**, message **type** (note on or CC),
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
- The **OSC input port**, where incoming OSC is received, is set in the same place,
  from the panel inside OBS; restart OBS to apply.
