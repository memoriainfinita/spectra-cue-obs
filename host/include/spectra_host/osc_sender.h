// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include <spectra/show.h>   // OscDestination

namespace spectra::host {

// The only network-touching seam for OSC output. Owns the live destination map
// (synced from the show) and sends datagrams. Real impl uses a UDP socket; the
// fake records calls. All calls happen on the engine thread (single-threaded).
class OscSender {
public:
    virtual ~OscSender() = default;
    virtual void set_destinations(const std::vector<spectra::OscDestination>& dests) = 0;
    // Resolve dest_id -> endpoint and send. Empty if it went out, else why not.
    virtual std::string send(const std::string& dest_id, const std::vector<std::byte>& datagram) = 0;
};

}  // namespace spectra::host
