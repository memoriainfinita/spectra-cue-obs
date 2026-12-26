// SPDX-License-Identifier: GPL-3.0
#include "midi_port_match.h"

namespace spectra::host {

namespace {

std::string without_position(const std::string& name) {
    const auto end = name.find_last_not_of("0123456789");
    if (end == std::string::npos || end + 1 == name.size() || end == 0 || name[end] != ' ')
        return name;
    return name.substr(0, end);
}

}  // namespace

std::optional<unsigned int> match_midi_port(const std::vector<std::string>& ports,
                                            const std::string& wanted,
                                            bool names_carry_position) {
    if (wanted.empty()) return std::nullopt;
    if (!names_carry_position) {
        std::optional<unsigned int> found;
        for (unsigned int i = 0; i < ports.size(); ++i) {
            if (ports[i] != wanted) continue;
            if (found) return std::nullopt;
            found = i;
        }
        return found;
    }
    for (unsigned int i = 0; i < ports.size(); ++i)
        if (ports[i] == wanted) return i;
    for (const std::string& name : {wanted, without_position(wanted)}) {
        std::optional<unsigned int> found;
        int hits = 0;
        for (unsigned int i = 0; i < ports.size(); ++i)
            if (without_position(ports[i]) == name) { found = i; ++hits; }
        if (hits == 1) return found;
        if (hits > 1) return std::nullopt;
    }
    return std::nullopt;
}

}  // namespace spectra::host
