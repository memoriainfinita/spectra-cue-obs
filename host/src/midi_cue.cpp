// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/midi_cue.h>
#include <spectra_host/midi_message.h>

namespace spectra::host {

using nlohmann::json;

namespace {
bool valid_type(const std::string& t) {
    return t == "note_on" || t == "note_off" || t == "cc" || t == "program_change";
}

class MidiCueInstance : public spectra::CueInstance {
public:
    MidiCueInstance(MidiSender& sender, json params, spectra::CueTypeCallbacks cb)
        : sender_(sender), params_(std::move(params)), cb_(std::move(cb)) {}

    bool start() override {
        const std::string dest = params_.value("destination", "");
        bool ok = true;
        for (const auto& jm : params_.value("messages", json::array())) {
            MidiMsg m;
            m.type = jm.value("type", "");
            m.channel = jm.value("channel", 1);
            m.number = jm.value("number", 0);
            m.value = jm.value("value", 0);
            std::vector<std::byte> bytes = midi_message::encode(m);
            if (bytes.empty()) continue;
            if (!sender_.send(dest, bytes)) ok = false;
        }
        if (!ok && cb_.on_error) cb_.on_error("midi: destination '" + dest + "' is missing or its port is not connected");
        if (cb_.on_finished) cb_.on_finished();
        return true;
    }
    void stop() override {}
    void pause() override {}
    void resume() override {}
    void fade_to(const std::string&, double, const spectra::Curve&, spectra::Ms) override {}
    std::optional<spectra::Ms> duration() const override { return spectra::Ms{0}; }

private:
    MidiSender& sender_;
    json params_;
    spectra::CueTypeCallbacks cb_;
};
}  // namespace

spectra::PropertyDescriptor MidiCueType::descriptor() const {
    spectra::PropertyDescriptor d;
    d.properties = {
        {"destination", "Destination", "midi_destination", nlohmann::json::object()},
        {"messages", "Messages", "midi_messages", nlohmann::json::object()},
    };
    return d;
}

nlohmann::json MidiCueType::default_params() const {
    return {{"messages", nlohmann::json::array()}};
}

bool MidiCueType::validate(const spectra::Cue& cue) const {
    if (!cue.params.is_object()) return false;
    if (cue.params.value("destination", std::string()).empty()) return false;
    if (cue.params.contains("messages")) {
        const auto& ms = cue.params["messages"];
        if (!ms.is_array()) return false;
        for (const auto& m : ms) {
            if (!m.is_object() || !valid_type(m.value("type", std::string()))) return false;
            int ch = m.value("channel", 1);
            if (ch < 1 || ch > 16) return false;
        }
    }
    return true;
}

std::unique_ptr<spectra::CueInstance> MidiCueType::create_instance(
    const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) {
    return std::make_unique<MidiCueInstance>(sender_, cue.params, std::move(callbacks));
}

}  // namespace spectra::host
