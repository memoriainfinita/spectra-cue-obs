// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/process_capability.h>

#include <algorithm>

namespace spectra::host {
namespace {

const char* kind_name(ProcessEvent::Kind k) {
    switch (k) {
        case ProcessEvent::Kind::started: return "started";
        case ProcessEvent::Kind::stdout_data: return "stdout";
        case ProcessEvent::Kind::stderr_data: return "stderr";
        case ProcessEvent::Kind::exited: return "exited";
    }
    return "exited";
}

}  // namespace

CapabilityResult ProcessCapability::call(const CapabilityCall& c) {
    if (c.method == "spawn") return do_spawn(c);
    if (c.method == "write") return do_write(c);
    if (c.method == "kill") return do_kill(c);
    return CapabilityResult::bad(kErrUnknownMethod);
}

CapabilityResult ProcessCapability::do_spawn(const CapabilityCall& c) {
    if (c.ref.empty()) return CapabilityResult::bad(kErrBadArgs);
    if (!c.args.contains("program") || !c.args["program"].is_string() ||
        c.args["program"].get<std::string>().empty())
        return CapabilityResult::bad(kErrBadArgs);

    std::vector<std::string> args;
    if (c.args.contains("args")) {
        if (!c.args["args"].is_array()) return CapabilityResult::bad(kErrBadArgs);
        for (const auto& v : c.args["args"]) {
            if (!v.is_string()) return CapabilityResult::bad(kErrBadArgs);
            args.push_back(v.get<std::string>());
        }
    }
    std::string cwd;
    if (c.args.contains("cwd")) {
        if (!c.args["cwd"].is_string()) return CapabilityResult::bad(kErrBadArgs);
        cwd = c.args["cwd"].get<std::string>();
    }

    auto child = std::make_unique<Child>();
    child->client = c.client;
    child->plugin = c.plugin;
    child->ref = c.ref;
    child->proc = factory_->create();
    if (!child->proc) return CapabilityResult::bad(kErrDenied);

    const std::string client = c.client;
    const std::string plugin = c.plugin;
    const std::string ref = c.ref;
    child->proc->on_event([this, client, plugin, ref](const ProcessEvent& e) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const bool alive = std::any_of(children_.begin(), children_.end(),
                                           [&](const std::unique_ptr<Child>& x) {
                                               return x->client == client &&
                                                      x->plugin == plugin && x->ref == ref;
                                           });
            if (!alive) return;
        }
        if (!sink_) return;
        nlohmann::json payload{{"event", kind_name(e.kind)}};
        if (e.kind == ProcessEvent::Kind::started) payload["pid"] = e.pid;
        if (e.kind == ProcessEvent::Kind::exited) payload["code"] = e.code;
        if (e.kind == ProcessEvent::Kind::stdout_data ||
            e.kind == ProcessEvent::Kind::stderr_data)
            payload["data"] = bytes_to_json(e.data.data(), e.data.size());
        if (!e.error.empty()) payload["error"] = e.error;
        sink_(client, nlohmann::json{{"type", "plugin_event"},
                                     {"plugin", plugin},
                                     {"capability", "process"},
                                     {"ref", ref},
                                     {"payload", std::move(payload)}});
    });

    ChildProcess* proc = child->proc.get();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        children_.push_back(std::move(child));
    }
    // After registration, same reason as tcp: a program that does not exist
    // fails immediately and the event must land in a table that knows the ref.
    proc->start(c.args["program"].get<std::string>(), args, cwd);
    return CapabilityResult::good();
}

CapabilityResult ProcessCapability::do_write(const CapabilityCall& c) {
    const std::string ref = c.args.contains("ref") && c.args["ref"].is_string()
                                ? c.args["ref"].get<std::string>()
                                : c.ref;
    if (ref.empty()) return CapabilityResult::bad(kErrBadArgs);
    std::vector<unsigned char> data;
    if (!c.args.contains("data") || !bytes_from_json(c.args["data"], data))
        return CapabilityResult::bad(kErrBadArgs);

    std::lock_guard<std::mutex> lock(mutex_);
    auto it = std::find_if(children_.begin(), children_.end(),
                           [&](const std::unique_ptr<Child>& x) {
                               return x->client == c.client && x->plugin == c.plugin &&
                                      x->ref == ref;
                           });
    if (it == children_.end()) return CapabilityResult::bad(kErrNotFound);
    std::string error;
    if (!(*it)->proc->write(data, error)) return CapabilityResult::bad(kErrClosed);
    return CapabilityResult::good();
}

CapabilityResult ProcessCapability::do_kill(const CapabilityCall& c) {
    const std::string ref = c.args.contains("ref") && c.args["ref"].is_string()
                                ? c.args["ref"].get<std::string>()
                                : c.ref;
    if (ref.empty()) return CapabilityResult::bad(kErrBadArgs);
    // Taken out first, then killed with no lock held: see take().
    auto taken = take([&](const Child& x) {
        return x.client == c.client && x.plugin == c.plugin && x.ref == ref;
    });
    if (taken.empty()) return CapabilityResult::bad(kErrNotFound);
    return CapabilityResult::good();
}

// Taken out of the table under the lock, then killed and destroyed outside it.
// Killing a child makes the OS and Qt call back into this object, and the
// handler takes the same mutex -- doing that while still holding it is a
// deadlock waiting for a platform where the signal is synchronous.
std::vector<std::unique_ptr<ProcessCapability::Child>> ProcessCapability::take(
    const std::function<bool(const Child&)>& match) {
    std::vector<std::unique_ptr<Child>> taken;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto it = children_.begin(); it != children_.end();) {
            if (match(**it)) {
                taken.push_back(std::move(*it));
                it = children_.erase(it);
            } else {
                ++it;
            }
        }
    }
    for (auto& child : taken) child->proc->kill();
    return taken;
}

void ProcessCapability::release(const std::string& client, const std::string& plugin) {
    take([&](const Child& x) {
        return (client.empty() || x.client == client) && (plugin.empty() || x.plugin == plugin);
    });
}

void ProcessCapability::close_ref(const std::string& client, const std::string& plugin,
                                  const std::string& ref) {
    take([&](const Child& x) {
        return x.client == client && x.plugin == plugin && x.ref == ref;
    });
}

}  // namespace spectra::host
