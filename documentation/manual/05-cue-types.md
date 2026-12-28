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
| **Speed (1 = normal; pitch shifts)** | Playback rate, 0.1–2.0. Changing it shifts the pitch. |
| **Media in (ms)** | In-point within the file. |
| **Media out (ms)** | Out-point within the file. Setting **Duration** moves it (in-point + duration × speed); emptying either one plays to the end of the file. |

The **Waveform** tab is the audio clip editor for this cue — see
[The waveform editor](#the-waveform-editor).

## Video

Plays video to the program output. Shares all of the audio fields above (file
filters: `.mp4 .mkv .mov .webm`), plus on-screen geometry:

| Field | Notes |
|-------|-------|
| **X (px)** / **Y (px)** | Offset from the anchor. |
| **Scale (x)** | Scale factor. |
| **Rotation (deg)** | Rotation. |
| **Opacity (0-1)** | Opacity. |
| **Anchor** | The point of the output it is placed from: one of nine, from **Top left** to **Bottom right**. **Center** by default. |
| **Fill mode** | **Fit** (all of it visible), **Fill** (covers the output, cropping) or **Stretch** (ignores the proportions). |

A fade on a video cue couples **opacity and volume together** from zero. The
**Waveform** tab (audio) and the **Warp** tab (corner-pin) both apply.

With a **Media in**, some videos start a little earlier than asked. OBS jumps to the
keyframe before that point, and a video with few keyframes has them far apart. If the
start has to be exact, export the video with more keyframes, or already trimmed.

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
| **Action** | always | **Fade**, **Start**, **Stop**, **Pause**, **Resume** or **Devamp (leave loop)**. |
| **Fade time** | action = Fade or Start | The fade/ramp time (this is the cue's Duration, surfaced here). |
| **Param to fade** | action = Fade | Automatic, Volume or Opacity. |
| **Fade to** | action = Fade | Target level (dB fader). |
| **Curve** | action = Fade or Start | **Linear**, **Ease in**, **Ease out** or **S-curve**. |
| **Stop target at end** | action = Fade | Stop the target when the fade completes. |

A fresh Control cue defaults to fade-to-silence-and-stop.

## Group

Holds child cues and fires them according to its **Group mode**:

| Mode | Behaviour |
|------|-----------|
| **Timeline** | All children start together; each child's pre-wait is its offset on the timeline. The group ends when every child has finished. Editable in the **Timeline** tab. |
| **Playlist** | Children play one after another. **Repeat** loops the list until stopped; **Shuffle** randomises the order. |
| **Start first, enter group** | Fires the first child and leaves the next child on standby (the playhead moves into the group). |
| **Start first, exit group** | Fires the first child; the playhead stays after the group. |

![The Timeline tab: four children of a group as blocks on a time ruler](../images/timeline.png)

On the timeline, drag a block to change when it starts, or its edges to trim it. A
cue with a finite loop has no right edge to drag: its block shows every pass together.
Blocks snap to each other; hold **Alt** to move freely.

## OBS

Drives OBS itself. A single **Action** field selects what it does; the fields
below appear only for the actions that need them, and OBS objects are picked from
live dropdowns (use **Refresh OBS** to re-read the environment).

| Action | Needs |
|--------|-------|
| **Switch scene**, **Transition** | **Scene** |
| **Show source**, **Hide source** | **Scene** (blank = current) + **Source** |
| **Mute**, **Unmute** | **Source** |
| **Enable filter**, **Disable filter** | **Source** + **Filter** |
| **Trigger hotkey** | **Hotkey** |
| **Start recording**, **Stop recording**, **Start streaming**, **Stop streaming** | — |

The names are resolved when the cue fires, not when you pick them, so a scene,
source, filter or hotkey renamed or deleted afterwards is only found missing at
that point. It is reported like any other cue error: a notice, and a line in the
**Log** tab naming what was not found. A **Transition** asked for while Studio Mode
is off reports the same way.

## OSC

Sends an OSC message to a named destination (configured in **Settings → OSC**).

| Field | Notes |
|-------|-------|
| **Destination** | A named OSC destination. |
| **Address** | The OSC address, e.g. `/scene/3/go`. |
| **Arguments** | Typed arguments: **Integer**, **Decimal**, **Text**, **True** or **False**. |

## MIDI

Sends MIDI messages to a named output port (configured in **Settings → MIDI**).

| Field | Notes |
|-------|-------|
| **Destination** | A named MIDI destination. |
| **Messages** | One or more messages: type (**Note on**, **Note off**, **CC**, **Program change**), channel (1–16), number (0–127), and velocity or value (0–127; not used by **Program change**). |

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

![The waveform editor: a loop region, fades and a volume envelope](../images/waveform.png)

- **In / out points** — drag the markers at the ends to trim where playback
  starts and stops.
- **Loop region** — with **Loop** on, drag its two markers. **Devamp** leaves the
  loop and plays the tail out.
- **Fades** — drag the fade markers; the curve is chosen in the inspector.
- **Position** — click the waveform to seek there.
- **Automation** — turn on **Volume** or **Pan** to edit that envelope:
  double-click adds a point, dragging moves it, double-clicking a point removes
  it. While either is on, clicking does not seek.
- **Zoom** — **−** / **+**, or the mouse wheel. **Shift** + wheel scrolls.
- **Mono** / **Channels** — one waveform, or one per channel.

## The warp editor (corner-pin)

For video and image cues, the **Warp** tab lets you drag the four corners of the
image to fit it onto a surface.

![The warp editor: the four corners of an image dragged out of square](../images/warp.png)

**Preview on output** shows the cue on the program output while you adjust it, even
if it is not playing: the audience sees it too. For a video it adds play/pause and
a progress bar. **Reset** puts the corners back.
