// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra/show.h>   // TriggerSource

namespace spectra::host {

// A normalized incoming control message (MIDI or OSC). `value` carries
// velocity / CC value (0 otherwise); the CC rising-edge gate reads it.
// `from_loopback` gates network-origin command actions (MIDI is always local).
struct InboundMessage {
    spectra::TriggerSource source;
    int value{0};
    bool from_loopback{true};
};

}  // namespace spectra::host
