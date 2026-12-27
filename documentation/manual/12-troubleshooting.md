# Troubleshooting

Two places say what went wrong: the **Log** tab in the sidebar, for the show, and
the OBS log (**Help → Log Files** in OBS), for the plugin itself. Lines from
Spectra start with `spectra:`.

## Spectra Cue is not in the Docks menu

OBS did not load the plugin.

- **OBS older than 32.1.1.** The OBS log says `LoadLibrary failed` with `(126)`
  for `spectra-cue-obs.dll`. Update OBS.
- **On a Mac, copied by hand from the zip**, the plugin keeps the mark macOS puts on
  downloads, and is not loaded. `INSTALL.txt` has the command that takes it off.
- **Installed for the wrong OBS.** A portable OBS only reads its own folder, and an
  installed one does not read a portable's. Run the installer again and choose the
  other option.
- **OBS started in Safe Mode**, which leaves out third-party plugins. Restart it
  normally.

## OBS hangs when it starts

There may be two copies of Spectra. OBS loads every folder it finds under
`C:\ProgramData\obs-studio\plugins`, whatever its name, so an old copy renamed
beside the new one loads as well. On a Mac the folder is
`~/Library/Application Support/obs-studio/plugins`. Move the old one out of `plugins` altogether.

## On a Mac, the panel stops when I open a show

Look for a message from macOS, perhaps behind another window: it is asking whether OBS
may read the folder where the show is. The panel waits for the answer. If you already
said no, allow it in **System Settings → Privacy & Security → Files and Folders**, and
restart OBS.

## A cue plays and I hear nothing

- The bus is probably not monitored: it is reaching the recording and the stream,
  but not the speakers. See
  [Hearing the show on this machine](06-audio-and-buses.md#hearing-the-show-on-this-machine).
- If it is monitored, check the **Monitoring Device** in OBS, under **Settings →
  Audio → Advanced**.
- Check the cue's **Sends** and **Volume**, and the bus's level, **M** and tracks.

## A cue is marked broken

It cannot play as configured. The usual reasons are a media file that is no longer
there, a Control cue without a target, or a send to a bus that was removed. Fix it
in the inspector. See [Relinking](10-files-and-recovery.md#relinking) for files that moved.

## A cue does nothing when I press GO

Look at the status column: a **disarmed** cue does not fire. Otherwise the **Log**
says why. For an OBS cue it is often a scene or source renamed since you
picked it.

## MIDI does not arrive, or does not go out

- **Going out:** the error names the destination. Compare its **Output port** with
  the ports Spectra suggests in **Settings → MIDI**. With two identical devices the
  full name is needed.
- **Coming in:** use **Learn** in **Settings → Control** and send the message. If
  it is captured, check the action. If not, check that the device is connected and that no other program holds it:
  many Windows MIDI drivers admit one program at a time.

## On a Mac, an OSC or HTTP cue fails

If the error is **Unable to send a message** or **Host unreachable** and the other device
is on and on the same network, OBS may lack permission for the local network. Allow it in
**System Settings → Privacy & Security → Local Network**.

## OSC does not arrive

- **Settings → Control** warns when another program holds the OSC input port. Free
  it, or change it in **Settings → Network**, and restart OBS.
- Check that the sender uses this machine's address and that port, 9000 by default,
  over UDP.
- On a Mac, a program on the same machine cannot listen on 9000 while Spectra does. Give one
  of the two another port.
- Windows Firewall may be blocking OBS on this network.

## Another device cannot open the panel

- Use the address in **Settings → Network**. If it does not answer, try the ones
  under **Other addresses on this machine**.
- Both have to be on the same network. Guest Wi-Fi often keeps devices apart.
- Windows Firewall may be blocking OBS on this network.
- If the port was taken when OBS started, Spectra uses another one for that
  session. The OBS log gives the address, in the line `spectra: panel on`. Choose
  a free **Port** and restart OBS.

## The panel says "This tab is from an earlier session"

OBS restarted. Press **Reload**.

## A plugin leaves the panel unusable

Open it in [safe mode](11-plugins.md#safe-mode) and switch the plugin off.

## Reporting a problem

Open an [issue](https://github.com/memoriainfinita/spectra-cue-obs/issues) with the
OBS version, what you did, what you expected and what happened. The OBS log helps;
read it before attaching it, because it contains file paths and network addresses.
