// SPDX-License-Identifier: GPL-3.0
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
    for (const spectra::FeedbackBinding& b : engine.show().feedback) {
        if (!b.enabled) continue;
        bool active = feedback_active(engine, b.state);
        auto it = last_.find(b.id);
        if (it != last_.end() && it->second == active) continue;   // no change
        last_[b.id] = active;
        MidiMsg m;
        m.type = b.output.type;
        m.channel = b.output.channel;
        m.number = b.output.number;
        m.value = active ? b.output.on_value : b.output.off_value;
        std::vector<std::byte> bytes = midi_message::encode(m);
        if (!bytes.empty()) midi_.send(b.output.destination, bytes);
    }
}

void FeedbackDriver::resync() {
    if (eng_) eng_->post([this](spectra::Engine& en) { reevaluate(en, true); });
}

}  // namespace spectra::host
