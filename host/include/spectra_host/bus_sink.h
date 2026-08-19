// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <cstdint>

namespace spectra::host {

// Where one bus's mixed block goes. The plugin implements this over
// obs_source_output_audio; a test implements it by recording what arrived.
class BusSink {
public:
    virtual ~BusSink() = default;
    virtual void emit_block(const float* const* data, std::size_t frames,
                            std::uint64_t timestamp_ns) = 0;
};

}   // namespace spectra::host
