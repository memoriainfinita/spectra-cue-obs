// SPDX-License-Identifier: GPL-3.0
#include <c1_tap.h>

#include <cstdlib>
#include <cstring>

namespace spectra::host {

bool c1_tap_from_env(const char* value) {
    if (!value || !*value) return false;
    if (std::strcmp(value, "0") == 0) return false;
    if (std::strcmp(value, "off") == 0) return false;
    if (std::strcmp(value, "false") == 0) return false;
    return true;
}

bool c1_enabled() {
    static const bool on = c1_tap_from_env(std::getenv("SPECTRA_C1"));
    return on;
}

}   // namespace spectra::host
