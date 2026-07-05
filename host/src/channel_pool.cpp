// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/channel_pool.h>

namespace spectra::host {

std::optional<int> ChannelPool::acquire() {
    for (int ch = lo_; ch <= hi_; ++ch) {
        if (used_.count(ch) == 0) {
            used_.insert(ch);
            return ch;
        }
    }
    return std::nullopt;
}

void ChannelPool::release(int channel) { used_.erase(channel); }

}  // namespace spectra::host
