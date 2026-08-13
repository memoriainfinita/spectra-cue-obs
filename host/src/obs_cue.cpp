// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/obs_cue.h>

#include <map>
#include <string>
#include <vector>

namespace spectra::host {

using nlohmann::json;

namespace {
// action -> the param keys it structurally requires.
const std::vector<std::string>* required_keys(const std::string& action) {
    static const std::map<std::string, std::vector<std::string>> table = {
        {"set_scene", {"scene"}},
        {"show_source", {"source"}},   // scene may be blank = current scene
        {"hide_source", {"source"}},
        {"mute", {"source"}},
        {"unmute", {"source"}},
        {"enable_filter", {"source", "filter"}},
        {"disable_filter", {"source", "filter"}},
        {"transition", {"scene"}},
        {"rec_start", {}}, {"rec_stop", {}},
        {"stream_start", {}}, {"stream_stop", {}},
        {"trigger_hotkey", {"hotkey"}},
    };
    auto it = table.find(action);
    return it == table.end() ? nullptr : &it->second;
}

class ObsCueInstance : public spectra::CueInstance {
public:
    ObsCueInstance(ObsBackend& obs, std::string cue_id, json params,
                   spectra::CueTypeCallbacks cb)
        : obs_(obs), cue_id_(std::move(cue_id)), params_(std::move(params)),
          cb_(std::move(cb)) {}

    bool start() override {
        // Resolve target strings by value; the real backend copies them into its
        // UI-thread task, so nothing here is captured by the instance's lifetime.
        const std::string action = params_.value("action", "");
        const std::string scene = params_.value("scene", "");
        const std::string source = params_.value("source", "");
        const std::string filter = params_.value("filter", "");
        const std::string hotkey = params_.value("hotkey", "");
        if (action == "set_scene")            obs_.set_program_scene(scene, cue_id_);
        else if (action == "show_source")     obs_.set_source_visible(scene, source, true, cue_id_);
        else if (action == "hide_source")     obs_.set_source_visible(scene, source, false, cue_id_);
        else if (action == "mute")            obs_.set_muted(source, true, cue_id_);
        else if (action == "unmute")          obs_.set_muted(source, false, cue_id_);
        else if (action == "enable_filter")   obs_.set_filter_enabled(source, filter, true, cue_id_);
        else if (action == "disable_filter")  obs_.set_filter_enabled(source, filter, false, cue_id_);
        else if (action == "transition")      obs_.trigger_transition(scene, cue_id_);
        else if (action == "rec_start")       obs_.set_recording(true);
        else if (action == "rec_stop")        obs_.set_recording(false);
        else if (action == "stream_start")    obs_.set_streaming(true);
        else if (action == "stream_stop")     obs_.set_streaming(false);
        else if (action == "trigger_hotkey")  obs_.trigger_hotkey(hotkey, cue_id_);
        else return false;                    // unknown action -> broken (never validated)
        // Fire-and-forget: on_finished is safe synchronously (engine wraps it in
        // marshal_, engine.cpp:210). The async action can still fail afterwards,
        // when this instance no longer exists: it reports through the backend
        // with the cue id, not via cb_.on_error.
        if (cb_.on_finished) cb_.on_finished();
        return true;
    }
    void stop() override {}
    void pause() override {}
    void resume() override {}
    void fade_to(const std::string&, double, const spectra::Curve&, spectra::Ms) override {}
    std::optional<spectra::Ms> duration() const override { return spectra::Ms{0}; }

private:
    ObsBackend& obs_;
    std::string cue_id_;   // for reporting a failure that happens after start()
    json params_;
    spectra::CueTypeCallbacks cb_;
};
}  // namespace

spectra::PropertyDescriptor ObsCueType::descriptor() const {
    spectra::PropertyDescriptor d;
    d.properties = {
        {"action", "Action", "enum",
         {{"values", {"set_scene", "show_source", "hide_source", "mute", "unmute",
                      "enable_filter", "disable_filter", "transition",
                      "rec_start", "rec_stop", "stream_start", "stream_stop",
                      "trigger_hotkey"}}}},
        {"scene", "Scene", "obs_scene",
         {{"show_when", {{"action", {"set_scene", "show_source", "hide_source", "transition"}}}}}},
        {"source", "Source", "obs_source",
         {{"depends_on", "scene"},
          {"show_when", {{"action", {"show_source", "hide_source", "mute", "unmute",
                                     "enable_filter", "disable_filter"}}}}}},
        {"filter", "Filter", "obs_filter",
         {{"depends_on", "source"},
          {"show_when", {{"action", {"enable_filter", "disable_filter"}}}}}},
        {"hotkey", "Hotkey", "obs_hotkey",
         {{"show_when", {{"action", "trigger_hotkey"}}}}},
    };
    return d;
}

nlohmann::json ObsCueType::default_params() const {
    return {{"action", "set_scene"}};
}

bool ObsCueType::validate(const spectra::Cue& cue) const {
    if (!cue.params.is_object() || !cue.params.contains("action")) return false;
    const std::string action = cue.params.value("action", "");
    const auto* keys = required_keys(action);
    if (!keys) return false;  // unknown action
    for (const auto& k : *keys)
        if (!cue.params.contains(k) || cue.params[k].get<std::string>().empty()) return false;
    return true;
}

std::unique_ptr<spectra::CueInstance> ObsCueType::create_instance(
    const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) {
    return std::make_unique<ObsCueInstance>(obs_, cue.id, cue.params, std::move(callbacks));
}

}  // namespace spectra::host
