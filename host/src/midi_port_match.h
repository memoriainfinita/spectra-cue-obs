// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <optional>
#include <string>
#include <vector>

namespace spectra::host {

// Whether RtMidi appends the port's position to its name. It does with Windows'
// API and not with CoreMIDI, where a number at the end belongs to the device:
// "IAC Driver Bus 1" and "IAC Driver Bus 2" are two ports.
#ifdef _WIN32
constexpr bool kMidiNamesCarryPosition = true;
#else
constexpr bool kMidiNamesCarryPosition = false;
#endif

// Which of the enumerated ports a stored name means. Where the names carry a
// position ("loopMIDI Port 1"), the same device is spelled
// differently as soon as another one is plugged in, and nobody typing the name
// Windows shows would add it. The exact spelling wins; otherwise the position is
// ignored, on the listed names first and then on the stored one too. Two devices
// that share a name stay unresolved rather than guessed. Without positions only
// the exact spelling counts.
std::optional<unsigned int> match_midi_port(const std::vector<std::string>& ports,
                                            const std::string& wanted,
                                            bool names_carry_position = kMidiNamesCarryPosition);

}  // namespace spectra::host
