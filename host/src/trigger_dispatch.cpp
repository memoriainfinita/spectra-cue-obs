// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/trigger_dispatch.h>

#include <chrono>
#include <string>

#include <spectra/engine.h>
#include <spectra_host/bridge_commands.h>
#include <spectra_host/bridge_routes.h>   // command_needs_loopback

namespace spectra::host {

bool source_matches(const spectra::TriggerSource& b, const spectra::TriggerSource& in) {
    if (b.kind != in.kind) return false;
    if (b.kind == "osc") return b.address == in.address;
    return b.channel == in.channel && b.number == in.number;
}

nlohmann::json action_to_command(const spectra::TriggerAction& a) {
    const auto& p = a.params;
    if (a.kind == "transport")
        return {{"cmd", p.value("op", std::string("go"))}};
    if (a.kind == "cue") {
        std::string mode = p.value("mode", std::string("go"));
        return {{"cmd", mode == "select" ? "select" : "play_cue"},
                {"cue_id", p.value("cue_id", std::string())}};
    }
    if (a.kind == "action_button")
        return {{"cmd", "press_button"}, {"page", p.value("page", 0)},
                {"row", p.value("row", 0)}, {"col", p.value("col", 0)}};
    if (a.kind == "command") {
        nlohmann::json body = p.value("args", nlohmann::json::object());
        if (!body.is_object()) body = nlohmann::json::object();
        body["cmd"] = p.value("command", std::string());
        return body;
    }
    return nlohmann::json::object();
}

static std::string cc_key(const spectra::TriggerSource& s) {
    return std::to_string(s.channel) + ":" + std::to_string(s.number);
}

void dispatch_trigger(BridgeContext& ctx, const InboundMessage& msg) {
    // Learn: capture, do not dispatch.
    if (ctx.session && ctx.session->learn_active(std::chrono::steady_clock::now())) {
        ctx.session->last_captured = msg;
        return;
    }
    // CC rising-edge: fire only when crossing up through 64.
    if (msg.source.kind == "midi_cc" && ctx.session) {
        std::string k = cc_key(msg.source);
        int prev = 0;
        auto it = ctx.session->cc_last.find(k);
        if (it != ctx.session->cc_last.end()) prev = it->second;
        ctx.session->cc_last[k] = msg.value;
        if (!(prev < 64 && msg.value >= 64)) return;
    }
    auto run = [&](const spectra::TriggerSource& src, const spectra::TriggerAction& action) {
        if (!source_matches(src, msg.source)) return;
        nlohmann::json body = action_to_command(action);
        const std::string cmd = body.value("cmd", std::string());
        if (cmd.empty()) return;
        if (!msg.from_loopback && command_needs_loopback(cmd)) return;  // network gate
        apply_command(ctx, body);
    };

    for (const auto& b : ctx.engine.show().triggers) {
        if (!b.enabled) continue;
        run(b.source, b.action);
    }
    // What plugins declared, on the same terms as the show's own: same matching,
    // same network gate, same learn-mode silence above. Sharing a source with a
    // show binding is allowed and both fire -- that is already true between two
    // show bindings.
    if (ctx.declarations)
        for (const auto& d : ctx.declarations->triggers()) run(d.source, d.action);
}

}  // namespace spectra::host
