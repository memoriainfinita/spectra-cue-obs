// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

namespace spectra::host {

// One voice feeding one bus, with the bus already resolved. Named apart from
// audio_params.h's Send, which carries a bus id and belongs to the cue: two
// definitions of one name in one namespace corrupt the heap rather than fail
// to build, which is how this was found.
struct RoutedSend {
    void* bus{nullptr};
    float level{1.0f};
};

// Routing the clock can read while a bus is being born or destroyed. The engine
// mutates a pending table under a mutex and publishes it by swapping a shared
// pointer; the clock loads that pointer and never blocks. Today's mixer takes
// bus_mx_ inside the audio callback, which is what this replaces.
class RoutingTable {
public:
    using Table = std::map<void*, std::vector<RoutedSend>>;

    void set_sends(void* voice, std::vector<RoutedSend> sends);
    void remove_voice(void* voice);
    void remove_bus(void* bus);
    void publish();

    // Reader side. The returned pointer is owned by the table that was live
    // when it was taken, so a caller that spans a publish must hold a snapshot.
    const std::vector<RoutedSend>* sends_for(void* voice) const;
    // The whole live table, kept alive for as long as the caller holds it.
    std::shared_ptr<const Table> snapshot() const;

private:
    mutable std::mutex mx_;
    Table pending_;
    std::shared_ptr<const Table> live_;
};

}   // namespace spectra::host
