// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <filesystem>
#include <string>
#include <system_error>

namespace spectra::host {

// Tells one content of a path from the next: a file replaced or saved again gets
// another stamp. Opaque, only good to compare. Empty when there is no file.
// `file` is UTF-8, like every path in a show.
inline std::string file_stamp(const std::string& file) {
    std::error_code ec;
    const std::filesystem::path p = std::filesystem::u8path(file);
    const auto size = std::filesystem::file_size(p, ec);
    if (ec) return {};
    const auto when = std::filesystem::last_write_time(p, ec);
    if (ec) return {};
    return std::to_string(static_cast<long long>(when.time_since_epoch().count())) + "-"
           + std::to_string(size);
}

}   // namespace spectra::host
