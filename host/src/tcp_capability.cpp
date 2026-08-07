// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/tcp_capability.h>

#include <algorithm>

namespace spectra::host {
namespace {

const char* kind_name(TcpEvent::Kind k) {
    switch (k) {
        case TcpEvent::Kind::connected: return "connected";
        case TcpEvent::Kind::data: return "data";
        case TcpEvent::Kind::closed: return "closed";
    }
    return "closed";
}

}  // namespace

CapabilityResult TcpCapability::call(const CapabilityCall& c) {
    if (c.method == "connect") return do_connect(c);
    if (c.method == "write") return do_write(c);
    return CapabilityResult::bad(kErrUnknownMethod);
}

CapabilityResult TcpCapability::do_connect(const CapabilityCall& c) {
    if (c.ref.empty()) return CapabilityResult::bad(kErrBadArgs);
    if (!c.args.contains("host") || !c.args["host"].is_string() ||
        c.args["host"].get<std::string>().empty())
        return CapabilityResult::bad(kErrBadArgs);
    if (!c.args.contains("port") || !c.args["port"].is_number_integer())
        return CapabilityResult::bad(kErrBadArgs);
    const long long port = c.args["port"].get<long long>();
    if (port < 1 || port > 65535) return CapabilityResult::bad(kErrBadArgs);

    auto conn = std::make_unique<Conn>();
    conn->client = c.client;
    conn->plugin = c.plugin;
    conn->ref = c.ref;
    conn->sock = factory_->create();
    if (!conn->sock) return CapabilityResult::bad(kErrDenied);

    // Captured by value: the handler must stay valid even if the Conn is
    // destroyed between the socket firing and this running, and the alive check
    // below is what stops a departed panel being written to.
    const std::string client = c.client;
    const std::string plugin = c.plugin;
    const std::string ref = c.ref;
    conn->sock->on_event([this, client, plugin, ref](const TcpEvent& e) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const bool alive = std::any_of(conns_.begin(), conns_.end(),
                                           [&](const std::unique_ptr<Conn>& x) {
                                               return x->client == client &&
                                                      x->plugin == plugin && x->ref == ref;
                                           });
            if (!alive) return;
        }
        if (!sink_) return;
        nlohmann::json payload{{"event", kind_name(e.kind)}};
        if (e.kind == TcpEvent::Kind::data)
            payload["data"] = bytes_to_json(e.data.data(), e.data.size());
        if (e.kind == TcpEvent::Kind::closed) payload["error"] = e.error;
        sink_(client, nlohmann::json{{"type", "plugin_event"},
                                     {"plugin", plugin},
                                     {"capability", "tcp"},
                                     {"ref", ref},
                                     {"payload", std::move(payload)}});
    });

    TcpConnection* sock = conn->sock.get();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        conns_.push_back(std::move(conn));
    }
    // After registration: a connection that fails instantly would otherwise fire
    // into a table that does not know it yet and be dropped as "not alive".
    sock->connect_to(c.args["host"].get<std::string>(), static_cast<int>(port));
    return CapabilityResult::good();
}

CapabilityResult TcpCapability::do_write(const CapabilityCall& c) {
    const std::string ref = c.args.contains("ref") && c.args["ref"].is_string()
                                ? c.args["ref"].get<std::string>()
                                : c.ref;
    if (ref.empty()) return CapabilityResult::bad(kErrBadArgs);
    std::vector<unsigned char> data;
    if (!c.args.contains("data") || !bytes_from_json(c.args["data"], data))
        return CapabilityResult::bad(kErrBadArgs);

    std::lock_guard<std::mutex> lock(mutex_);
    auto it = std::find_if(conns_.begin(), conns_.end(), [&](const std::unique_ptr<Conn>& x) {
        return x->client == c.client && x->plugin == c.plugin && x->ref == ref;
    });
    if (it == conns_.end()) return CapabilityResult::bad(kErrNotFound);
    std::string error;
    if (!(*it)->sock->write(data, error)) return CapabilityResult::bad(kErrClosed);
    return CapabilityResult::good();
}

void TcpCapability::release(const std::string& client, const std::string& plugin) {
    std::lock_guard<std::mutex> lock(mutex_);
    conns_.erase(std::remove_if(conns_.begin(), conns_.end(),
                                [&](const std::unique_ptr<Conn>& x) {
                                    return (client.empty() || x->client == client) &&
                                           (plugin.empty() || x->plugin == plugin);
                                }),
                 conns_.end());
}

void TcpCapability::close_ref(const std::string& client, const std::string& plugin,
                              const std::string& ref) {
    std::lock_guard<std::mutex> lock(mutex_);
    conns_.erase(std::remove_if(conns_.begin(), conns_.end(),
                                [&](const std::unique_ptr<Conn>& x) {
                                    return x->client == client && x->plugin == plugin &&
                                           x->ref == ref;
                                }),
                 conns_.end());
}

}  // namespace spectra::host
