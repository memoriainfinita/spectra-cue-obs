// SPDX-License-Identifier: GPL-3.0
#include <functional>
#include <spectra_host/feedback.h>
#include <spectra/engine.h>
#include <spectra/engine_thread.h>
#include <spectra/events.h>
#include <spectra_host/midi_sender.h>
#include <spectra_host/midi_message.h>

namespace spectra::host {

std::string resolve_button_cue(const spectra::Show& show, int page, int row, int col) {
    for (const spectra::ButtonSet& s : show.button_sets) {
        if (s.id != show.active_set_id) continue;
        for (const spectra::ButtonSlot& b : s.layout) {
            if (b.page == page && b.row == row && b.col == col)
                return !b.cue_ref.empty() ? b.cue_ref : (b.cue ? b.cue->id : std::string());
        }
    }
    return {};
}

bool feedback_active(spectra::Engine& engine, const spectra::FeedbackState& state) {
    if (state.kind == "cue")
        return engine.live_count(state.params.value("cue_id", std::string())) > 0;
    if (state.kind == "transport") {
        bool paused = engine.snapshot().transport_paused;
        std::string op = state.params.value("op", std::string("pause"));
        return (op == "resume" || op == "play") ? !paused : paused;
    }
    if (state.kind == "action_button") {
        std::string cue = resolve_button_cue(engine.show(),
            state.params.value("page", 0), state.params.value("row", 0),
            state.params.value("col", 0));
        return !cue.empty() && engine.live_count(cue) > 0;
    }
    return false;
}

FeedbackDriver::FeedbackDriver(MidiSender& midi) : midi_(midi) {}

FeedbackDriver::FeedbackDriver(spectra::EngineThread& eng, spectra::EventBus& bus, MidiSender& midi)
    : eng_(&eng), bus_(&bus), midi_(midi) {
    sub_ = bus_->subscribe([this](const spectra::Event& e) {
        if (!relevant(static_cast<int>(e.type))) return;
        bool reset = (e.type == spectra::EventType::show_loaded);
        eng_->post([this, reset](spectra::Engine& en) { reevaluate(en, reset); });
    });
}

FeedbackDriver::~FeedbackDriver() {
    if (bus_ && sub_) bus_->unsubscribe(sub_);
}

bool FeedbackDriver::relevant(int t) {
    using E = spectra::EventType;
    switch (static_cast<E>(t)) {
    case E::cue_started: case E::cue_stopped: case E::cue_finished: case E::cue_devamped:
    case E::cue_paused: case E::cue_resumed:
    case E::transport_paused: case E::transport_resumed:
    case E::active_set_changed: case E::active_list_changed:
    case E::show_loaded:
        return true;
    default:
        return false;   // ignore cue_progress, bus_level, playhead_moved, ...
    }
}

void FeedbackDriver::reevaluate(spectra::Engine& engine, bool reset) {
    if (reset) last_.clear();

    // Shared by both lists so the diff-against-cache rule cannot drift between
    // them. `emit` takes the bytes because that is the only real difference: a
    // show binding names a destination the host keeps synced from the show, a
    // declared one names an output port directly, because a plugin's MIDI is its
    // own and must not depend on show configuration it did not write.
    auto step = [&](const std::string& key, const spectra::FeedbackState& state,
                    const std::string& type, int channel, int number, int on_value,
                    int off_value, const std::function<bool(const std::vector<std::byte>&)>& emit,
                    const std::string& target, const std::function<std::string()>& describe) {
        bool active = feedback_active(engine, state);
        auto it = last_.find(key);
        if (it != last_.end() && it->second == active) return;   // no change
        last_[key] = active;
        MidiMsg m;
        m.type = type;
        m.channel = channel;
        m.number = number;
        m.value = active ? on_value : off_value;
        std::vector<std::byte> bytes = midi_message::encode(m);
        if (bytes.empty()) return;
        // A send that goes nowhere used to be indistinguishable from one that
        // worked, so a mistyped port name meant a lamp that never lit and never
        // said why. Reported ONCE per streak, and keyed by the DEVICE rather
        // than by the binding: one surface left at home is one line, not one per
        // lamp wired to it, and the device is also the only thing anyone can go
        // and fix. A send that succeeds rearms it, so the device leaving again
        // is news again.
        if (emit(bytes)) {
            failing_.erase(target);
        } else if (failing_.insert(target).second) {
            engine.report_error("", describe());
        }
    };

    for (const spectra::FeedbackBinding& b : engine.show().feedback) {
        if (!b.enabled) continue;
        // The destination id is internal and means nothing to whoever has to act
        // on this, so the message carries the name and port the Settings screen
        // shows. A binding pointing at a destination that no longer exists says
        // so rather than quoting an id back.
        const spectra::MidiDestination* dest =
            engine.show().find_midi_destination(b.output.destination);
        step(b.id, b.state, b.output.type, b.output.channel, b.output.number,
             b.output.on_value, b.output.off_value,
             [&](const std::vector<std::byte>& bytes) {
                 return midi_.send(b.output.destination, bytes);
             },
             "dest:" + b.output.destination,
             [&] {
                 if (!dest) return std::string("feedback: its MIDI destination no longer exists");
                 return "feedback: MIDI destination \"" + dest->name + "\" (port \"" +
                        dest->port_name + "\") is not reachable";
             });
    }

    if (!declarations_) return;
    for (const DeclaredFeedback& d : declarations_->feedback()) {
        // Namespaced: the cache is shared with the show's bindings, so a plugin
        // that picked a show binding's id would steal its entry and one of the
        // two LEDs would stop tracking.
        step(declaration_key(d.plugin, d.id), d.state, d.type, d.channel, d.number,
             d.on_value, d.off_value,
             [&](const std::vector<std::byte>& bytes) { return midi_.send_raw(d.port, bytes); },
             // Keyed by port and not by plugin: two plugins lighting the same
             // absent surface is still one absent surface.
             "port:" + d.port,
             [&] {
                 // The port name is the likely culprit and it cannot be edited
                 // from the panel: it lives in the plugin, so the plugin is
                 // named too.
                 return "plugin \"" + d.plugin + "\" feedback \"" + d.id +
                        "\": MIDI port \"" + d.port + "\" is not reachable";
             });
    }
}

void FeedbackDriver::resync() {
    if (eng_) eng_->post([this](spectra::Engine& en) { reevaluate(en, true); });
}

}  // namespace spectra::host
