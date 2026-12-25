// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <optional>
#include <string>
#include <vector>

namespace spectra::host {

// Which of the enumerated ports a stored name means. On Windows RtMidi appends the
// port's position to its name ("loopMIDI Port 1"), so the same device is spelled
// differently as soon as another one is plugged in, and nobody typing the name
// Windows shows would add it. The exact spelling wins; otherwise the position is
// ignored, on the listed names first and then on the stored one too. Two devices
// that share a name stay unresolved rather than guessed.
std::optional<unsigned int> match_midi_port(const std::vector<std::string>& ports,
                                            const std::string& wanted);

}  // namespace spectra::host
