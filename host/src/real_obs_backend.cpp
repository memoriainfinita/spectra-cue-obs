// SPDX-License-Identifier: GPL-3.0
#include "real_obs_backend.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include <obs.h>
#include <obs-module.h>
#include <media-io/audio-io.h>
#include <util/platform.h>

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
        mix_rate_ = oai.samples_per_sec;
        mix_channels_ = get_audio_channels(oai.speakers);
    }
    obs_source_t* source = obs_source_create("spectra_bus", name.c_str(), nullptr, nullptr);
    if (!source) return SourceHandle{};
    auto bus = std::make_unique<BusState>();
    bus->source = source;
    bus->on_level = std::move(on_level);
    signal_handler_t* sh = obs_source_get_signal_handler(source);
    signal_handler_connect(sh, "volume", on_bus_volume, bus.get());
    signal_handler_connect(sh, "mute", on_bus_mute, bus.get());
    SourceHandle h{source};
    {
        std::lock_guard<std::mutex> lk(bus_mx_);
        buses_[source] = std::move(bus);
    }
    return h;
}

// LOCK ORDER RULE: never call into libobs while holding bus_mx_. The capture
// callback runs under libobs' internal audio_cb_mutex and takes bus_mx_; a
// libobs call under bus_mx_ that also takes audio_cb_mutex (add/remove capture
// callback) would deadlock the engine thread against the audio thread. So:
// mutate the maps under bus_mx_, do libobs calls outside it, and keep the
// extracted Member/CaptureCtx alive (locals) until the callback is removed.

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
        // First member becomes the bus clock (drives the mix from its callback).
        bool has_clock = false;
        for (auto& mem : it->second->members) if (mem->is_clock) { has_clock = true; break; }
        m->is_clock = !has_clock;
        it->second->members.push_back(std::move(m));
        capture_ctx_[{member, bus_src}] = std::move(ctx);
    }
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
                    bool was_clock = (*mit)->is_clock;
                    m = std::move(*mit);
                    ms.erase(mit);
                    // Promote a survivor to clock; clear its backlog so the mix
                    // resumes without accumulated latency.
                    if (was_clock && !ms.empty()) {
                        ms.front()->is_clock = true;
                        for (auto& ring : ms.front()->ring) ring.clear();
                    }
                    break;
                }
            }
        }
    }
    if (ctx) obs_source_remove_audio_capture_callback(member, on_member_audio, ctx.get());
    obs_source_remove_active_child(bus_src, member);
}

void RealObsBackend::set_member_gain(SourceHandle member, float gain) {
    if (member) obs_source_set_volume(static_cast<obs_source*>(member.ptr), gain);  // legacy path (master)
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

// Audio-thread callback for every member. Non-clock members buffer their
// gain-applied samples into a ring. The clock member (elected in attach_to_bus)
// drives the bus output: it takes its own frames as the mix base, adds up to
// ad->frames of each other member's buffered samples, and emits the result on
// OBS' real audio clock (out.timestamp = audio->timestamp). Driving output from
// the audio clock (not a wall-clock pump) is what stops the growing buffering.
//
// LOCK ORDER RULE (unchanged): build the mix and drain rings under bus_mx_, then
// release it before calling obs_source_output_audio — libobs must never be
// called while bus_mx_ is held (see the note above destroy_bus).
//
// Limitation: if only the clock member's cue is paused per-cue while others play,
// the bus falls silent until the clock resumes or is replaced (transport pause,
// which pauses every cue, is unaffected). Acceptable for now; a dedicated silent
// clock source per bus would remove it.
void RealObsBackend::on_member_audio(void* param, obs_source_t* source,
                                     const struct audio_data* audio, bool muted) {
    auto* ctx = static_cast<CaptureCtx*>(param);
    if (!audio->frames) return;
    float master = muted ? 0.0f : obs_source_get_volume(source);
    float gain = master * ctx->gain.load();   // master × this send's trim
    const std::uint32_t frames = audio->frames;
    const std::size_t chans = ctx->self->mix_channels_;
    bool is_clock = false;
    std::vector<float> mix[MAX_AUDIO_CHANNELS];
    {
        std::lock_guard<std::mutex> lk(ctx->self->bus_mx_);
        is_clock = ctx->member->is_clock;
        if (!is_clock) {
            for (std::size_t ch = 0; ch < chans; ++ch) {
                const float* in = reinterpret_cast<const float*>(audio->data[ch]);
                if (!in) continue;
                auto& ring = ctx->member->ring[ch];
                for (std::uint32_t i = 0; i < frames; ++i)
                    ring.push_back(in[i] * gain);
                while (ring.size() > ctx->self->mix_rate_)   // cap ~1 s
                    ring.pop_front();
            }
        } else {
            for (std::size_t ch = 0; ch < chans; ++ch) {
                mix[ch].resize(frames);
                const float* in = reinterpret_cast<const float*>(audio->data[ch]);
                for (std::uint32_t i = 0; i < frames; ++i)
                    mix[ch][i] = in ? in[i] * gain : 0.0f;
            }
            for (auto& m : ctx->bus->members) {
                if (m.get() == ctx->member) continue;   // clock feeds from ad->data, not a ring
                for (std::size_t ch = 0; ch < chans; ++ch) {
                    auto& ring = m->ring[ch];
                    std::size_t n = std::min<std::size_t>(frames, ring.size());
                    for (std::size_t i = 0; i < n; ++i) {
                        mix[ch][i] += ring.front();
                        ring.pop_front();
                    }
                }
            }
        }
    }
    if (!is_clock) return;
    // Stereo balance: attenuate the opposite side (ch 0 = L, ch 1 = R).
    // ctx->bus stays valid: destroy_bus removes this callback before freeing.
    const float bal = ctx->bus->balance.load();
    if (bal != 0.0f && chans >= 2) {
        const float gl = bal > 0.0f ? 1.0f - bal : 1.0f;
        const float gr = bal < 0.0f ? 1.0f + bal : 1.0f;
        for (std::uint32_t i = 0; i < frames; ++i) {
            mix[0][i] *= gl;
            mix[1][i] *= gr;
        }
    }
    struct obs_source_audio out = {};
    for (std::size_t ch = 0; ch < chans; ++ch)
        out.data[ch] = reinterpret_cast<const std::uint8_t*>(mix[ch].data());
    out.frames = frames;
    out.format = AUDIO_FORMAT_FLOAT_PLANAR;
    out.samples_per_sec = ctx->self->mix_rate_;
    out.speakers = static_cast<enum speaker_layout>(chans);
    out.timestamp = audio->timestamp;
    obs_source_output_audio(ctx->bus->source, &out);
}

}  // namespace spectra::host
