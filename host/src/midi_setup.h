// SPDX-License-Identifier: GPL-3.0
#pragma once

namespace spectra::host {

// Changes every time the system's MIDI devices do. The hotplug scans compare it
// next to the port count, because a device unplugged and back between two scans
// leaves the count as it was and the open port dead. Called on the Qt main
// thread, whose run loop is what brings the notice.
//
// CoreMIDI and Windows say so; elsewhere the count is all there is.
#if defined(__APPLE__) || defined(_WIN32)
unsigned int midi_setup_changes();
#else
inline unsigned int midi_setup_changes() { return 0; }
#endif

// Ends the notices, once nothing calls the above any more. Windows would go on
// calling into a DLL that is no longer there.
#ifdef _WIN32
void midi_setup_stop();
#else
inline void midi_setup_stop() {}
#endif

}  // namespace spectra::host
