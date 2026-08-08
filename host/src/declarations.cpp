// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/declarations.h>

#include <algorithm>

namespace spectra::host {

namespace {

template <typename Vec>
void erase_id(Vec& v, const std::string& plugin, const std::string& id) {
    v.erase(std::remove_if(v.begin(), v.end(),
                           [&](const auto& e) { return e.plugin == plugin && e.id == id; }),
            v.end());
}

template <typename Vec>
std::size_t count_plugin(const Vec& v, const std::string& plugin) {
    return static_cast<std::size_t>(
        std::count_if(v.begin(), v.end(), [&](const auto& e) { return e.plugin == plugin; }));
}

}  // namespace

bool trigger_source_kind_valid(const std::string& kind) {
    return kind == "midi_note" || kind == "midi_cc" || kind == "midi_pc" || kind == "osc";
}

bool trigger_action_kind_valid(const std::string& kind) {
    return kind == "transport" || kind == "cue" || kind == "action_button" || kind == "command";
}

bool feedback_state_kind_valid(const std::string& kind) {
    return kind == "cue" || kind == "transport" || kind == "action_button";
}

std::string declaration_key(const std::string& plugin, const std::string& id) {
    return plugin + ":" + id;
}

std::size_t DeclarationTable::count_for(const std::string& plugin) const {
    return count_plugin(triggers_, plugin) + count_plugin(feedback_, plugin);
}

bool DeclarationTable::set_trigger(DeclaredTrigger t) {
    const bool replacing = remove(t.plugin, t.id);
    if (!replacing && count_for(t.plugin) >= kMaxDeclarationsPerPlugin) return false;
    triggers_.push_back(std::move(t));
    return true;
}

bool DeclarationTable::set_feedback(DeclaredFeedback f) {
    const bool replacing = remove(f.plugin, f.id);
    if (!replacing && count_for(f.plugin) >= kMaxDeclarationsPerPlugin) return false;
    feedback_.push_back(std::move(f));
    return true;
}

bool DeclarationTable::remove(const std::string& plugin, const std::string& id) {
    const std::size_t before = triggers_.size() + feedback_.size();
    erase_id(triggers_, plugin, id);
    erase_id(feedback_, plugin, id);
    return triggers_.size() + feedback_.size() != before;
}

void DeclarationTable::remove_plugin(const std::string& plugin) {
    triggers_.erase(std::remove_if(triggers_.begin(), triggers_.end(),
                                   [&](const DeclaredTrigger& t) { return t.plugin == plugin; }),
                    triggers_.end());
    feedback_.erase(std::remove_if(feedback_.begin(), feedback_.end(),
                                   [&](const DeclaredFeedback& f) { return f.plugin == plugin; }),
                    feedback_.end());
}

}  // namespace spectra::host
