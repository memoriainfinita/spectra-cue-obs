# Plugins

Spectra can be extended with plugins: small pieces of software that add a panel
of their own, a section in Settings, or behaviour that reacts to your show. They
are optional, and Spectra works fully without any.

This page is for running them. If you want to *write* one, see
[`../plugin-api.md`](../plugin-api.md).

## Installing one

A plugin is a folder. Copy it into Spectra's `plugins` folder, which is created
the first time Spectra loads:

| OBS | Folder |
|-----|--------|
| Installed, or from Steam | `%APPDATA%\obs-studio\plugin_config\spectra-cue-obs\plugins` |
| On a Mac | `~/Library/Application Support/obs-studio/plugin_config/spectra-cue-obs/plugins` |
| Portable | `<OBS folder>\config\obs-studio\plugin_config\spectra-cue-obs\plugins` |

It is not the OBS plugins folder: that one is for OBS's own plugins, like Spectra.

Uninstalling is deleting the folder: a plugin keeps its data inside its own
folder, so nothing is left behind anywhere else.

Copying a folder in does **not** start it. Nothing runs until you switch it on.

## Switching one on

![Settings, Plugins: an installed plugin with Enable and Reload](../images/settings-plugins.png)

**Settings → Plugins** lists everything installed, with its name, version, author
and description, and the buttons **Enable** / **Disable** and **Reload**.

A plugin that cannot be loaded is listed too, greyed, **with the reason** — a
manifest that does not parse, an entrypoint that is not there, a plugin built for
a newer Spectra, or one that needs a capability this build does not have. It
never disappears silently.

Which plugins are on is remembered for **this OBS installation**, not for the
show. Opening someone else's show never turns software on on your machine.

### Only from the machine running OBS

Switching plugins on and off, and reloading them, can only be done from the panel
running on the show machine. On a panel opened from another device those
controls are drawn disabled: the list is visible, the switches are not
usable. Changing what software runs on the show machine is not something to do
over the network.

## Reloading one

**Reload** re-reads the plugin from disk without restarting OBS. It is meant for
whoever is developing the plugin: edit the file, press reload, see the change.

Reloading closes anything the plugin had open and clears anything it had
registered with Spectra; the fresh copy sets up its own.

## When a plugin misbehaves

**A plugin that fails does not switch itself off.** The failure is written to the
**Log** tab with the plugin's name in front, and if the broken part was a view,
that view is replaced by a notice while the rest of the panel keeps working.

This is deliberate. Software that turns itself off in the middle of a show,
without anyone asking, takes away something you were using at the worst possible
moment. Spectra tells you and leaves the decision to you.

## Safe mode

If a plugin makes the panel unusable, open it with `?safe=1` at the end of the
URL:

```
http://127.0.0.1:<port>/?safe=1
```

In a browser on the machine running OBS; the port is the one in **Settings →
Network**, 4470 unless you changed it.

The panel starts with no plugins running. The switches on the Plugins screen
still work, so you can turn the offending one off, then reload normally.

One thing to know: safe mode applies to **that panel**, not to the machine. If a
plugin had already asked Spectra to keep something running in the background — a
MIDI note wired to GO, for instance — that is still active, because it lives in
the host and not in the panel. Switching the plugin off is what stops it.

## What plugins are allowed to do

A plugin you install runs with the same privileges as Spectra itself. It can read
and write files, run programs, and open network connections and serial ports. It
can do anything you could do from the panel.

There is no permission system, and that is a deliberate choice rather than an
omission: the meaningful control is deciding what to install, plus the switch and
safe mode. Install plugins you trust, the same way you would with any other
software on the show machine.

Two limits are enforced regardless:

- The parts that touch **this machine** — files, programs, serial ports — are
  refused when the request comes from a panel over the network. Only a panel on
  the machine running OBS can ask for those.
- Everything a plugin opens is closed when you switch it off, including
  programs it started.
