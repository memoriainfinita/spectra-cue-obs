// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/udp_capability.h>

#include <algorithm>

namespace spectra::host {
namespace {

bool port_from_json(const nlohmann::json& args, const char* key, int& out) {
    if (!args.contains(key) || !args[key].is_number_integer()) return false;
    const long long p = args[key].get<long long>();
    if (p < 1 || p > 65535) return false;
    out = static_cast<int>(p);
    return true;
}

std::string opt_string(const nlohmann::json& args, const char* key) {
    if (!args.contains(key) || !args[key].is_string()) return {};
    return args[key].get<std::string>();
}

}  // namespace

CapabilityResult UdpCapability::call(const CapabilityCall& c) {
    if (c.method == "send") return do_send(c);
    if (c.method == "listen") return do_listen(c);
    if (c.method == "join") return do_group(c, true);
    if (c.method == "leave") return do_group(c, false);
    return CapabilityResult::bad(kErrUnknownMethod);
}

CapabilityResult UdpCapability::do_send(const CapabilityCall& c) {
    const std::string host = opt_string(c.args, "host");
    if (host.empty()) return CapabilityResult::bad(kErrBadArgs);
    int port = 0;
    if (!port_from_json(c.args, "port", port)) return CapabilityResult::bad(kErrBadArgs);
    std::vector<unsigned char> data;
    if (!c.args.contains("data") || !bytes_from_json(c.args["data"], data))
        return CapabilityResult::bad(kErrBadArgs);
    bool broadcast = false;
    if (c.args.contains("broadcast")) {
        if (!c.args["broadcast"].is_boolean()) return CapabilityResult::bad(kErrBadArgs);
        broadcast = c.args["broadcast"].get<bool>();
    }
    const std::string iface = opt_string(c.args, "iface");

    std::lock_guard<std::mutex> lock(mutex_);
    std::string error;
    UdpSocket* sock = sender_for(iface, broadcast, error);
    if (!sock) return CapabilityResult::bad(kErrDenied);
    if (!sock->send(host, port, data, error)) return CapabilityResult::bad(kErrDenied);
    return CapabilityResult::good();
}

// Always bound, on an ephemeral port when no interface was named. Binding to a
// specific local address is what picks the route on a machine with a separate
// lighting NIC; binding to nothing at all still creates the descriptor, which
// set_broadcast needs to exist before it can set an option on it.
//
// Send sockets are not owned by (client, plugin): nothing addresses them, they
// are not handed out as refs, and there is at most one per interface. release()
// deliberately leaves them alone.
UdpSocket* UdpCapability::sender_for(const std::string& iface, bool broadcast,
                                     std::string& error) {
    auto it = std::find_if(senders_.begin(), senders_.end(),
                           [&](const Sender& s) { return s.iface == iface; });
    if (it == senders_.end()) {
        Sender s;
        s.iface = iface;
        s.sock = factory_->create();
        if (!s.sock) return nullptr;
        if (!s.sock->bind(0, iface, error)) return nullptr;
        senders_.push_back(std::move(s));
        it = std::prev(senders_.end());
    }
    if (it->broadcast != broadcast) {
        it->sock->set_broadcast(broadcast);
        it->broadcast = broadcast;
    }
    return it->sock.get();
}

CapabilityResult UdpCapability::do_listen(const CapabilityCall& c) {
    if (c.ref.empty()) return CapabilityResult::bad(kErrBadArgs);
    int port = 0;
    if (!port_from_json(c.args, "port", port)) return CapabilityResult::bad(kErrBadArgs);
    const std::string iface = opt_string(c.args, "iface");
    const std::string group = opt_string(c.args, "group");

    std::lock_guard<std::mutex> lock(mutex_);
    // Checked here as well as by the OS: two panels running the same plugin ask
    // for the same port, and "busy" naming the conflict beats a bind error that
    // depends on the platform's reuse rules.
    //
    // Multicast is the exception, and it is the case that put multicast in this
    // capability at all: several receivers on one port is how sACN is normally
    // consumed, and the socket is bound with address sharing for exactly that.
    // So exclusivity applies to a unicast bind only -- without this carve-out
    // the rule would refuse the use case it was added to serve.
    if (group.empty()) {
        const bool taken = std::any_of(listeners_.begin(), listeners_.end(),
                                       [&](const std::unique_ptr<Listener>& l) {
                                           return l->port == port && l->iface == iface &&
                                                  l->group.empty();
                                       });
        if (taken) return CapabilityResult::bad(kErrBusy);
    }

    auto listener = std::make_unique<Listener>();
    listener->client = c.client;
    listener->plugin = c.plugin;
    listener->ref = c.ref;
    listener->port = port;
    listener->iface = iface;
    listener->group = group;
    listener->sock = factory_->create();
    if (!listener->sock) return CapabilityResult::bad(kErrDenied);

    std::string error;
    if (!listener->sock->bind(port, iface, error)) return CapabilityResult::bad(kErrBusy);
    if (!group.empty() && !listener->sock->join(group, iface, error))
        return CapabilityResult::bad(kErrDenied);

    const std::string client = c.client;
    const std::string plugin = c.plugin;
    const std::string ref = c.ref;
    EventSink sink = sink_;
    listener->sock->on_datagram([sink, client, plugin, ref](
                                    const UdpEndpoint& from,
                                    const std::vector<unsigned char>& data) {
        if (!sink) return;
        nlohmann::json bytes = bytes_to_json(data.data(), data.size());
        sink(client, nlohmann::json{{"type", "plugin_event"},
                                    {"plugin", plugin},
                                    {"capability", "udp"},
                                    {"ref", ref},
                                    {"payload", {{"host", from.host},
                                                 {"port", from.port},
                                                 {"data", std::move(bytes)}}}});
    });
    listeners_.push_back(std::move(listener));
    return CapabilityResult::good(nlohmann::json{{"port", port}});
}

CapabilityResult UdpCapability::do_group(const CapabilityCall& c, bool join) {
    const std::string ref = c.args.contains("ref") && c.args["ref"].is_string()
                                ? c.args["ref"].get<std::string>()
                                : c.ref;
    const std::string group = opt_string(c.args, "group");
    if (ref.empty() || group.empty()) return CapabilityResult::bad(kErrBadArgs);
    const std::string iface = opt_string(c.args, "iface");

    std::lock_guard<std::mutex> lock(mutex_);
    auto it = std::find_if(listeners_.begin(), listeners_.end(),
                           [&](const std::unique_ptr<Listener>& l) {
                               return l->client == c.client && l->plugin == c.plugin &&
                                      l->ref == ref;
                           });
    if (it == listeners_.end()) return CapabilityResult::bad(kErrNotFound);
    std::string error;
    const bool ok = join ? (*it)->sock->join(group, iface.empty() ? (*it)->iface : iface, error)
                         : (*it)->sock->leave(group, error);
    if (!ok) return CapabilityResult::bad(kErrDenied);
    return CapabilityResult::good();
}

void UdpCapability::release(const std::string& client, const std::string& plugin) {
    std::lock_guard<std::mutex> lock(mutex_);
    listeners_.erase(std::remove_if(listeners_.begin(), listeners_.end(),
                                    [&](const std::unique_ptr<Listener>& l) {
                                        return (client.empty() || l->client == client) &&
                                               (plugin.empty() || l->plugin == plugin);
                                    }),
                     listeners_.end());
}

void UdpCapability::close_ref(const std::string& client, const std::string& plugin,
                              const std::string& ref) {
    std::lock_guard<std::mutex> lock(mutex_);
    listeners_.erase(std::remove_if(listeners_.begin(), listeners_.end(),
                                    [&](const std::unique_ptr<Listener>& l) {
                                        return l->client == client && l->plugin == plugin &&
                                               l->ref == ref;
                                    }),
                     listeners_.end());
}

}  // namespace spectra::host
