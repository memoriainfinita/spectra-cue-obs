// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace spectra::host {

// Which panels are still here. Presence is measured in time, not on the socket
// edge: the panel's EventSource reconnects by itself, so a dropped stream is
// usually a blip, and freeing a plugin's sockets on it would leave the plugin
// silent forever with nothing to reopen them. Pure: the clock comes in as an
// argument, so the policy is testable without Qt.
class ClientPresence {
public:
    explicit ClientPresence(std::chrono::milliseconds grace) : grace_(grace) {}

    void stream_opened(const std::string& client);
    void stream_closed(const std::string& client, std::chrono::milliseconds now);
    // A call from a client with no stream yet (a plugin opening a resource in
    // activate, which runs before the panel connects). Starts the same clock,
    // and leaves a client whose stream is up alone.
    void seen(const std::string& client, std::chrono::milliseconds now);
    // Clients whose grace ran out. Each is reported once and then forgotten:
    // the caller releases their resources, and repeating that would be work
    // done on every tick forever.
    std::vector<std::string> expired(std::chrono::milliseconds now);

private:
    struct Entry {
        int streams{0};
        std::optional<std::chrono::milliseconds> gone_since;
    };
    std::chrono::milliseconds grace_;
    std::map<std::string, Entry> clients_;
};

}  // namespace spectra::host
