# Cue types in depth

Each cue type adds its own section to the inspector, on top of the common fields
in [Working with cues](04-working-with-cues.md). The fields below are the ones
each type shows.

## Audio

Plays a sound file into one or more buses.

| Field | Notes |
|-------|-------|
| **Audio file** | `.wav .mp3 .flac .ogg .m4a`. Browse imports the file into the show folder. |
| **Sends** | One or more buses, each with its own level (dB fader). |
| **Volume** | Master level (dB fader, tops out at unity — it will not over-amplify). |
| **Loop** | When off, **Play count** sets how many times it plays (≥ 1). When on, **Loop count** sets the number of loops (0 = forever). |
| **Speed** | Playback rate, 0.1–2.0 (1 = normal; changing it shifts pitch). |
| **Media in (ms)** | In-point within the file. |
| **Media out (ms)** | Out-point (derived from in-point + duration × speed). |

The **Waveform** tab is the audio clip editor for this cue — see
[The waveform editor](#the-waveform-editor).

## Video

Plays video to the program output. Shares all of the audio fields above (file
filters: `.mp4 .mkv .mov .webm`), plus on-screen geometry:

| Field | Notes |
|-------|-------|
| **X (px)** / **Y (px)** | Position. |
| **Scale (x)** | Scale factor. |
| **Rotation (deg)** | Rotation. |
| **Opacity (0-1)** | Opacity. |
| **Anchor** | One of nine anchor points (`top_left` … `bottom_right`). |
| **Fill mode** | `fit`, `fill`, or `stretch`. |

A fade on a video cue couples **opacity and volume together** from zero. The
**Waveform** tab (audio) and the **Warp** tab (corner-pin) both apply.

## Image

Shows a still image over the program. Uses the same geometry fields as video
(file filters: `.png .jpg .jpeg .bmp .gif .webp`); it has no audio, so no
Sends/Volume/loop fields. Its on-screen time is set by the cue's **Duration**;
fades act on opacity. The **Warp** tab applies.

## Control

Acts on another cue instead of playing media of its own.

| Field | Shown when | Notes |
|-------|-----------|-------|
| **Target cue** | always | The cue to act on. |
| **Action** | always | `fade`, `start`, `stop`, `pause`, `resume`, or `devamp`. |
| **Fade time** | action = fade or start | The fade/ramp time (this is the cue's Duration, surfaced here). |
| **Param to fade** | action = fade | `volume` / `opacity`; blank = auto. |
| **Fade to** | action = fade | Target level (dB fader). |
| **Curve** | action = fade or start | `linear`, `ease_in`, `ease_out`, `s_curve`. |
| **Stop target at end** | action = fade | Stop the target when the fade completes. |

A fresh Control cue defaults to fade-to-silence-and-stop.

## Group

Holds child cues and fires them according to its **Group mode**:

| Mode | Behaviour |
|------|-----------|
| **Timeline** | All children start together; each child's pre-wait is its offset on the timeline. The group ends when every child has finished. Editable in the **Timeline** tab. |
| **Playlist** | Children play one after another. **Repeat** loops the list until stopped; **Shuffle** randomises the order. |
| **Start first, enter group** | Fires the first child and leaves the next child on standby (the playhead moves into the group). |
| **Start first, exit group** | Fires the first child; the playhead stays after the group. |

## OBS

Drives OBS itself. A single **Action** field selects what it does; the fields
below appear only for the actions that need them, and OBS objects are picked from
live dropdowns (use **Refresh OBS** to re-read the environment).

| Action | Needs |
|--------|-------|
| `set_scene`, `transition` | **Scene** |
| `show_source`, `hide_source` | **Scene** (blank = current) + **Source** |
| `mute`, `unmute` | **Source** |
| `enable_filter`, `disable_filter` | **Source** + **Filter** |
| `trigger_hotkey` | **Hotkey** |
| `rec_start`, `rec_stop`, `stream_start`, `stream_stop` | — |

The names are resolved when the cue fires, not when you pick them, so a scene,
source, filter or hotkey renamed or deleted afterwards is only found missing at
that point. It is reported like any other cue error: a notice, and a line in the
**Log** tab naming what was not found. A `transition` asked for while Studio Mode
is off reports the same way.

## OSC

Sends an OSC message to a named destination (configured in **Settings → OSC**).

| Field | Notes |
|-------|-------|
| **Destination** | A named OSC destination. |
| **Address** | The OSC address, e.g. `/scene/3/go`. |
| **Arguments** | Typed arguments: `i` (int), `f` (float), `s` (string), `T` (true), `F` (false). |

## MIDI

Sends MIDI messages to a named output port (configured in **Settings → MIDI**).

| Field | Notes |
|-------|-------|
| **Destination** | A named MIDI destination. |
| **Messages** | One or more messages: type (`note_on`, `note_off`, `cc`, `program_change`), channel (1–16), number (0–127), and value/velocity (0–127; not used for `program_change`). |

## HTTP

Sends an HTTP request to a named destination (configured in **Settings → HTTP**).
The request is fire-and-forget; a failure surfaces as an error notice that stays
on screen until you dismiss it, and is recorded in the **Log** tab.

| Field | Notes |
|-------|-------|
| **Destination** | A named HTTP destination (base URL + default headers). |
| **Method** | `GET`, `POST`, `PUT`, `PATCH`, or `DELETE`. |
| **Path** | Appended to the destination's base URL. |
| **Headers** | Per-request headers (merged over the destination's defaults; the cue wins). |
| **Body** | Request body. |

Configuring OSC / MIDI / HTTP destinations is covered in
[External control](09-external-control.md).

## The waveform editor

For audio and video cues, the **Waveform** tab shows the clip's audio and lets you
edit it directly:

- **In / out points** — trim where playback starts and ends.
- **Loop region** — set a loop within the clip; **Devamp** leaves the loop and
  plays the tail out.
- **Fades** — fade in/out with the curve shapes.
- **Automation** — draw a **Volume** or **Pan** envelope over the clip (pick the
  lane with the Volume/Pan selector).
- **Zoom** and a **Mono / stereo** view for multi-channel files.

## The warp editor (corner-pin)

For video and image cues, the **Warp** tab lets you drag the four corners of the
image to keystone/corner-pin it onto a surface, with a live preview.
