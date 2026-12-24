# Audio and buses

Audio in Spectra flows through **buses**. An audio cue (or a video cue with sound)
sends its audio to one or more buses; each bus mixes what it receives and routes
it to OBS's audio tracks.

## Sends (per cue)

In an audio or video cue's inspector, the **Sends** field lists the buses the cue
plays into. Each send has its own level (dB fader), so one cue can feed several
buses at different levels. A cue with no working bus is marked broken.

## Managing buses (Settings → Buses)

**Settings → Buses** manages the show's buses. **Add bus** creates one; every show
has a **main** bus that cannot be removed. Which buses a *cue* sends to stays in
that cue's inspector (**Sends**, above): the dialog defines the buses, the
inspector assigns them.

Each bus row has:

| Control | Notes |
|---------|-------|
| **Name** | Rename the bus. |
| **Volume** | Level fader with a dB readout. |
| **Mute** (**M**) | Mute/unmute the bus. |
| **Balance** | L/R balance; double-click to re-centre. |
| **Tracks 1–6** | Which of OBS's six audio tracks the bus routes to. |
| **Monitoring** | No monitoring, Monitor only, or Monitor and output. A bus that has never set it uses the default in **Settings → General**. |
| **✕** | Remove the bus (not shown for main). |

Bus faders, mute, and balance take effect live; the show learns their values when
you save.
