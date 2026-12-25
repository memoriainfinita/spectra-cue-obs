// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/serial_capability.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <initializer_list>

namespace spectra::host {

// Normalises as it validates: COM3 and com3 are one device to Windows, so
// leaving the case alone would put two rows in the table for one port and the
// exclusivity check would wave the second one through.
//
// The \\.\ namespace the real implementation prefixes also names physical
// drives and pipes, and "serial" is not a licence to reach them by accident.
bool valid_com_path(const std::string& in, std::string& out) {
    if (in.size() < 4) return false;
    std::string p = in;
    for (auto& ch : p) ch = static_cast<char>(::toupper(static_cast<unsigned char>(ch)));
    if (p.compare(0, 3, "COM") != 0) return false;
    if (!std::all_of(p.begin() + 3, p.end(),
                     [](unsigned char ch) { return ch >= '0' && ch <= '9'; }))
        return false;
    out = p;
    return true;
}

// Only the callout devices list() offers, and nothing that could walk out of
// /dev from there. Case is kept: here it does tell two devices apart.
bool valid_cu_path(const std::string& in, std::string& out) {
    const std::string prefix = "/dev/cu.";
    if (in.size() <= prefix.size() || in.size() > 255 || in.compare(0, prefix.size(), prefix) != 0)
        return false;
    if (!std::all_of(in.begin() + static_cast<std::ptrdiff_t>(prefix.size()), in.end(),
                     [](unsigned char ch) { return ch > 0x20 && ch != 0x7F && ch != '/'; }))
        return false;
    out = in;
    return true;
}

namespace {

bool valid_path(const std::string& in, std::string& out) {
#ifdef _WIN32
    return valid_com_path(in, out);
#else
    return valid_cu_path(in, out);
#endif
}

bool read_int(const nlohmann::json& args, const char* key, int& out) {
    if (!args.contains(key)) return true;
    if (!args[key].is_number_integer()) return false;
    out = args[key].get<int>();
    return true;
}

bool read_enum(const nlohmann::json& args, const char* key,
               std::initializer_list<const char*> allowed, std::string& out) {
    if (!args.contains(key)) return true;
    if (!args[key].is_string()) return false;
    const std::string v = args[key].get<std::string>();
    if (std::none_of(allowed.begin(), allowed.end(),
                     [&](const char* a) { return v == a; }))
        return false;
    out = v;
    return true;
}

// One write is one bounded act. 64 KB at 9600 baud is already about a minute on
// the wire, which is why the write timeout below it is a normal ending and not a
// rarity. It coexists with the 1 MB request ceiling the panel enforces: a byte
// costs about four characters as a JSON integer, so this is ~250 KB on the wire.
constexpr std::size_t kMaxWrite = 65536;

const char* kind_name(SerialEvent::Kind k) {
    switch (k) {
        case SerialEvent::Kind::open: return "open";
        case SerialEvent::Kind::data: return "data";
        case SerialEvent::Kind::closed: return "closed";
    }
    return "closed";
}

}  // namespace

CapabilityResult SerialCapability::call(const CapabilityCall& c) {
    if (c.method == "list") return do_list(c);
    if (c.method == "open") return do_open(c);
    if (c.method == "write") return do_write(c);
    // "close" never reaches here: CapabilityRegistry::dispatch turns it into
    // close_ref before any capability code runs.
    return CapabilityResult::bad(kErrUnknownMethod);
}

CapabilityResult SerialCapability::do_list(const CapabilityCall&) {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& p : factory_->list())
        arr.push_back({{"path", p.path}, {"name", p.name.empty() ? p.path : p.name}});
    return CapabilityResult::good(nlohmann::json{{"ports", std::move(arr)}});
}

CapabilityResult SerialCapability::do_open(const CapabilityCall& c) {
    if (c.ref.empty()) return CapabilityResult::bad(kErrBadArgs);
    if (!c.args.contains("path") || !c.args["path"].is_string())
        return CapabilityResult::bad(kErrBadArgs);
    std::string path;
    if (!valid_path(c.args["path"].get<std::string>(), path))
        return CapabilityResult::bad(kErrBadArgs);

    SerialConfig cfg;
    if (!read_int(c.args, "baud", cfg.baud) || cfg.baud <= 0)
        return CapabilityResult::bad(kErrBadArgs);
    if (!read_int(c.args, "data_bits", cfg.data_bits) || cfg.data_bits < 5 ||
        cfg.data_bits > 8)
        return CapabilityResult::bad(kErrBadArgs);
    if (!read_int(c.args, "stop_bits", cfg.stop_bits) ||
        (cfg.stop_bits != 1 && cfg.stop_bits != 2))
        return CapabilityResult::bad(kErrBadArgs);
    if (!read_enum(c.args, "parity", {"none", "even", "odd"}, cfg.parity))
        return CapabilityResult::bad(kErrBadArgs);
    if (!read_enum(c.args, "flow", {"none", "hardware", "software"}, cfg.flow))
        return CapabilityResult::bad(kErrBadArgs);

    auto port = std::make_unique<Port>();
    port->client = c.client;
    port->plugin = c.plugin;
    port->ref = c.ref;
    port->path = path;
    port->port = factory_->create();
    if (!port->port) return CapabilityResult::bad(kErrDenied);

    // Captured by value: the handler must stay valid even if the Port is
    // destroyed between the device firing and this running, and the lookup below
    // is what stops a departed panel being written to.
    const std::string client = c.client;
    const std::string plugin = c.plugin;
    const std::string ref = c.ref;
    port->port->on_event([this, client, plugin, ref](const SerialEvent& e) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            auto it = std::find_if(ports_.begin(), ports_.end(),
                                   [&](const std::unique_ptr<Port>& x) {
                                       return x->client == client && x->plugin == plugin &&
                                              x->ref == ref;
                                   });
            if (it == ports_.end()) return;   // owner departed; nothing to tell
            if (e.kind == SerialEvent::Kind::open) (*it)->state = Port::State::open;
            if (e.kind == SerialEvent::Kind::closed) (*it)->state = Port::State::closed;
        }
        if (!sink_) return;
        nlohmann::json payload{{"event", kind_name(e.kind)}};
        if (e.kind == SerialEvent::Kind::data)
            payload["data"] = bytes_to_json(e.data.data(), e.data.size());
        if (e.kind == SerialEvent::Kind::closed) payload["error"] = e.error;
        sink_(client, nlohmann::json{{"type", "plugin_event"},
                                     {"plugin", plugin},
                                     {"capability", "serial"},
                                     {"ref", ref},
                                     {"payload", std::move(payload)}});
    });

    SerialPort* raw = port->port.get();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // Exclusivity is per machine, not per owner: two panels, or two
        // plugins, asking for one device is the normal case. A row that has
        // been told closed no longer holds the device, so it no longer holds
        // the path -- its ref stays until its owner closes it.
        const bool taken = std::any_of(ports_.begin(), ports_.end(),
                                       [&](const std::unique_ptr<Port>& x) {
                                           return x->path == path &&
                                                  x->state != Port::State::closed;
                                       });
        if (taken) return CapabilityResult::bad(kErrBusy);
        const bool dup = std::any_of(ports_.begin(), ports_.end(),
                                     [&](const std::unique_ptr<Port>& x) {
                                         return x->client == c.client &&
                                                x->plugin == c.plugin && x->ref == c.ref;
                                     });
        if (dup) return CapabilityResult::bad(kErrBadArgs);
        ports_.push_back(std::move(port));
    }
    // After registration, for the same reason TcpCapability::do_connect does it:
    // a port that fails instantly would otherwise fire into a table that does not
    // know it yet.
    raw->open(path, cfg);
    return CapabilityResult::good();
}

CapabilityResult SerialCapability::do_write(const CapabilityCall& c) {
    const std::string ref = c.args.contains("ref") && c.args["ref"].is_string()
                                ? c.args["ref"].get<std::string>()
                                : c.ref;
    if (ref.empty()) return CapabilityResult::bad(kErrBadArgs);
    std::vector<unsigned char> data;
    if (!c.args.contains("data") || !bytes_from_json(c.args["data"], data))
        return CapabilityResult::bad(kErrBadArgs);
    if (data.size() > kMaxWrite) return CapabilityResult::bad(kErrTooLarge);

    std::lock_guard<std::mutex> lock(mutex_);
    auto it = std::find_if(ports_.begin(), ports_.end(), [&](const std::unique_ptr<Port>& x) {
        return x->client == c.client && x->plugin == c.plugin && x->ref == ref;
    });
    if (it == ports_.end()) return CapabilityResult::bad(kErrNotFound);
    // The ref is here and the port is not usable: either the open event has not
    // arrived yet, or the device went away and the plugin has not closed it.
    if ((*it)->state != Port::State::open) return CapabilityResult::bad(kErrClosed);

    // Handed over under the lock: releasing it first would let a close between
    // the two destroy the port this is about to write to. The port only queues
    // here -- the wait happens on its own thread.
    const std::string client = c.client;
    const std::string plugin = c.plugin;
    const auto count = static_cast<long long>(data.size());
    (*it)->port->write_async(
        std::move(data), [this, client, plugin, ref, count](bool ok, const std::string& error) {
            deliver(client, plugin, ref,
                    ok ? nlohmann::json{{"written", count}}
                       : nlohmann::json{{"error", error == "timeout" ? kErrTimeout : kErrClosed}});
        });
    return CapabilityResult::good();
}

void SerialCapability::deliver(const std::string& client, const std::string& plugin,
                               const std::string& ref, nlohmann::json payload) {
    if (!sink_) return;
    sink_(client, nlohmann::json{{"type", "plugin_event"},
                                 {"plugin", plugin},
                                 {"capability", "serial"},
                                 {"ref", ref},
                                 {"payload", std::move(payload)}});
}

void SerialCapability::release(const std::string& client, const std::string& plugin) {
    std::lock_guard<std::mutex> lock(mutex_);
    ports_.erase(std::remove_if(ports_.begin(), ports_.end(),
                                [&](const std::unique_ptr<Port>& x) {
                                    return (client.empty() || x->client == client) &&
                                           (plugin.empty() || x->plugin == plugin);
                                }),
                 ports_.end());
}

void SerialCapability::close_ref(const std::string& client, const std::string& plugin,
                                 const std::string& ref) {
    std::lock_guard<std::mutex> lock(mutex_);
    ports_.erase(std::remove_if(ports_.begin(), ports_.end(),
                                [&](const std::unique_ptr<Port>& x) {
                                    return x->client == client && x->plugin == plugin &&
                                           x->ref == ref;
                                }),
                 ports_.end());
}

}  // namespace spectra::host
