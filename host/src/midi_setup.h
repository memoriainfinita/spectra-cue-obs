// SPDX-License-Identifier: GPL-3.0
#pragma once

namespace spectra::host {

// Changes every time the system's MIDI devices do. The hotplug scans compare it
// next to the port count, because a device unplugged and back between two scans
// leaves the count as it was and the open port dead. Called on the Qt main
// thread, whose run loop is what brings the notice.
//
// Only CoreMIDI says so; elsewhere the count is all there is.
#ifdef __APPLE__
unsigned int midi_setup_changes();
#else
inline unsigned int midi_setup_changes() { return 0; }
#endif

}  // namespace spectra::host
