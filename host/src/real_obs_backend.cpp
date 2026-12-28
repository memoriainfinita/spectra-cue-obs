// SPDX-License-Identifier: GPL-3.0
#include "real_obs_backend.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

#include <obs.h>
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <graphics/vec3.h>
#include <media-io/audio-io.h>
#include <util/platform.h>

#include <member_gain.h>
#include <ffmpeg_audio_source.h>
#include <obs_source_sink.h>
#include <spectra_host/corner_pin.h>
#include <spectra_host/obs_errors.h>
#include <spectra_host/file_stamp.h>
#include <spectra_host/geometry_params.h>
#include <spectra_host/sample_index.h>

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
    // Varispeed only: the pitch shifts with the speed, like tape (pitch-preserving
    // time-stretch was discarded, user decision 2026-07-22: DAW territory).
    // ffmpeg_source's speed_percent is an int clamped to 1..200, so the descriptor
    // caps rate at 0.1..2.0 and we clamp here as a guard.
    int speed = static_cast<int>(std::lround(s.rate * 100.0));
    obs_data_set_int(settings, "speed_percent", std::clamp(speed, 1, 200));
    // Without this, activation restarts the media: it clobbers the armed in-point
    // seek and fires media_ended on bus members mid-seek (reaps the cue). Sources
    // are created fresh per play, so playback still starts at 0 when unseeked.
    obs_data_set_bool(settings, "restart_on_activate", false);
    // Private: bus members must not surface in OBS' audio mixer. A public source
    // (even hidden) shows there as an unassigned channel with a warning, and
    // collides in the global name registry. Their audio reaches OBS only through
    // the bus mix. (PoC pattern: obs_source_create_private for members.)
    obs_source_t* source = obs_source_create_private("ffmpeg_source", name.c_str(), settings);
    obs_data_release(settings);
    if (!source) return SourceHandle{};

    // A null on_ended (native infinite loop, no in-point) means no natural end:
    // the source loops internally and never fires media_ended. Skip the signal.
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
    // Private for the same reason as media sources (never in the mixer / global list).
    obs_source_t* source = obs_source_create_private("image_source", name.c_str(), settings);
    obs_data_release(settings);
    if (!source) return SourceHandle{};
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
        if (it->second.warp) obs_source_filter_remove(s, it->second.warp);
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
void RealObsBackend::seek_media(SourceHandle h, Ms t) {
    // Called between pause_backing and resume_backing (MediaPlayback::apply_in_point):
    // the paused demux thread honors the seek without its EOF detector, which a
    // seek on a playing source can trip (media_ended fires and the cue reaps).
    if (h) obs_source_media_set_time(src(h), t.count());
}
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
    // Taken before opening: a file replaced meanwhile is probed again next time.
    const std::string stamp = file_stamp(file);
    if (auto it = probe_cache_.find(file);
        it != probe_cache_.end() && !stamp.empty() && it->second.stamp == stamp)
        return it->second.duration;
    // The reader answers this, so the duration the engine schedules against and
    // the material the reader delivers come from one derivation. Probing
    // separately is how they drifted: an ffmpeg_source only opens its file on
    // activation, so obs_source_media_get_duration reads 0 on a fresh source,
    // and the direct probe that replaced it rounded on its own.
    std::optional<Ms> result;
    if (auto source = FfmpegAudioSource::open(file, mix_rate_, mix_channels_)) {
        const std::int64_t n = source->length();
        if (n > 0) result = ms_from_samples(n, mix_rate_);
    }
    // Negative results are NOT cached: a probe can fail transiently (file
    // being copied, transient IO), and durations matter for the snapshot.
    if (result) probe_cache_[file] = {stamp, *result};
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
    // x/y are an offset from the anchor's reference point on the canvas, so the
    // default (center anchor, 0,0) centers the source (spec 2026-07-05).
    CanvasPos cp = resolve_position(g.anchor, g.x, g.y, ovi.base_width, ovi.base_height);
    struct vec2 pos = {static_cast<float>(cp.x), static_cast<float>(cp.y)};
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

namespace {
// Corner-pin shader filter: warps the source through a homography. The 9 matrix
// entries ride the source settings as m0..m8; video_render feeds them to the
// effect as three float3 rows. Identity by default (no visible warp).
const float kIdentity3[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};

struct CornerPinFilter {
    obs_source_t* source{nullptr};
    gs_effect_t* effect{nullptr};
    float rows[9]{1, 0, 0, 0, 1, 0, 0, 0, 1};
};

const char* cp_get_name(void*) { return "Spectra Corner-Pin"; }

void* cp_create(obs_data_t*, obs_source_t* source) {
    auto* f = new CornerPinFilter();
    f->source = source;
    char* path = obs_module_file("shaders/corner_pin.effect");
    obs_enter_graphics();
    f->effect = path ? gs_effect_create_from_file(path, nullptr) : nullptr;
    obs_leave_graphics();
    bfree(path);
    return f;
}

void cp_destroy(void* data) {
    auto* f = static_cast<CornerPinFilter*>(data);
    obs_enter_graphics();
    if (f->effect) gs_effect_destroy(f->effect);
    obs_leave_graphics();
    delete f;
}

void cp_defaults(obs_data_t* s) {
    for (int i = 0; i < 9; ++i) {
        char k[8];
        std::snprintf(k, sizeof k, "m%d", i);
        obs_data_set_default_double(s, k, kIdentity3[i]);
    }
}

void cp_update(void* data, obs_data_t* s) {
    auto* f = static_cast<CornerPinFilter*>(data);
    for (int i = 0; i < 9; ++i) {
        char k[8];
        std::snprintf(k, sizeof k, "m%d", i);
        f->rows[i] = static_cast<float>(obs_data_get_double(s, k));
    }
}

void cp_render(void* data, gs_effect_t*) {
    auto* f = static_cast<CornerPinFilter*>(data);
    if (!f->effect) {
        obs_source_skip_video_filter(f->source);
        return;
    }
    if (!obs_source_process_filter_begin(f->source, GS_RGBA, OBS_ALLOW_DIRECT_RENDERING))
        return;
    struct vec3 r0, r1, r2;
    vec3_set(&r0, f->rows[0], f->rows[1], f->rows[2]);
    vec3_set(&r1, f->rows[3], f->rows[4], f->rows[5]);
    vec3_set(&r2, f->rows[6], f->rows[7], f->rows[8]);
    gs_effect_set_vec3(gs_effect_get_param_by_name(f->effect, "cp_row0"), &r0);
    gs_effect_set_vec3(gs_effect_get_param_by_name(f->effect, "cp_row1"), &r1);
    gs_effect_set_vec3(gs_effect_get_param_by_name(f->effect, "cp_row2"), &r2);
    // The texture handed to a filter is premultiplied, so it goes down as it is:
    // the default blend would apply the alpha a second time.
    gs_blend_state_push();
    gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
    obs_source_process_filter_end(f->source, f->effect, 0, 0);
    gs_blend_state_pop();
}

struct obs_source_info g_cornerpin_info;
}  // namespace

void register_cornerpin_filter() {
    g_cornerpin_info.id = "spectra_cornerpin";
    g_cornerpin_info.type = OBS_SOURCE_TYPE_FILTER;
    // SRGB: blended in linear light, like the opacity filter below it. Without the
    // flag OBS runs this one in gamma space and a half-opaque layer comes out bright.
    g_cornerpin_info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_SRGB;
    g_cornerpin_info.get_name = cp_get_name;
    g_cornerpin_info.create = cp_create;
    g_cornerpin_info.destroy = cp_destroy;
    g_cornerpin_info.get_defaults = cp_defaults;
    g_cornerpin_info.update = cp_update;
    g_cornerpin_info.video_render = cp_render;
    obs_register_source(&g_cornerpin_info);
}

void RealObsBackend::set_corner_pin(SourceHandle h, const CornerPin& c) {
    if (!h) return;
    obs_source_t* inner = src(h);
    Visual& v = visuals_[inner];
    // set_geometry (ordering contract) already created the wrapper; add the warp
    // filter to the inner source lazily.
    if (!v.warp) {
        v.warp = obs_source_create_private("spectra_cornerpin", "spectra_warp", nullptr);
        obs_source_filter_add(inner, v.warp);
        obs_source_release(v.warp);   // the filter list keeps its own ref
    }
    auto m = corner_pin_sample_matrix(c);   // std::array<float,9>
    obs_data_t* s = obs_source_get_settings(v.warp);
    for (int i = 0; i < 9; ++i) {
        char k[8];
        std::snprintf(k, sizeof k, "m%d", i);
        obs_data_set_double(s, k, m[i]);
    }
    obs_source_update(v.warp, s);
    obs_data_release(s);
}

namespace {
const char* bus_get_name(void*) { return "Spectra Bus"; }
void* bus_create(obs_data_t*, obs_source_t*) { return bzalloc(1); }
void bus_destroy(void* data) { bfree(data); }
struct obs_source_info g_bus_info;
}  // namespace

void register_bus_source() {
    g_bus_info.id = "spectra_bus";
    g_bus_info.type = OBS_SOURCE_TYPE_INPUT;
    g_bus_info.output_flags = OBS_SOURCE_AUDIO;
    g_bus_info.get_name = bus_get_name;
    g_bus_info.create = bus_create;
    g_bus_info.destroy = bus_destroy;
    obs_register_source(&g_bus_info);
}

RealObsBackend::~RealObsBackend() = default;

RealObsBackend::BusState* RealObsBackend::bus_state(SourceHandle h) {
    auto it = buses_.find(static_cast<obs_source*>(h.ptr));
    return it == buses_.end() ? nullptr : it->second.get();
}

void RealObsBackend::on_bus_volume(void* data, calldata_t* cd) {
    auto* bus = static_cast<BusState*>(data);
    (void)cd;
    if (bus->on_level)
        bus->on_level(obs_source_get_volume(bus->source),
                      obs_source_muted(bus->source));
}

void RealObsBackend::on_bus_mute(void* data, calldata_t* cd) { on_bus_volume(data, cd); }

SourceHandle RealObsBackend::create_bus(const std::string& name,
                                        std::function<void(float, bool)> on_level) {
    struct obs_audio_info oai;
    if (obs_get_audio_info(&oai)) {
        const std::uint32_t rate = oai.samples_per_sec;
        const std::size_t chans = get_audio_channels(oai.speakers);
        // OBS can be reset to another mix format while the show runs, and every
        // buffer then holds the old one. Noticed here because this is where the
        // format is read; the clock stops, has its voices rebuilt and restarts.
        const bool changed = rate != mix_rate_ || chans != mix_channels_;
        mix_rate_ = rate;
        mix_channels_ = chans;
        std::lock_guard<std::mutex> lk(audio_engine_mx_);
        if (changed && clock_started_) clock_.reconfigure(rate, chans);
    }
    obs_source_t* source = obs_source_create("spectra_bus", name.c_str(), nullptr, nullptr);
    if (!source) return SourceHandle{};
    auto bus = std::make_unique<BusState>();
    bus->source = source;
    bus->on_level = std::move(on_level);
    signal_handler_t* sh = obs_source_get_signal_handler(source);
    signal_handler_connect(sh, "volume", on_bus_volume, bus.get());
    signal_handler_connect(sh, "mute", on_bus_mute, bus.get());
    if (const char* base = std::getenv("SPECTRA_DERIVE"); base && *base) {
        auto t = std::make_unique<DerivationTap>(
            derivation_file_name(base, name), static_cast<int>(mix_rate_));
        if (*t) bus->tap = std::move(t);
    }
    SourceHandle h{source};
    bus->sink = std::make_unique<ObsSourceSink>(source, mix_rate_, mix_channels_,
                                                &bus->balance, bus->tap.get());
    ObsSourceSink* sink = bus->sink.get();
    {
        std::lock_guard<std::mutex> lk(bus_mx_);
        buses_[source] = std::move(bus);
    }
    // Outside bus_mx_, by the lock order rule above destroy_bus.
    if (sink) {
        clock_.add_bus(source, sink);
        start_audio_engine();
    }
    return h;
}

void RealObsBackend::start_audio_engine() {
    std::lock_guard<std::mutex> lk(audio_engine_mx_);
    if (clock_started_ || audio_closed_) return;
    clock_started_ = true;
    // The clock reads its own anchor off this, on its thread, once it is
    // running: the pool below would otherwise sit between the anchor and the
    // first block and stay there as a negative lead for the whole session.
    clock_.set_time_source([] { return os_gettime_ns(); });
    prefetch_.start();
    clock_.start();
}

void RealObsBackend::close_audio_engine() {
    std::lock_guard<std::mutex> lk(audio_engine_mx_);
    audio_closed_ = true;
    if (!clock_started_) return;
    clock_started_ = false;
    clock_.stop();
    prefetch_.stop();
}

// LOCK ORDER RULE: never call into libobs while holding bus_mx_. It was written
// against the mixing callback, which took bus_mx_ under libobs' internal
// audio_cb_mutex; the callback no longer takes the lock, so that particular
// deadlock is gone, but the rule stays because the maps are still mutated from
// the engine thread while audio threads read what they point at. So: mutate the
// maps under bus_mx_, do libobs calls outside it, and keep the extracted
// Member/CaptureCtx alive (locals) until the callback is removed.

void RealObsBackend::destroy_bus(SourceHandle h) {
    auto* source = static_cast<obs_source*>(h.ptr);
    if (!source) return;
    std::unique_ptr<BusState> bus;
    std::vector<std::unique_ptr<CaptureCtx>> ctxs;   // keep alive past the removals
    {
        std::lock_guard<std::mutex> lk(bus_mx_);
        auto it = buses_.find(source);
        if (it == buses_.end()) return;
        bus = std::move(it->second);
        buses_.erase(it);
        for (auto& m : bus->members) {
            auto cit = capture_ctx_.find({m->source, source});
            if (cit != capture_ctx_.end()) {
                ctxs.push_back(std::move(cit->second));
                capture_ctx_.erase(cit);
            }
        }
    }
    // Members still hanging (instances should have detached already).
    for (auto& ctx : ctxs) {
        obs_source_remove_audio_capture_callback(ctx->member->source, on_member_audio,
                                                 ctx.get());
        obs_source_remove_active_child(source, ctx->member->source);
    }
    // The bus goes out of the clock before its sink is freed with the state.
    for (auto& m : bus->members) clock_.remove_foreign(m.get());
    clock_.remove_bus(source);
    // Once, on the way out, on the engine thread: what this bus actually handed
    // over. The peak is the useful half even when nothing clipped, because it
    // says how much room the show had left.
    if (bus->sink) {
        blog(LOG_INFO, "spectra: bus peak %.4f, %llu sample(s) over full scale",
             static_cast<double>(bus->sink->peak()),
             static_cast<unsigned long long>(bus->sink->clipped()));
        const ObsSourceSink::Lead l = bus->sink->lead();
        blog(LOG_INFO,
             "spectra: bus lead on '%s': %.1f ms at least (block %llu), %.1f at most, "
             "%.1f at the end, over %llu block(s)",
             obs_source_get_name(source) ? obs_source_get_name(source) : "?",
             l.min_ns / 1e6, static_cast<unsigned long long>(l.min_block),
             l.max_ns / 1e6, l.last_ns / 1e6,
             static_cast<unsigned long long>(l.blocks));
    }
    signal_handler_t* sh = obs_source_get_signal_handler(source);
    signal_handler_disconnect(sh, "volume", on_bus_volume, bus.get());
    signal_handler_disconnect(sh, "mute", on_bus_mute, bus.get());
    obs_source_release(source);
}

void RealObsBackend::attach_to_bus(SourceHandle bus_h, SourceHandle member_h) {
    auto* bus_src = static_cast<obs_source*>(bus_h.ptr);
    auto* member = static_cast<obs_source*>(member_h.ptr);
    if (!bus_src || !member) return;
    auto m = std::make_unique<Member>();
    m->source = member;
    auto ctx = std::make_unique<CaptureCtx>();
    CaptureCtx* ctx_raw = ctx.get();
    {
        std::lock_guard<std::mutex> lk(bus_mx_);
        auto it = buses_.find(bus_src);
        if (it == buses_.end()) return;
        ctx->self = this;
        ctx->bus = it->second.get();
        ctx->member = m.get();   // gain stays at its 1.0 default (non-copyable atomic)
        it->second->members.push_back(std::move(m));
        capture_ctx_[{member, bus_src}] = std::move(ctx);
    }
    // A member that libobs decodes is a pushed foreign source to the clock,
    // routed by the same table an audio cue's voice uses.
    clock_.add_foreign(ctx_raw->member);
    clock_.set_sends(ctx_raw->member, {RoutedSend{bus_src, 1.0f}});
    // Active child so the media decodes; capture feeds the mix; direct path
    // silenced — the member's audio reaches OBS only through the bus.
    obs_source_add_active_child(bus_src, member);
    obs_source_add_audio_capture_callback(member, on_member_audio, ctx_raw);
    obs_source_set_audio_mixers(member, 0);
    obs_source_set_monitoring_type(member, OBS_MONITORING_TYPE_NONE);
}

void RealObsBackend::detach_from_bus(SourceHandle bus_h, SourceHandle member_h) {
    auto* bus_src = static_cast<obs_source*>(bus_h.ptr);
    auto* member = static_cast<obs_source*>(member_h.ptr);
    if (!bus_src || !member) return;
    std::unique_ptr<CaptureCtx> ctx;   // stays alive until the callback is removed
    std::unique_ptr<Member> m;
    {
        std::lock_guard<std::mutex> lk(bus_mx_);
        auto cit = capture_ctx_.find({member, bus_src});
        if (cit != capture_ctx_.end()) {
            ctx = std::move(cit->second);
            capture_ctx_.erase(cit);
        }
        auto it = buses_.find(bus_src);
        if (it != buses_.end()) {
            auto& ms = it->second->members;
            for (auto mit = ms.begin(); mit != ms.end(); ++mit) {
                if ((*mit)->source == member) {
                    m = std::move(*mit);
                    ms.erase(mit);
                    break;
                }
            }
        }
    }
    if (ctx) obs_source_remove_audio_capture_callback(member, on_member_audio, ctx.get());
    // Only after the callback is gone: the clock must not be handed a member
    // whose next push is already in flight.
    if (m) {
        // Reported at zero too: a line that only appears when there is a debt
        // cannot tell a member that spliced nothing from a member the reader
        // never reached.
        const AudioClock::ForeignDrain d = clock_.foreign_drain(m.get());
        const double to_ms = mix_rate_ ? 1000.0 / mix_rate_ : 0.0;
        blog(LOG_INFO,
             "spectra: foreign drain on '%s': %llu frame(s) spliced in %u gap(s), %.1f ms; "
             "held %llu frame(s) at most and %llu at the end, %.1f ms and %.1f ms",
             obs_source_get_name(member) ? obs_source_get_name(member) : "?",
             static_cast<unsigned long long>(d.frames), d.gaps,
             to_ms * static_cast<double>(d.frames),
             static_cast<unsigned long long>(d.held_max),
             static_cast<unsigned long long>(d.held_last),
             to_ms * static_cast<double>(d.held_max),
             to_ms * static_cast<double>(d.held_last));
        clock_.remove_foreign(m.get());
    }
    obs_source_remove_active_child(bus_src, member);
}

void RealObsBackend::set_send_gain(SourceHandle bus, SourceHandle member, float gain) {
    std::lock_guard<std::mutex> lk(bus_mx_);
    auto it = capture_ctx_.find({static_cast<obs_source*>(member.ptr),
                                 static_cast<obs_source*>(bus.ptr)});
    if (it != capture_ctx_.end()) it->second->gain.store(gain);
}

void RealObsBackend::set_source_master(SourceHandle member, float gain) {
    if (member) obs_source_set_volume(static_cast<obs_source*>(member.ptr), gain);
}
void RealObsBackend::set_source_balance(SourceHandle member, float pan) {
    // Native 0..1 (0.5 = center). Read back in on_member_audio to attenuate L/R,
    // since the bus mix consumes the member's raw audio (pre-processing).
    if (member) obs_source_set_balance_value(static_cast<obs_source*>(member.ptr), (pan + 1.0f) * 0.5f);
}

float RealObsBackend::bus_volume(SourceHandle h) {
    return h ? obs_source_get_volume(static_cast<obs_source*>(h.ptr)) : 0.f;
}
void RealObsBackend::set_bus_volume(SourceHandle h, float v) {
    if (h) obs_source_set_volume(static_cast<obs_source*>(h.ptr), v);
}
bool RealObsBackend::bus_mute(SourceHandle h) {
    return h && obs_source_muted(static_cast<obs_source*>(h.ptr));
}
void RealObsBackend::set_bus_mute(SourceHandle h, bool m) {
    if (h) obs_source_set_muted(static_cast<obs_source*>(h.ptr), m);
}
float RealObsBackend::bus_balance(SourceHandle h) {
    std::lock_guard<std::mutex> lk(bus_mx_);
    BusState* b = bus_state(h);
    return b ? b->balance.load() : 0.f;
}
void RealObsBackend::set_bus_balance(SourceHandle h, float v) {
    std::lock_guard<std::mutex> lk(bus_mx_);
    if (BusState* b = bus_state(h)) b->balance.store(v);
}
std::uint32_t RealObsBackend::audio_mixers(SourceHandle h) {
    return h ? obs_source_get_audio_mixers(static_cast<obs_source*>(h.ptr)) : 0;
}
MonitoringType RealObsBackend::monitoring(SourceHandle h) {
    if (!h) return MonitoringType::none;
    switch (obs_source_get_monitoring_type(static_cast<obs_source*>(h.ptr))) {
    case OBS_MONITORING_TYPE_MONITOR_ONLY: return MonitoringType::monitor_only;
    case OBS_MONITORING_TYPE_MONITOR_AND_OUTPUT: return MonitoringType::monitor_and_output;
    default: return MonitoringType::none;
    }
}
void RealObsBackend::set_source_name(SourceHandle h, const std::string& n) {
    if (h) obs_source_set_name(static_cast<obs_source*>(h.ptr), n.c_str());
}

// Audio-thread callback for every member: the door audio libobs decodes comes
// in through. It applies the member's gain and its source pan and hands the
// block to the clock, which mixes every voice and emits the bus itself. Video
// cues arrive here for as long as they are decoded by a media source.
//
// Nothing is emitted from this thread, so the lock-order rule the mixing
// callback lived under no longer applies: bus_mx_ is not taken here.
void RealObsBackend::on_member_audio(void* param, obs_source_t* source,
                                     const struct audio_data* audio, bool muted) {
    auto* ctx = static_cast<CaptureCtx*>(param);
    if (!audio->frames) return;
    float master = muted ? 0.0f : obs_source_get_volume(source);
    const float g = master * ctx->gain.load();
    const float bal = obs_source_get_balance_value(source);
    const std::size_t nch = ctx->self->mix_channels_;
    const float* in[MAX_AUDIO_CHANNELS] = {};
    for (std::size_t ch = 0; ch < nch; ++ch)
        in[ch] = reinterpret_cast<const float*>(audio->data[ch]);
    bool unity = true;
    for (std::size_t ch = 0; ch < nch && unity; ++ch)
        unity = member_channel_gain(g, bal, ch) == 1.0f;
    if (!unity) {
        const float* scaled[MAX_AUDIO_CHANNELS] = {};
        for (std::size_t ch = 0; ch < nch; ++ch) {
            auto& buf = ctx->member->scaled[ch];
            if (buf.size() < audio->frames) buf.resize(audio->frames);
            const float cg = member_channel_gain(g, bal, ch);
            for (std::uint32_t i = 0; i < audio->frames; ++i)
                buf[i] = in[ch] ? in[ch][i] * cg : 0.0f;
            scaled[ch] = buf.data();
        }
        ctx->self->clock_.push_foreign(ctx->member, scaled, audio->frames);
        return;
    }
    ctx->self->clock_.push_foreign(ctx->member, in, audio->frames);
}

// ---- OBS environment control (obs cue-type) ----
namespace {

// A public bus source is spectra's own; keep it out of the enumeration.
bool is_internal_bus(obs_source_t* s) {
    const char* id = obs_source_get_unversioned_id(s);
    return id && std::string(id) == "spectra_bus";
}

// Flatten a scene's source names, recursing through groups.
bool collect_item_cb(obs_scene_t*, obs_sceneitem_t* item, void* param) {
    auto* out = static_cast<std::vector<std::string>*>(param);
    if (obs_sceneitem_is_group(item)) {
        obs_sceneitem_group_enum_items(item, collect_item_cb, param);
        return true;
    }
    obs_source_t* s = obs_sceneitem_get_source(item);
    const char* n = s ? obs_source_get_name(s) : nullptr;
    if (n) out->push_back(n);
    return true;
}

// First scene item whose source matches by name (recursive, first match wins).
struct FindItemCtx { std::string name; obs_sceneitem_t* found{nullptr}; };
bool find_item_cb(obs_scene_t*, obs_sceneitem_t* item, void* param) {
    auto* ctx = static_cast<FindItemCtx*>(param);
    if (ctx->found) return false;
    if (obs_sceneitem_is_group(item)) {
        obs_sceneitem_group_enum_items(item, find_item_cb, param);
        return ctx->found == nullptr;
    }
    obs_source_t* s = obs_sceneitem_get_source(item);
    const char* n = s ? obs_source_get_name(s) : nullptr;
    if (n && ctx->name == n) { ctx->found = item; return false; }
    return true;
}

bool enum_audio_cb(void* param, obs_source_t* s) {
    auto* env = static_cast<ObsEnvironment*>(param);
    if (is_internal_bus(s)) return true;
    const char* n = obs_source_get_name(s);
    if (!n) return true;
    if (obs_source_get_output_flags(s) & OBS_SOURCE_AUDIO) env->audio_sources.push_back(n);
    std::vector<std::string> fl;
    obs_source_enum_filters(s, [](obs_source_t*, obs_source_t* f, void* p) {
        const char* fn = obs_source_get_name(f);
        if (fn) static_cast<std::vector<std::string>*>(p)->push_back(fn);
    }, &fl);
    if (!fl.empty()) env->source_filters[n] = fl;
    return true;
}

// Run a task on the OBS UI thread. The task copies the strings it needs by
// value, so nothing depends on the (already destroyed) instant cue instance.
void on_ui(std::function<void()> fn) {
    obs_queue_task(OBS_TASK_UI, [](void* p) {
        auto* f = static_cast<std::function<void()>*>(p);
        (*f)();
        delete f;
    }, new std::function<void()>(std::move(fn)), false);
}

}  // namespace

ObsEnvironment RealObsBackend::enumerate_environment() {
    ObsEnvironment env;
    // Private wrapper scenes/sources are excluded by libobs enumeration; only the
    // public spectra_bus sources need filtering (done in enum_audio_cb).
    obs_frontend_source_list scenes = {};
    obs_frontend_get_scenes(&scenes);
    for (size_t i = 0; i < scenes.sources.num; ++i) {
        obs_source_t* s = scenes.sources.array[i];
        const char* nm = obs_source_get_name(s);
        if (!nm) continue;
        env.scenes.push_back(nm);
        std::vector<std::string> items;
        if (obs_scene_t* scene = obs_scene_from_source(s))
            obs_scene_enum_items(scene, collect_item_cb, &items);
        env.scene_sources[nm] = items;
    }
    obs_frontend_source_list_free(&scenes);
    obs_enum_sources(enum_audio_cb, &env);
    if (obs_source_t* prog = obs_frontend_get_current_scene()) {
        const char* nm = obs_source_get_name(prog);
        if (nm) env.program_scene = nm;
        obs_source_release(prog);
    }
    obs_enum_hotkeys([](void* param, obs_hotkey_id, obs_hotkey_t* key) -> bool {
        auto* e = static_cast<ObsEnvironment*>(param);
        const char* name = obs_hotkey_get_name(key);
        const char* desc = obs_hotkey_get_description(key);
        if (name) e->hotkeys.push_back({name, desc ? desc : name});
        return true;
    }, &env);
    return env;
}

void RealObsBackend::report_obs_error(const std::string& cue_id,
                                     const std::string& message) const {
    blog(LOG_WARNING, "spectra: %s", message.c_str());
    if (error_reporter_) error_reporter_(cue_id, message);
}

void RealObsBackend::set_program_scene(const std::string& scene, const std::string& cue_id) {
    on_ui([this, scene, cue_id] {
        obs_source_t* s = obs_get_source_by_name(scene.c_str());
        if (s) { obs_frontend_set_current_scene(s); obs_source_release(s); }
        else report_obs_error(cue_id, obs_scene_missing(scene));
    });
}

void RealObsBackend::set_source_visible(const std::string& scene, const std::string& source,
                                        bool visible, const std::string& cue_id) {
    on_ui([this, scene, source, visible, cue_id] {
        obs_source_t* sc = scene.empty() ? obs_frontend_get_current_scene()
                                         : obs_get_source_by_name(scene.c_str());
        if (!sc) { report_obs_error(cue_id, obs_scene_missing(scene)); return; }
        if (obs_scene_t* s = obs_scene_from_source(sc)) {
            FindItemCtx fc{source};
            obs_scene_enum_items(s, find_item_cb, &fc);
            if (fc.found) obs_sceneitem_set_visible(fc.found, visible);
            else report_obs_error(cue_id, obs_source_missing(source));
        }
        obs_source_release(sc);
    });
}

void RealObsBackend::set_muted(const std::string& source, bool muted,
                               const std::string& cue_id) {
    on_ui([this, source, muted, cue_id] {
        obs_source_t* s = obs_get_source_by_name(source.c_str());
        if (s) { obs_source_set_muted(s, muted); obs_source_release(s); }
        else report_obs_error(cue_id, obs_source_missing(source));
    });
}

void RealObsBackend::set_filter_enabled(const std::string& source, const std::string& filter,
                                        bool enabled, const std::string& cue_id) {
    on_ui([this, source, filter, enabled, cue_id] {
        obs_source_t* s = obs_get_source_by_name(source.c_str());
        if (!s) { report_obs_error(cue_id, obs_source_missing(source)); return; }
        obs_source_t* f = obs_source_get_filter_by_name(s, filter.c_str());
        if (f) { obs_source_set_enabled(f, enabled); obs_source_release(f); }
        else report_obs_error(cue_id, obs_filter_missing(source, filter));
        obs_source_release(s);
    });
}

void RealObsBackend::trigger_transition(const std::string& preview_scene,
                                        const std::string& cue_id) {
    on_ui([this, preview_scene, cue_id] {
        if (!obs_frontend_preview_program_mode_active()) {
            report_obs_error(cue_id, obs_needs_studio_mode());
            return;
        }
        obs_source_t* s = obs_get_source_by_name(preview_scene.c_str());
        if (s) { obs_frontend_set_current_preview_scene(s); obs_source_release(s); }
        else report_obs_error(cue_id, obs_scene_missing(preview_scene));
        obs_frontend_preview_program_trigger_transition();
    });
}

void RealObsBackend::set_recording(bool active) {
    on_ui([active] {
        if (active) { if (!obs_frontend_recording_active()) obs_frontend_recording_start(); }
        else { if (obs_frontend_recording_active()) obs_frontend_recording_stop(); }
    });
}

void RealObsBackend::set_streaming(bool active) {
    on_ui([active] {
        if (active) { if (!obs_frontend_streaming_active()) obs_frontend_streaming_start(); }
        else { if (obs_frontend_streaming_active()) obs_frontend_streaming_stop(); }
    });
}

void RealObsBackend::trigger_hotkey(const std::string& hotkey_name,
                                    const std::string& cue_id) {
    on_ui([this, hotkey_name, cue_id] {
        struct HKCtx { std::string name; obs_hotkey_id id; } ctx{hotkey_name, OBS_INVALID_HOTKEY_ID};
        obs_enum_hotkeys([](void* p, obs_hotkey_id id, obs_hotkey_t* key) -> bool {
            auto* c = static_cast<HKCtx*>(p);
            const char* n = obs_hotkey_get_name(key);
            if (n && c->name == n) { c->id = id; return false; }
            return true;
        }, &ctx);
        if (ctx.id == OBS_INVALID_HOTKEY_ID) {
            report_obs_error(cue_id, obs_hotkey_missing(hotkey_name));
            return;
        }
        // Best-effort: fire the routed callback edges. Does not toggle global
        // rerouting (that would hijack every OBS hotkey).
        obs_hotkey_trigger_routed_callback(ctx.id, true);
        obs_hotkey_trigger_routed_callback(ctx.id, false);
    });
}

// ---- Source lifecycle (obs capability) ----

std::vector<std::string> RealObsBackend::source_kinds() {
    std::vector<std::string> out;
    const char* id = nullptr;
    for (std::size_t i = 0; obs_enum_input_types(i, &id); ++i)
        if (id) out.push_back(id);
    return out;
}

ObsEdit RealObsBackend::create_source(const std::string& scene, const std::string& name,
                                      const std::string& kind,
                                      const std::string& settings_json, bool visible) {
    obs_source_t* sc = obs_get_source_by_name(scene.c_str());
    obs_scene_t* target = sc ? obs_scene_from_source(sc) : nullptr;
    if (!target) { if (sc) obs_source_release(sc); return ObsEdit::no_such_scene; }
    std::vector<std::string> kinds = source_kinds();
    if (std::find(kinds.begin(), kinds.end(), kind) == kinds.end()) {
        obs_source_release(sc);
        return ObsEdit::unknown_kind;
    }
    // One namespace for every source in the collection: a name already taken is
    // refused rather than letting obs_source_create hand back a second source
    // under the same name, which obs_get_source_by_name could not tell apart.
    if (obs_source_t* clash = obs_get_source_by_name(name.c_str())) {
        obs_source_release(clash);
        obs_source_release(sc);
        return ObsEdit::name_taken;
    }
    obs_data_t* settings = obs_data_create_from_json(settings_json.c_str());
    obs_source_t* created = obs_source_create(kind.c_str(), name.c_str(), settings, nullptr);
    obs_data_release(settings);
    if (!created) { obs_source_release(sc); return ObsEdit::unknown_kind; }
    obs_sceneitem_t* item = obs_scene_add(target, created);
    if (item) obs_sceneitem_set_visible(item, visible);
    // The scene item holds the reference from here on.
    obs_source_release(created);
    obs_source_release(sc);
    return ObsEdit::ok;
}

ObsEdit RealObsBackend::remove_source(const std::string& name) {
    obs_source_t* s = obs_get_source_by_name(name.c_str());
    if (!s) return ObsEdit::no_such_source;
    obs_source_remove(s);   // signals every scene holding it to drop its item
    obs_source_release(s);
    return ObsEdit::ok;
}

ObsEdit RealObsBackend::set_source_settings(const std::string& name,
                                            const std::string& settings_json) {
    obs_source_t* s = obs_get_source_by_name(name.c_str());
    if (!s) return ObsEdit::no_such_source;
    obs_data_t* settings = obs_data_create_from_json(settings_json.c_str());
    obs_source_update(s, settings);
    obs_data_release(settings);
    obs_source_release(s);
    return ObsEdit::ok;
}

ObsEdit RealObsBackend::set_source_monitoring(const std::string& source, MonitoringType t) {
    obs_source_t* s = obs_get_source_by_name(source.c_str());
    if (!s) return ObsEdit::no_such_source;
    obs_monitoring_type mt = OBS_MONITORING_TYPE_NONE;
    if (t == MonitoringType::monitor_only) mt = OBS_MONITORING_TYPE_MONITOR_ONLY;
    else if (t == MonitoringType::monitor_and_output) mt = OBS_MONITORING_TYPE_MONITOR_AND_OUTPUT;
    obs_source_set_monitoring_type(s, mt);
    obs_source_release(s);
    return ObsEdit::ok;
}

std::string RealObsBackend::last_recording() {
    const char* path = obs_frontend_get_last_recording();
    return path ? std::string(path) : std::string();
}

ObsEdit RealObsBackend::restart_media(const std::string& source) {
    obs_source_t* s = obs_get_source_by_name(source.c_str());
    if (!s) return ObsEdit::no_such_source;
    obs_source_media_restart(s);
    obs_source_release(s);
    return ObsEdit::ok;
}

}  // namespace spectra::host
