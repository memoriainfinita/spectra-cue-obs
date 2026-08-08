// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/declare_capability.h>

#include <spectra_host/midi_message.h>
#include <spectra_host/trigger_dispatch.h>   // action_to_command

namespace spectra::host {

namespace {

std::string string_arg(const nlohmann::json& j, const char* key) {
    return j.contains(key) && j[key].is_string() ? j[key].get<std::string>() : std::string();
}

nlohmann::json object_arg(const nlohmann::json& j, const char* key) {
    return j.contains(key) && j[key].is_object() ? j[key] : nlohmann::json::object();
}

int int_arg(const nlohmann::json& j, const char* key, int fallback) {
    return j.contains(key) && j[key].is_number_integer() ? j[key].get<int>() : fallback;
}

}  // namespace

bool DeclareCapability::reserve(const std::string& plugin, const std::string& id) {
    std::set<std::string>& ids = ids_[plugin];
    if (ids.count(id)) return true;   // replacing costs nothing
    if (ids.size() >= kMaxDeclarationsPerPlugin) return false;
    ids.insert(id);
    return true;
}

CapabilityResult DeclareCapability::declare_trigger(const CapabilityCall& c) {
    DeclaredTrigger t;
    t.plugin = c.plugin;
    t.id = string_arg(c.args, "id");
    if (t.id.empty()) return CapabilityResult::bad(kErrBadArgs);

    const nlohmann::json src = object_arg(c.args, "source");
    t.source.kind = string_arg(src, "kind");
    if (!trigger_source_kind_valid(t.source.kind)) return CapabilityResult::bad(kErrBadArgs);
    t.source.channel = int_arg(src, "channel", 0);
    t.source.number = int_arg(src, "number", 0);
    t.source.address = string_arg(src, "address");
    if (t.source.kind == "osc" && t.source.address.empty())
        return CapabilityResult::bad(kErrBadArgs);

    const nlohmann::json act = object_arg(c.args, "action");
    t.action.kind = string_arg(act, "kind");
    if (!trigger_action_kind_valid(t.action.kind)) return CapabilityResult::bad(kErrBadArgs);
    t.action.params = object_arg(act, "params");

    // The kind being in the catalogue is not enough: "command" with no command
    // param renders an empty cmd, which dispatch_trigger drops silently. Ask the
    // renderer, which is the only thing that knows, instead of duplicating its
    // rules here and letting the two drift.
    if (action_to_command(t.action).value("cmd", std::string()).empty())
        return CapabilityResult::bad(kErrBadArgs);

    if (!reserve(c.plugin, t.id)) return CapabilityResult::bad(kErrTooLarge);
    post_([table = table_, t = std::move(t)]() mutable { table->set_trigger(std::move(t)); });
    return CapabilityResult::good();
}

CapabilityResult DeclareCapability::declare_feedback(const CapabilityCall& c) {
    DeclaredFeedback f;
    f.plugin = c.plugin;
    f.id = string_arg(c.args, "id");
    if (f.id.empty()) return CapabilityResult::bad(kErrBadArgs);

    const nlohmann::json st = object_arg(c.args, "state");
    f.state.kind = string_arg(st, "kind");
    if (!feedback_state_kind_valid(f.state.kind)) return CapabilityResult::bad(kErrBadArgs);
    f.state.params = object_arg(st, "params");

    f.port = string_arg(c.args, "port");
    if (f.port.empty()) return CapabilityResult::bad(kErrBadArgs);

    f.type = c.args.contains("type") ? string_arg(c.args, "type") : std::string("note_on");
    f.channel = int_arg(c.args, "channel", 1);
    f.number = int_arg(c.args, "number", 0);
    f.on_value = int_arg(c.args, "on_value", 127);
    f.off_value = int_arg(c.args, "off_value", 0);

    // Same reasoning as the action above: a type the encoder does not know
    // produces no bytes, and the LED would simply never light.
    if (midi_message::encode(MidiMsg{f.type, f.channel, f.number, f.on_value}).empty())
        return CapabilityResult::bad(kErrBadArgs);

    if (!reserve(c.plugin, f.id)) return CapabilityResult::bad(kErrTooLarge);
    post_([table = table_, f = std::move(f)]() mutable { table->set_feedback(std::move(f)); });
    return CapabilityResult::good();
}

CapabilityResult DeclareCapability::undeclare(const CapabilityCall& c) {
    const std::string id = string_arg(c.args, "id");
    if (id.empty()) return CapabilityResult::bad(kErrBadArgs);

    auto it = ids_.find(c.plugin);
    if (it == ids_.end() || !it->second.erase(id)) return CapabilityResult::bad(kErrNotFound);

    post_([table = table_, plugin = c.plugin, id]() { table->remove(plugin, id); });
    return CapabilityResult::good();
}

CapabilityResult DeclareCapability::call(const CapabilityCall& c) {
    if (c.method == "trigger") return declare_trigger(c);
    if (c.method == "feedback") return declare_feedback(c);
    if (c.method == "undeclare") return undeclare(c);
    // No "close": a declaration is not a ref, and the registry's universal close
    // would be a second, quieter spelling of undeclare.
    return CapabilityResult::bad(kErrUnknownMethod);
}

void DeclareCapability::release(const std::string& client, const std::string& plugin) {
    (void)client;
    if (plugin.empty()) return;
    ids_.erase(plugin);
    post_([table = table_, plugin]() { table->remove_plugin(plugin); });
}

}  // namespace spectra::host
