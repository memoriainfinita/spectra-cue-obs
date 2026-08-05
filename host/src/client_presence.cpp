// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/client_presence.h>

namespace spectra::host {

void ClientPresence::stream_opened(const std::string& client) {
    Entry& e = clients_[client];
    ++e.streams;
    e.gone_since.reset();   // a reconnect cancels a pending expiry
}

void ClientPresence::stream_closed(const std::string& client, std::chrono::milliseconds now) {
    auto it = clients_.find(client);
    if (it == clients_.end()) return;
    if (it->second.streams > 0) --it->second.streams;
    // Only the last stream starts the clock: a panel mid-reconnect can briefly
    // hold two, and the old one closing must not condemn the new one.
    if (it->second.streams == 0) it->second.gone_since = now;
}

void ClientPresence::seen(const std::string& client, std::chrono::milliseconds now) {
    auto it = clients_.find(client);
    if (it == clients_.end()) {
        Entry e;
        e.gone_since = now;   // no stream yet: it is on the clock from the start
        clients_.emplace(client, e);
        return;
    }
    // A known client is left exactly as it is: restarting the clock on a call
    // would keep a live panel from ever being reaped, and clearing gone_since
    // would keep a departed one alive on its own in-flight replies.
}

std::vector<std::string> ClientPresence::expired(std::chrono::milliseconds now) {
    std::vector<std::string> out;
    for (auto it = clients_.begin(); it != clients_.end();) {
        const auto& gone = it->second.gone_since;
        if (gone && now - *gone > grace_) {
            out.push_back(it->first);
            it = clients_.erase(it);   // reported once, then forgotten
        } else {
            ++it;
        }
    }
    return out;
}

}  // namespace spectra::host
