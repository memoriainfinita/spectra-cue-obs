// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <spectra_host/capability_registry.h>
#include <spectra_host/udp_socket.h>

namespace spectra::host {

// Raw UDP for plugins: the primitive under Art-Net, sACN and every one-way show
// protocol, so a new protocol is a plugin rather than a cue type in the core.
//
// Reachable from the LAN by the bridge's allow-list, deliberately: it is remote
// control, and the consequence is written down -- anyone on the network holding
// the token can make this machine emit arbitrary datagrams anywhere.
class UdpCapability : public Capability {
public:
    using EventSink =
        std::function<void(const std::string& client, const nlohmann::json& payload)>;

    UdpCapability(UdpSocketFactory* factory, EventSink sink)
        : factory_(factory), sink_(std::move(sink)) {}
    CapabilityResult call(const CapabilityCall& c) override;
    void release(const std::string& client, const std::string& plugin) override;
    void close_ref(const std::string& client, const std::string& plugin,
                   const std::string& ref) override;

private:
    struct Listener {
        std::string client;
        std::string plugin;
        std::string ref;
        int port{0};
        std::string iface;
        std::string group;   // non-empty means a shared multicast bind
        std::unique_ptr<UdpSocket> sock;
    };
    // Sending needs a socket too, but not a named one. Kept per interface so a
    // plugin blasting the default route does not reopen a socket per datagram.
    struct Sender {
        std::string iface;
        bool broadcast{false};
        std::unique_ptr<UdpSocket> sock;
    };

    CapabilityResult do_send(const CapabilityCall& c);
    CapabilityResult do_listen(const CapabilityCall& c);
    CapabilityResult do_group(const CapabilityCall& c, bool join);
    UdpSocket* sender_for(const std::string& iface, bool broadcast, std::string& error);

    UdpSocketFactory* factory_;
    EventSink sink_;
    std::vector<std::unique_ptr<Listener>> listeners_;
    std::vector<Sender> senders_;
    std::mutex mutex_;
};

}  // namespace spectra::host
