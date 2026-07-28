// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <optional>
#include <vector>

#include <spectra_host/inbound_message.h>

namespace spectra::host {

// Parse one MIDI channel-voice message. Returns nothing for note-off (incl.
// note-on velocity 0), unsupported status, or truncated input.
std::optional<InboundMessage> parse_midi(const std::vector<unsigned char>& bytes);

}  // namespace spectra::host
