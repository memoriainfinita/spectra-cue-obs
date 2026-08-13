// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <spectra_host/capability_registry.h>
#include <spectra_host/tcp_connection.h>

namespace spectra::host {

// Outbound TCP for plugins: projectors, media servers and every piece of show
// gear that speaks a line protocol over a socket. Client only -- listening for
// inbound connections would put a server on the machine that runs OBS, owned by
// a panel
// that can close at any moment, which is not a thing this system should make
// easy.
class TcpCapability : public Capability {
public:
    using EventSink =
        std::function<void(const std::string& client, const nlohmann::json& payload)>;

    TcpCapability(TcpConnectionFactory* factory, EventSink sink)
        : factory_(factory), sink_(std::move(sink)) {}
    CapabilityResult call(const CapabilityCall& c) override;
    void release(const std::string& client, const std::string& plugin) override;
    void close_ref(const std::string& client, const std::string& plugin,
                   const std::string& ref) override;

private:
    struct Conn {
        std::string client;
        std::string plugin;
        std::string ref;
        std::unique_ptr<TcpConnection> sock;
    };

    CapabilityResult do_connect(const CapabilityCall& c);
    CapabilityResult do_write(const CapabilityCall& c);

    TcpConnectionFactory* factory_;
    EventSink sink_;
    std::vector<std::unique_ptr<Conn>> conns_;
    std::mutex mutex_;
};

}  // namespace spectra::host
