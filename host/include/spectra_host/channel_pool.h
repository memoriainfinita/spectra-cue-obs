// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <optional>
#include <set>

namespace spectra::host {

// Dynamic pool over a configurable output-channel range. OBS shares the 64
// channels (channel 0 = main, others used by OBS and plugins), so the range
// is configurable and exhaustion is a normal, survivable condition (spec §2).
class ChannelPool {
public:
    ChannelPool(int lo, int hi) : lo_(lo), hi_(hi) {}
    std::optional<int> acquire();
    void release(int channel);
    bool in_use(int channel) const { return used_.count(channel) > 0; }

private:
    int lo_;
    int hi_;
    std::set<int> used_;
};

}  // namespace spectra::host
