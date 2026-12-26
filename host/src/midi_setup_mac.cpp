// SPDX-License-Identifier: GPL-3.0
#include "midi_setup.h"

#include <atomic>

#include <CoreMIDI/CoreMIDI.h>

namespace spectra::host {
namespace {

std::atomic<unsigned int> g_changes{0};

void on_notice(const MIDINotification* notice, void*) {
    if (notice->messageID == kMIDIMsgSetupChanged) ++g_changes;
}

}  // namespace

unsigned int midi_setup_changes() {
    // Kept for the life of the process, like RtMidi's own client.
    static const MIDIClientRef client = [] {
        MIDIClientRef c{};
        MIDIClientCreate(CFSTR("Spectra Cue"), on_notice, nullptr, &c);
        return c;
    }();
    (void)client;
    return g_changes;
}

}  // namespace spectra::host
