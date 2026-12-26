// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/osc_cue.h>
#include <spectra_host/osc_message.h>

namespace spectra::host {

using nlohmann::json;

namespace {
bool valid_type(const std::string& t) {
    return t == "i" || t == "f" || t == "s" || t == "T" || t == "F";
}

class OscCueInstance : public spectra::CueInstance {
public:
    OscCueInstance(OscSender& sender, json params, spectra::CueTypeCallbacks cb)
        : sender_(sender), params_(std::move(params)), cb_(std::move(cb)) {}

    bool start() override {
        const std::string dest = params_.value("destination", "");
        const std::string address = params_.value("address", "/");
        OscArgs args = osc_message::parse_args(params_.value("args", json::array()));
        std::vector<std::byte> bytes = osc_message::encode(address, args);
        const std::string error = sender_.send(dest, bytes);
        if (!error.empty() && cb_.on_error) cb_.on_error("osc: " + error);
        if (cb_.on_finished) cb_.on_finished();
        return true;
    }
    void stop() override {}
    void pause() override {}
    void resume() override {}
    void fade_to(const std::string&, double, const spectra::Curve&, spectra::Ms) override {}
    std::optional<spectra::Ms> duration() const override { return spectra::Ms{0}; }

private:
    OscSender& sender_;
    json params_;
    spectra::CueTypeCallbacks cb_;
};
}  // namespace

spectra::PropertyDescriptor OscCueType::descriptor() const {
    spectra::PropertyDescriptor d;
    d.properties = {
        {"destination", "Destination", "osc_destination", nlohmann::json::object()},
        {"address", "Address", "string", nlohmann::json::object()},
        {"args", "Arguments", "osc_args", nlohmann::json::object()},
    };
    return d;
}

nlohmann::json OscCueType::default_params() const {
    return {{"address", "/"}, {"args", nlohmann::json::array()}};
}

bool OscCueType::validate(const spectra::Cue& cue) const {
    if (!cue.params.is_object()) return false;
    const std::string dest = cue.params.value("destination", "");
    const std::string address = cue.params.value("address", "");
    if (dest.empty()) return false;
    if (address.empty() || address[0] != '/') return false;
    if (cue.params.contains("args")) {
        const auto& a = cue.params["args"];
        if (!a.is_array()) return false;
        for (const auto& arg : a) {
            if (!arg.is_object() || !arg.contains("type")) return false;
            const std::string t = arg.value("type", "");
            if (!valid_type(t)) return false;
            if ((t == "i" || t == "f" || t == "s") && !arg.contains("value")) return false;
        }
    }
    return true;
}

std::unique_ptr<spectra::CueInstance> OscCueType::create_instance(
    const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) {
    return std::make_unique<OscCueInstance>(sender_, cue.params, std::move(callbacks));
}

}  // namespace spectra::host
