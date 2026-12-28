// SPDX-License-Identifier: GPL-3.0
#pragma once
// This header is plugin-only (never in the test target), so unlike the seam it
// MAY include libobs directly — the bus mix needs obs_source_t, audio_data,
// calldata_t and MAX_AUDIO_CHANNELS for real.
#include <obs.h>
#include <media-io/audio-io.h>

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include <spectra_host/derivation_tap.h>
#include <obs_source_sink.h>
#include <spectra_host/audio_clock.h>
#include <spectra_host/prefetch_pool.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

// Registers the "spectra_bus" source type (OBS_SOURCE_AUDIO input). Call once
// from obs_module_load, before any bus is created.
void register_bus_source();
void register_cornerpin_filter();

// The only libobs-touching component. Mechanisms validated in the PoC
// (docs/archive/poc-resultados.md): ffmpeg_source on an output channel, volume ramp,
// audio mixers + monitoring, media_ended signal; private-scene geometry +
// color_filter_v2 opacity for the visual cue-types.
class RealObsBackend : public ObsBackend {
public:
    ~RealObsBackend() override;
    SourceHandle create_media_source(const std::string& name, const MediaSettings&,
                                     std::function<void()> on_ended) override;
    SourceHandle create_image_source(const std::string& name, const std::string& file) override;
    void release_source(SourceHandle) override;
    void set_output_channel(int channel, SourceHandle) override;
    void media_restart(SourceHandle) override;
    void seek_media(SourceHandle, spectra::Ms) override;
    void set_volume(SourceHandle, float) override;
    void set_audio_mixers(SourceHandle, std::uint32_t) override;
    void set_monitoring(SourceHandle, MonitoringType) override;
    void pause_backing(SourceHandle) override;
    void resume_backing(SourceHandle) override;
    std::optional<Ms> media_time(SourceHandle) override;
    std::optional<Ms> probe_duration(const std::string& file) override;
    void set_geometry(SourceHandle, const GeometryParams&) override;
    void set_opacity(SourceHandle, double) override;
    void set_corner_pin(SourceHandle, const CornerPin&) override;
    SourceHandle create_bus(const std::string& name,
                            std::function<void(float, bool)> on_level) override;
    void destroy_bus(SourceHandle) override;
    void attach_to_bus(SourceHandle bus, SourceHandle member) override;
    void detach_from_bus(SourceHandle bus, SourceHandle member) override;
    void set_send_gain(SourceHandle bus, SourceHandle member, float gain) override;
    void set_source_master(SourceHandle member, float gain) override;
    void set_source_balance(SourceHandle member, float pan) override;
    float bus_volume(SourceHandle) override;
    void set_bus_volume(SourceHandle, float) override;
    bool bus_mute(SourceHandle) override;
    void set_bus_mute(SourceHandle, bool) override;
    float bus_balance(SourceHandle) override;
    void set_bus_balance(SourceHandle, float) override;
    std::uint32_t audio_mixers(SourceHandle) override;
    MonitoringType monitoring(SourceHandle) override;
    void set_source_name(SourceHandle, const std::string&) override;

    // OBS environment control (obs cue-type). Queries run inline (any-thread,
    // ref-counted); setters marshal to the OBS UI thread via obs_queue_task.
    ObsEnvironment enumerate_environment() override;
    void set_program_scene(const std::string& scene, const std::string& cue_id) override;
    void set_source_visible(const std::string& scene, const std::string& source, bool visible,
                            const std::string& cue_id) override;
    void set_muted(const std::string& source, bool muted, const std::string& cue_id) override;
    void set_filter_enabled(const std::string& source, const std::string& filter, bool enabled,
                            const std::string& cue_id) override;
    void trigger_transition(const std::string& preview_scene, const std::string& cue_id) override;
    void set_recording(bool active) override;
    void set_streaming(bool active) override;
    void trigger_hotkey(const std::string& hotkey_name, const std::string& cue_id) override;
    // Source lifecycle (obs capability). Inline on the calling thread: the
    // caller waits for the answer, and libobs source creation and scene-item
    // insertion are already done off the UI thread here (create_bus, the
    // visual wrappers).
    ObsEdit create_source(const std::string& scene, const std::string& name,
                          const std::string& kind, const std::string& settings_json,
                          bool visible) override;
    ObsEdit remove_source(const std::string& name) override;
    ObsEdit set_source_settings(const std::string& name,
                                const std::string& settings_json) override;
    ObsEdit set_source_monitoring(const std::string& source, MonitoringType) override;
    ObsEdit restart_media(const std::string& source) override;
    std::vector<std::string> source_kinds() override;
    std::string last_recording() override;
    void set_error_reporter(
        std::function<void(const std::string&, const std::string&)> fn) override {
        error_reporter_ = std::move(fn);
    }

private:
    // Called from the OBS UI thread: logs, and hands the message to whoever is
    // listening (plugin_main posts it to the engine, which emits cue_error).
    void report_obs_error(const std::string& cue_id, const std::string& message) const;
    std::function<void(const std::string&, const std::string&)> error_reporter_;

    // inner source -> its private-scene wrapper (scene owns the item; the filter
    // lives on the inner source's filter list).
    struct Visual { obs_scene* scene{nullptr}; obs_scene_item* item{nullptr};
                    obs_source* filter{nullptr}; obs_source* warp{nullptr}; };
    std::map<obs_source*, Visual> visuals_;
    struct Probed { std::string stamp; Ms duration; };
    std::map<std::string, Probed> probe_cache_;  // by file; spec: snapshot must not re-probe

    struct Member {
        obs_source* source{nullptr};
        // Where the member's gain and pan are applied before the block is handed
        // to the clock. Grown on first use, never per callback.
        std::vector<float> scaled[MAX_AUDIO_CHANNELS];
    };
    struct BusState {
        obs_source* source{nullptr};
        // Where the clock writes this bus' mix on its way to libobs.
        std::unique_ptr<ObsSourceSink> sink;
        std::function<void(float, bool)> on_level;
        std::vector<std::unique_ptr<Member>> members;
        std::atomic<float> balance{0.0f};   // read by the sink on the clock thread
        // Instrumentation the audio suite measures from, gated by SPECTRA_DERIVE.
        // Unset, no file is opened and the mix path is unchanged. Written by the
        // sink, on the clock thread, one file per bus.
        std::unique_ptr<DerivationTap> tap;
    };
    struct CaptureCtx { RealObsBackend* self; BusState* bus; Member* member; std::atomic<float> gain{1.0f}; };

    // The door audio decoded by libobs comes in through: gain and pan, then
    // straight to the clock, which mixes it with the cues' own voices.
    static void on_member_audio(void* param, obs_source_t* source,
                                const struct audio_data* audio, bool muted);
    static void on_bus_volume(void* data, calldata_t* cd);
    static void on_bus_mute(void* data, calldata_t* cd);
    BusState* bus_state(SourceHandle h);

    std::mutex bus_mx_;                 // guards buses_/members (engine vs. audio threads)
    std::map<obs_source*, std::unique_ptr<BusState>> buses_;
    std::map<std::pair<obs_source*, obs_source*>, std::unique_ptr<CaptureCtx>> capture_ctx_;  // (member,bus) -> ctx
    std::size_t mix_channels_{2};
    std::uint32_t mix_rate_{48000};

    // The clock lives with the buses it feeds, and starts with the first one.
    AudioClock clock_{48000, 2};
    PrefetchPool prefetch_;
    // The engine thread starts it with the first bus and the Qt thread stops it
    // when OBS exits, so both states live under a lock.
    std::mutex audio_engine_mx_;
    bool clock_started_{false};
    bool audio_closed_{false};

public:
    // What a cue needs to build an AudioPlayback. Handed out rather than owned
    // elsewhere, because the buses these register against live here.
    AudioClock& audio_clock() { return clock_; }
    PrefetchPool& prefetch_pool() { return prefetch_; }
    void start_audio_engine();
    // For good: a bus created afterwards does not start it again. After it, no
    // block reaches libobs.
    void close_audio_engine();
};

}  // namespace spectra::host
