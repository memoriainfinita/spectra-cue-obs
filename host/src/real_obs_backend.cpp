// SPDX-License-Identifier: GPL-3.0
#include "real_obs_backend.h"

#include <algorithm>
#include <cmath>

#include <obs.h>

extern "C" {
#include <libavformat/avformat.h>
}

namespace spectra::host {

namespace {
obs_source_t* src(SourceHandle h) { return static_cast<obs_source_t*>(h.ptr); }

std::uint32_t anchor_to_align(Anchor a) {
    switch (a) {
        case Anchor::top_left: return OBS_ALIGN_TOP | OBS_ALIGN_LEFT;
        case Anchor::top_center: return OBS_ALIGN_TOP | OBS_ALIGN_CENTER;
        case Anchor::top_right: return OBS_ALIGN_TOP | OBS_ALIGN_RIGHT;
        case Anchor::center_left: return OBS_ALIGN_CENTER | OBS_ALIGN_LEFT;
        case Anchor::center: return OBS_ALIGN_CENTER;
        case Anchor::center_right: return OBS_ALIGN_CENTER | OBS_ALIGN_RIGHT;
        case Anchor::bottom_left: return OBS_ALIGN_BOTTOM | OBS_ALIGN_LEFT;
        case Anchor::bottom_center: return OBS_ALIGN_BOTTOM | OBS_ALIGN_CENTER;
        case Anchor::bottom_right: return OBS_ALIGN_BOTTOM | OBS_ALIGN_RIGHT;
    }
    return OBS_ALIGN_CENTER;
}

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
    // ffmpeg_source's speed_percent is an int property with range 1..200; out of
    // range the source misbehaves, so the design's 0.03..33 rate degrades to
    // 0.01..2.0 here. It also has no pitch preservation: s.preserve_pitch cannot
    // be honored (speed changes pitch). Both limits recorded in state.md TODO.
    int speed = static_cast<int>(std::lround(s.rate * 100.0));
    obs_data_set_int(settings, "speed_percent", std::clamp(speed, 1, 200));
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

SourceHandle RealObsBackend::create_image_source(const std::string& name, const std::string& file) {
    obs_data_t* settings = obs_data_create();
    obs_data_set_string(settings, "file", file.c_str());
    obs_source_t* source = obs_source_create("image_source", name.c_str(), settings, nullptr);
    obs_data_release(settings);
    if (!source) return SourceHandle{};
    obs_source_set_hidden(source, true);
    return SourceHandle{source};
}

void RealObsBackend::release_source(SourceHandle h) {
    if (!h) return;
    obs_source_t* s = src(h);
    obs_data_t* priv = obs_source_get_private_settings(s);
    auto* ctx = reinterpret_cast<EndedCtx*>(obs_data_get_int(priv, "spectra_ended_ctx"));
    obs_data_release(priv);
    if (ctx) {
        // Disconnect before releasing: media_ended fires on an OBS media thread,
        // and the signal mutex guarantees no callback is in flight once
        // disconnect returns, so deleting ctx below cannot race a late signal.
        signal_handler_t* sh = obs_source_get_signal_handler(s);
        signal_handler_disconnect(sh, "media_ended", on_media_ended, ctx);
    }
    auto it = visuals_.find(s);
    if (it != visuals_.end()) {
        if (it->second.scene) obs_scene_release(it->second.scene);  // drops the item's ref to s
        visuals_.erase(it);
    }
    obs_source_release(s);
    delete ctx;
}

void RealObsBackend::set_output_channel(int ch, SourceHandle h) {
    obs_source_t* out = nullptr;
    if (h) {
        auto it = visuals_.find(src(h));
        out = (it != visuals_.end() && it->second.scene)
                  ? obs_scene_get_source(it->second.scene)
                  : src(h);
    }
    obs_set_output_source(static_cast<std::uint32_t>(ch), out);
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
    if (auto it = probe_cache_.find(file); it != probe_cache_.end()) return it->second;
    // Direct FFmpeg probe: an ffmpeg_source only opens its file on activation,
    // so obs_source_media_get_duration reads 0 on a freshly created source.
    // avformat is the same FFmpeg OBS already loads in-process.
    std::optional<Ms> result;
    AVFormatContext* ctx = nullptr;
    if (avformat_open_input(&ctx, file.c_str(), nullptr, nullptr) == 0) {
        if (avformat_find_stream_info(ctx, nullptr) >= 0 && ctx->duration > 0)
            result = Ms{ctx->duration / (AV_TIME_BASE / 1000)};
        avformat_close_input(&ctx);
    }
    // Negative results are NOT cached: a probe can fail transiently (file
    // being copied, transient IO), and durations matter for the snapshot.
    if (result) probe_cache_[file] = result;
    return result;
}

void RealObsBackend::set_geometry(SourceHandle h, const GeometryParams& g) {
    if (!h) return;
    obs_source_t* inner = src(h);
    Visual& v = visuals_[inner];
    if (!v.scene) {
        obs_data_t* fs = obs_data_create();
        obs_data_set_double(fs, "opacity", g.opacity);   // color_filter_v2: float 0..1
        v.filter = obs_source_create("color_filter_v2", "spectra_opacity", fs, nullptr);
        obs_data_release(fs);
        obs_source_filter_add(inner, v.filter);
        obs_source_release(v.filter);                    // filter list keeps its own ref
        v.scene = obs_scene_create_private("spectra_visual_scene");
        v.item = obs_scene_add(v.scene, inner);
    }
    struct obs_video_info ovi;
    obs_get_video_info(&ovi);
    // Fill delegated to OBS bounds; user scale multiplies the bounds box. Pos is
    // an offset from the anchor. Exact composition tuned during the smoke-test.
    obs_bounds_type bt = OBS_BOUNDS_SCALE_INNER;
    if (g.fill == FillMode::fill) bt = OBS_BOUNDS_SCALE_OUTER;
    else if (g.fill == FillMode::stretch) bt = OBS_BOUNDS_STRETCH;
    struct vec2 bounds = {static_cast<float>(ovi.base_width * g.scale),
                          static_cast<float>(ovi.base_height * g.scale)};
    struct vec2 pos = {static_cast<float>(g.x), static_cast<float>(g.y)};
    obs_sceneitem_set_alignment(v.item, anchor_to_align(g.anchor));
    obs_sceneitem_set_bounds_type(v.item, bt);
    obs_sceneitem_set_bounds(v.item, &bounds);
    obs_sceneitem_set_bounds_alignment(v.item, OBS_ALIGN_CENTER);
    obs_sceneitem_set_pos(v.item, &pos);
    obs_sceneitem_set_rot(v.item, static_cast<float>(g.rotation));
}

void RealObsBackend::set_opacity(SourceHandle h, double o) {
    if (!h) return;
    auto it = visuals_.find(src(h));
    if (it == visuals_.end() || !it->second.filter) return;
    obs_data_t* s = obs_source_get_settings(it->second.filter);
    obs_data_set_double(s, "opacity", o);
    obs_source_update(it->second.filter, s);
    obs_data_release(s);
}

}  // namespace spectra::host
