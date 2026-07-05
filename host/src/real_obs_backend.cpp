// SPDX-License-Identifier: GPL-3.0
#include "real_obs_backend.h"

#include <obs.h>

namespace spectra::host {

namespace {
obs_source_t* src(SourceHandle h) { return static_cast<obs_source_t*>(h.ptr); }

// media_ended signal trampoline; the on_ended std::function is heap-owned
// and released when the source is released.
struct EndedCtx { std::function<void()> fn; };
void on_media_ended(void* data, calldata_t*) {
    auto* ctx = static_cast<EndedCtx*>(data);
    if (ctx && ctx->fn) ctx->fn();
}
}  // namespace

SourceHandle RealObsBackend::create_media_source(const std::string& name, const MediaSettings& s,
                                                 std::function<void()> on_ended) {
    obs_data_t* settings = obs_data_create();
    obs_data_set_string(settings, "local_file", s.file.c_str());
    obs_data_set_bool(settings, "looping", s.looping);
    obs_data_set_double(settings, "speed_percent", s.rate * 100.0);
    obs_source_t* source = obs_source_create("ffmpeg_source", name.c_str(), settings, nullptr);
    obs_data_release(settings);
    if (!source) return SourceHandle{};
    obs_source_set_hidden(source, true);

    // A null on_ended (looping cues, T3) means no natural end: skip the signal
    // so media_ended cannot fire "trigger after end" on every loop.
    if (on_ended) {
        auto* ctx = new EndedCtx{std::move(on_ended)};
        signal_handler_t* sh = obs_source_get_signal_handler(source);
        signal_handler_connect(sh, "media_ended", on_media_ended, ctx);
        // Stash ctx pointer so release can free it.
        obs_data_t* priv = obs_source_get_private_settings(source);
        obs_data_set_int(priv, "spectra_ended_ctx", reinterpret_cast<long long>(ctx));
        obs_data_release(priv);
    }
    return SourceHandle{source};
}

void RealObsBackend::release_source(SourceHandle h) {
    if (!h) return;
    obs_source_t* s = src(h);
    obs_data_t* priv = obs_source_get_private_settings(s);
    auto* ctx = reinterpret_cast<EndedCtx*>(obs_data_get_int(priv, "spectra_ended_ctx"));
    obs_data_release(priv);
    obs_source_release(s);
    delete ctx;
}

void RealObsBackend::set_output_channel(int ch, SourceHandle h) {
    obs_set_output_source(static_cast<std::uint32_t>(ch), h ? src(h) : nullptr);
}
void RealObsBackend::media_restart(SourceHandle h) { if (h) obs_source_media_restart(src(h)); }
void RealObsBackend::set_volume(SourceHandle h, float v) { if (h) obs_source_set_volume(src(h), v); }
void RealObsBackend::set_audio_mixers(SourceHandle h, std::uint32_t m) {
    if (h) obs_source_set_audio_mixers(src(h), m);
}
void RealObsBackend::set_monitoring(SourceHandle h, MonitoringType t) {
    if (!h) return;
    obs_monitoring_type mt = OBS_MONITORING_TYPE_NONE;
    if (t == MonitoringType::monitor_only) mt = OBS_MONITORING_TYPE_MONITOR_ONLY;
    else if (t == MonitoringType::monitor_and_output) mt = OBS_MONITORING_TYPE_MONITOR_AND_OUTPUT;
    obs_source_set_monitoring_type(src(h), mt);
}
void RealObsBackend::pause_backing(SourceHandle h) {
    if (h) obs_source_media_play_pause(src(h), true);
}
void RealObsBackend::resume_backing(SourceHandle h) {
    if (h) obs_source_media_play_pause(src(h), false);
}
std::optional<Ms> RealObsBackend::media_time(SourceHandle h) {
    if (!h) return std::nullopt;
    return Ms{obs_source_media_get_time(src(h))};
}
std::optional<Ms> RealObsBackend::probe_duration(const std::string& file) {
    obs_data_t* settings = obs_data_create();
    obs_data_set_string(settings, "local_file", file.c_str());
    obs_source_t* tmp = obs_source_create_private("ffmpeg_source", "spectra_probe", settings);
    obs_data_release(settings);
    if (!tmp) return std::nullopt;
    int64_t dur = obs_source_media_get_duration(tmp);
    obs_source_release(tmp);
    if (dur <= 0) return std::nullopt;
    return Ms{dur};
}

}  // namespace spectra::host
