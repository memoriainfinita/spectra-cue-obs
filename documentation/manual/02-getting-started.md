# Getting started

## Installing

Spectra needs OBS Studio 32.1.1 or newer, on Windows or on macOS 13 or later.

### On Windows

1. Download the installer (`spectra-cue-obs-setup-….exe`) from the
   [releases page](https://github.com/memoriainfinita/spectra-cue-obs/releases).
2. Close OBS.
3. Run the installer. It is not signed, so Windows may stop it with a window titled
   **Windows protected your PC**. Choose **More info**, and then the **Run anyway**
   button that appears. If the window does not come up, go on to the next step.
4. Read the first page, which lists what goes where, and press **Next**.
5. Choose which OBS it is for: the installed one (from the OBS installer or from
   Steam) or a portable copy.

   ![The installer asking which OBS: the installed one, with its folder, or a portable copy](../images/install-which-obs.png)

   For a portable copy, the next page asks for its folder, the one that holds `bin`
   and `data`.

   ![The installer asking for the folder of the portable OBS](../images/install-portable.png)

6. If Spectra was already there, the installer says that it will be replaced. Press
   **OK**, then **Install**.
7. Start OBS. If the panel is not on screen, open it with **Docks → Spectra Cue**.

The release also has a zip with the same files and an `INSTALL.txt`, for copying
them by hand.

### On a Mac

The same installer is for Apple and Intel Macs. It installs for your user only and
asks for no administrator password.

1. Download the installer (`spectra-cue-obs-…-macos.pkg`) from the
   [releases page](https://github.com/memoriainfinita/spectra-cue-obs/releases).
2. Quit OBS.
3. Open the installer. It is not signed by Apple, so macOS stops it the first time.
   Close that message without moving the file to the Trash.
4. Open **System Settings → Privacy & Security**, go down to the message about the
   installer and press **Open Anyway**. macOS asks for your password to confirm.

   ![System Settings, Privacy & Security: the installer was blocked, with the Open Anyway button](../images/open-anyway-mac.jpg)

5. Read the first page, which lists what goes where, and follow the steps.

   ![The installer on a Mac: where the plugin and the example shows go, and the requirements](../images/install-mac.jpg)

6. Start OBS. If the panel is not on screen, open it with **Docks → Spectra Cue**.

   ![OBS on a Mac with the Spectra Cue dock beside the preview](../images/obs-window-mac.jpg)

macOS asks for two permissions when they are first needed, on behalf of OBS:

- **Files in your Documents folder**, when you open a show that is there, like the
  examples. Until you answer, the panel waits.
- **Devices on your local network**, when a cue sends OSC or HTTP to other equipment.
  Without it those cues fail.

Both can be changed later in **System Settings → Privacy & Security**.

There is also a zip with the same files and an `INSTALL.txt`, for copying them by hand.

### The example shows

Two example shows are copied to `Spectra/example-shows`, inside your Documents folder. Open
`01-tour.spectra` and press GO from the top: each cue's name says what to do and
what to expect.

### Updating and uninstalling

To update, close OBS and run the newer installer, on Windows or on a Mac. Your settings and your shows
are not touched.

To uninstall from an installed OBS on Windows, use **Apps & features**. A portable
OBS has no entry there: delete the paths the installer lists on its first page.

On a Mac, quit OBS, choose **Go → Go to Folder** in Finder, enter
`~/Library/Application Support/obs-studio/plugins` and delete `spectra-cue-obs.plugin`.

In every case your settings, your panel plugins and the example shows stay where
they are.

## Opening the panel

Spectra installs as an OBS dock titled **Spectra Cue**. Toggle it from OBS's Docks
menu and place it wherever you like in the OBS window. The dock holds the whole
Spectra interface.

The panel is in English and Spanish, and follows the language OBS is set to.
Error messages that come from the engine, and what plugins write, stay in English.

![The Spectra panel: transport bar, cue list, action buttons, sidebar and inspector](../images/panel.png)

## Starting or opening a show

The transport bar at the top has the show controls:

- **New** — start an empty show. If the current show has unsaved changes, Spectra
  asks before discarding them.
- **Open** — open an existing `.spectra` show. If a newer autosave of that show
  exists, Spectra offers to restore it (see [Files and recovery](10-files-and-recovery.md)).
- **Save** / **Save As** — save the show. A show lives in its own folder; Save As
  creates that folder for you. The first Save of a never-saved show behaves like
  Save As.

Unsaved changes are tracked; the transport bar reflects them and the New/Open
prompts guard against losing them.

## Running a show

The transport controls:

- **GO** — fire the standby cue (the playhead) and advance the playhead to the
  next cue.
- **PANIC** — fade everything out and stop it. Half a second by default, set in
  **Settings → General**. A second PANIC during the fade cuts at once.
- **Pause** / **Resume** — pause and resume the whole transport.

You can also fire cues out of sequence (per-cue Play), from Action Buttons, or
from bound MIDI/OSC controls — see [Playback and transport](07-playback-and-transport.md)
and [Action Buttons](08-action-buttons.md).

## Keyboard control

### Panel shortcuts

While the Spectra panel has focus:

| Key | Does |
|-----|------|
| **Space** | GO — fire the standby cue. |
| **Escape** | PANIC — fade everything out; again to cut at once. |
| **↑** / **↓** | Move the playhead up and down the list without firing. |
| **Shift+↑** / **Shift+↓** | Extend the selection. |
| **Ctrl+A** | Select every cue in the list. |
| **Ctrl+C** / **Ctrl+X** / **Ctrl+V** | Copy, cut and paste the selected cues. |
| **Ctrl+D** | Duplicate the selected cues. |
| **Delete** | Delete the selected cues (Spectra asks first if one is playing). |
| **Ctrl+Z** / **Ctrl+Shift+Z** | Undo / Redo. |
| Any single character | Fires the Action Button bound to that key on the active page — see [Action Buttons](08-action-buttons.md). |

On a Mac, **⌘** works as well as **Ctrl**, and **Delete** is the forward delete key:
**fn+⌫** on a laptop.

These are deliberately inhibited where they would do harm:

- While you are typing in a text field.
- While a dialog is open — so Space cannot fire a GO behind a settings dialog.
- When the focused control is a button or link: there Space and Enter press it,
  rather than firing the global action.
- While a dropdown list is open — there the arrow keys walk the list, Enter
  chooses, and Escape closes it without choosing.

Holding a key down does not repeat the action.

### Without a mouse

**Tab** reaches every control, and **Enter** or **Space** presses it. Besides:

| On | Keys |
|----|------|
| A cue type in the palette | **Enter** adds a cue of that type. |
| A list or button set | **Enter** makes it active, **F2** renames it. |
| A panel border | The arrow keys resize it. |
| A progress bar in Active Cues, or the Warp one | **←** / **→** seek, **Home** goes to the start. |
| A Warp corner | The arrow keys move it by 1 %, with **Shift** by 10 %. |

The standby cue is announced to screen readers as it changes. Two things still
need a mouse: drawing in the waveform editor (trim, loop region and automation
points) and moving blocks on the timeline. Trims, fades and pre-waits can be typed
in the inspector instead; automation points and the loop region cannot.

### OBS hotkeys

Spectra also registers five OBS hotkeys. They have **no default keys** — assign
them in OBS's Settings → Hotkeys:

- **Spectra: GO**
- **Spectra: PANIC**
- **Spectra: PAUSE toggle**
- **Spectra: Select previous cue**
- **Spectra: Select next cue**

Because they are OBS hotkeys, they work even when the Spectra dock is not focused
— which is the difference that matters: the panel shortcuts above need the panel
to have focus.

## Network access

The panel is served locally and can also be opened from another device on the
same network, in a browser — any device with one. There is no native app. Open
**Settings** from the transport bar and pick **Network**, under the
**Application** block:

- It shows **one** address: the one this machine answers on for the rest of the
  network. This machine often has several — a VPN, a virtual machine, WSL — and
  only one of them is reachable from elsewhere on the network.
- If that one does not work, **Other addresses on this machine** lists the rest.
- **Copy** puts one on the clipboard. If the browser refuses — some do over a
  plain network connection — the panel says so instead of claiming it copied;
  select the address and copy it by hand.
- **Port** sets the network port. After changing it, **restart OBS to apply**
  (the panel shows "Saved. Restart OBS to apply.").
- **OSC input port** sets where incoming OSC is received, also after a restart.

![Settings, Network: the address to open from another device, the port and the OSC input port](../images/settings-network.png)

There is no password: anyone on the same network who opens that address can run
the show. Use a network you control. Opening and saving shows, choosing files,
switching plugins and changing the application settings stay reserved to the
panel inside OBS.

A panel left open in another browser across an **OBS restart** stops working: its
session ended with the previous run of OBS. The transport bar says *"This tab is
from an earlier session"* and offers **Reload**, which brings it back. That is
different from **"Reconnecting…"**, which means OBS or the network is not
answering and the panel is waiting for it to come back on its own.

The control surface behind this is documented in
[`../control-api.md`](../control-api.md).
