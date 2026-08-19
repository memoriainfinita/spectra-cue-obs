// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/audio_routing.h>

#include <algorithm>

namespace spectra::host {

void RoutingTable::set_sends(void* voice, std::vector<RoutedSend> sends) {
    // Last level wins per bus. Summing two sends to one bus would double it,
    // which is the rule audio_cue already applies.
    std::vector<RoutedSend> deduped;
    for (const RoutedSend& s : sends) {
        auto it = std::find_if(deduped.begin(), deduped.end(),
                               [&](const RoutedSend& d) { return d.bus == s.bus; });
        if (it != deduped.end())
            it->level = s.level;
        else
            deduped.push_back(s);
    }
    std::lock_guard<std::mutex> lock(mx_);
    pending_[voice] = std::move(deduped);
}

void RoutingTable::remove_voice(void* voice) {
    std::lock_guard<std::mutex> lock(mx_);
    pending_.erase(voice);
}

void RoutingTable::remove_bus(void* bus) {
    std::lock_guard<std::mutex> lock(mx_);
    for (auto& entry : pending_) {
        auto& sends = entry.second;
        sends.erase(std::remove_if(sends.begin(), sends.end(),
                                   [&](const RoutedSend& s) { return s.bus == bus; }),
                    sends.end());
    }
}

void RoutingTable::publish() {
    std::shared_ptr<const Table> copy;
    {
        std::lock_guard<std::mutex> lock(mx_);
        copy = std::make_shared<const Table>(pending_);
    }
    std::atomic_store_explicit(&live_, copy, std::memory_order_release);
}

std::shared_ptr<const RoutingTable::Table> RoutingTable::snapshot() const {
    return std::atomic_load_explicit(&live_, std::memory_order_acquire);
}

const std::vector<RoutedSend>* RoutingTable::sends_for(void* voice) const {
    auto table = snapshot();
    if (!table) return nullptr;
    auto it = table->find(voice);
    return it == table->end() ? nullptr : &it->second;
}

}   // namespace spectra::host
