// SPDX-License-Identifier: GPL-3.0
#pragma once
// Plugin-only: may include Qt directly (never in the test target).
#include <map>
#include <QHostAddress>

#include <spectra_host/osc_sender.h>

namespace spectra::host {

// Sends OSC datagrams over UDP. All calls come from the engine thread
// (set_destinations after commands, send in cue start), so no locking is needed.
// NOTE: EngineThread is a std::thread with no Qt event loop, so we do NOT hold a
// QUdpSocket member (a QObject created on the main thread and used/destroyed from
// the engine thread would break Qt's thread affinity). send() creates a local
// QUdpSocket on the stack instead: born and destroyed on the calling (engine)
// thread, and writeDatagram needs no bind or event loop. Cue triggers fire at
// human rates, so per-send socket creation is negligible.
class RealOscSender : public OscSender {
public:
    void set_destinations(const std::vector<spectra::OscDestination>& dests) override;
    std::string send(const std::string& dest_id, const std::vector<std::byte>& datagram) override;

private:
    struct Endpoint { QHostAddress addr; quint16 port{0}; bool valid{false}; };
    std::map<std::string, Endpoint> map_;
};

}  // namespace spectra::host
