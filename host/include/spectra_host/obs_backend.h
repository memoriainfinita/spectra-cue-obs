// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <spectra/clock.h>  // spectra::Ms
#include <spectra/curve.h>
#include <spectra_host/envelope.h>

namespace spectra::host {

using spectra::Ms;

// Opaque handle to a backend source. Null = no source.
struct SourceHandle {
    void* ptr{nullptr};
    explicit operator bool() const { return ptr != nullptr; }
    bool operator==(const SourceHandle& o) const { return ptr == o.ptr; }
};

enum class MonitoringType { none, monitor_only, monitor_and_output };

struct MediaSettings {
    std::string file;
    bool looping{false};       // true when play_count is infinite
    int play_count{1};         // 0 = infinite
    double rate{1.0};          // varispeed; pitch shifts with speed
    spectra::Ms start_ms{0};   // media in-point: start playback from here
    // Loop region and out-point, absolute file ms (spec 2026-07-21). The host
    // drives the loop by polling the media position when a region is effective.
    std::optional<spectra::Ms> loop_start_ms{};
    std::optional<spectra::Ms> loop_end_ms{};
    std::optional<spectra::Ms> out_ms{};
    int loop_count{0};   // finite loop-region repeats; 0 = infinite (spec 2026-07-23)
    std::vector<EnvPoint> volume_envelope;   // 0..1 gain multiplier over file ms
    std::vector<EnvPoint> pan_envelope;      // -1..+1 stereo balance over file ms
    // Auto fade-out before the natural end (spec 2026-07-26). duration 0 = none.
    // Anchor in file-time = out_ms if set, else natural_end_ms (probed file end).
    spectra::Ms fade_out_ms{0};
    spectra::Curve fade_out_curve{};
    std::optional<spectra::Ms> natural_end_ms{};
};

enum class Anchor {
    top_left, top_center, top_right,
    center_left, center, center_right,
    bottom_left, bottom_center, bottom_right
};
enum class FillMode { fit, fill, stretch };

// Projective 4-corner warp (corner-pin / keystone, spec 2026-07-24). Corners are
// normalized to [0,1] of the source frame; identity = the unit square (no warp).
struct CornerPin {
    struct Pt { double x{0.0}; double y{0.0}; };
    Pt tl{0.0, 0.0};
    Pt tr{1.0, 0.0};
    Pt br{1.0, 1.0};
    Pt bl{0.0, 1.0};
};

// Pure geometry for a visual cue. Defined here (not in geometry_params.h) so the
// backend seam never includes the core Cue type. x/y are an offset in canvas
// pixels from the anchor; scale multiplies on top of the fill mode.
struct GeometryParams {
    double x{0.0};
    double y{0.0};
    double scale{1.0};
    double rotation{0.0};   // degrees
    double opacity{1.0};    // 0..1
    Anchor anchor{Anchor::center};
    FillMode fill{FillMode::fit};
    CornerPin corners{};    // identity by default: no warp
};

// Outcome of an edit the caller is waiting on. The capability maps each to one
// word of the fixed error vocabulary.
enum class ObsEdit { ok, no_such_scene, no_such_source, name_taken, unknown_kind };

struct ObsHotkeyInfo {
    std::string name;         // stable registration name (obs_hotkey_get_name)
    std::string description;  // human-readable (obs_hotkey_get_description)
};
struct ObsEnvironment {
    std::vector<std::string> scenes;
    std::string program_scene;   // which of them is live
    std::map<std::string, std::vector<std::string>> scene_sources;
    std::vector<std::string> audio_sources;
    std::map<std::string, std::vector<std::string>> source_filters;
    std::vector<ObsHotkeyInfo> hotkeys;
};

// Everything the media cue-types need from OBS. The real impl calls libobs;
// the fake records calls and simulates media time / end for tests.
class ObsBackend {
public:
    virtual ~ObsBackend() = default;

    // on_ended fires when the media reaches its natural end (may be called
    // from any thread). Returns a null handle on failure.
    virtual SourceHandle create_media_source(const std::string& name,
                                             const MediaSettings& settings,
                                             std::function<void()> on_ended) = 0;
    virtual void release_source(SourceHandle) = 0;

    virtual void set_output_channel(int channel, SourceHandle) = 0;  // null clears the channel
    virtual void media_restart(SourceHandle) = 0;
    // Seek a media source to an absolute time (media in-point).
    // Only safe on a paused source: the demux thread honors a paused seek without
    // running its EOF detector, which a mid-flight seek can trip.
    virtual void seek_media(SourceHandle, spectra::Ms) = 0;

    virtual void set_volume(SourceHandle, float linear) = 0;
    virtual void set_audio_mixers(SourceHandle, std::uint32_t track_mask) = 0;
    virtual void set_monitoring(SourceHandle, MonitoringType) = 0;

    virtual void pause_backing(SourceHandle) = 0;   // pause the underlying media
    virtual void resume_backing(SourceHandle) = 0;

    virtual std::optional<Ms> media_time(SourceHandle) = 0;              // current playhead
    virtual std::optional<Ms> probe_duration(const std::string& file) = 0;  // without playing

    // Visual cue-types. The backend wraps the source in a private scene + item
    // + color_filter_v2 for geometry/opacity; the handle stays the inner source.
    // Ordering: set_geometry BEFORE set_output_channel (the wrapper must exist
    // when the channel is assigned).
    virtual SourceHandle create_image_source(const std::string& name, const std::string& file) = 0;
    virtual void set_geometry(SourceHandle, const GeometryParams&) = 0;
    virtual void set_opacity(SourceHandle, double) = 0;
    // Projective 4-corner warp (spec 2026-07-24). Lazily creates the shader
    // filter; identity corners disable it. Runs on the engine thread, like
    // set_geometry. NOT applied inside set_geometry.
    virtual void set_corner_pin(SourceHandle, const CornerPin&) = 0;

    // Bus seam (PoC-validated): a bus is a public audio source in a
    // pool channel; members are private sources whose audio reaches the bus via
    // capture callbacks. on_level fires when the bus's native volume or mute
    // changes (any thread; also fires synchronously for programmatic changes).
    virtual SourceHandle create_bus(const std::string& name,
                                    std::function<void(float volume, bool mute)> on_level) = 0;
    virtual void destroy_bus(SourceHandle) = 0;
    // Attach: active child + audio capture + silence the direct path
    // (audio_mixers 0, monitoring none). Detach reverses it.
    virtual void attach_to_bus(SourceHandle bus, SourceHandle member) = 0;
    virtual void detach_from_bus(SourceHandle bus, SourceHandle member) = 0;
    // Per-(bus,member) send trim inside that bus's mix (multi-bus, spec 2026-07-13).
    // The same member can be attached to several buses; each send reads its own gain.
    virtual void set_send_gain(SourceHandle bus, SourceHandle member, float gain) = 0;
    // The member's master volume (shared across all its sends). Fades ramp this.
    virtual void set_source_master(SourceHandle member, float gain) = 0;
    // Per-source stereo balance -1..+1 (0 centered), applied to the cue's member
    // in the bus mix (spec 2026-07-27). Positive pans right (attenuates left).
    virtual void set_source_balance(SourceHandle member, float pan) = 0;
    // Native bus state, for the mirror and for save/restore.
    virtual float bus_volume(SourceHandle) = 0;
    virtual void set_bus_volume(SourceHandle, float linear) = 0;
    virtual bool bus_mute(SourceHandle) = 0;
    virtual void set_bus_mute(SourceHandle, bool) = 0;
    // Stereo balance -1..+1 (0 centered), applied inside the bus mix:
    // positive attenuates the left channel, negative the right.
    virtual float bus_balance(SourceHandle) = 0;
    virtual void set_bus_balance(SourceHandle, float) = 0;
    virtual std::uint32_t audio_mixers(SourceHandle) = 0;    // read-back at save
    virtual MonitoringType monitoring(SourceHandle) = 0;     // read-back at save
    // Renaming a bus must rename its mixer entry (the source name is set at creation).
    virtual void set_source_name(SourceHandle, const std::string& name) = 0;

    // --- OBS environment control (obs cue-type, spec 2026-07-23) ---
    // Queries build the inspector's dropdowns; setters run the cue's action.
    // The real backend marshals setters to the OBS UI thread; the fake runs
    // them inline. scene_sources / source_filters are flattened recursively
    // through groups and EXCLUDE spectra's own internal scenes/sources/buses.
    //
    // cue_id: who asked, carried only so a failure can be reported against the
    // right row. The action runs on the UI thread after the cue instance is
    // gone, so it cannot come back through the instance's callbacks. Empty =
    // nobody in particular (a plugin through the obs capability), which is what
    // Engine::report_error already means by an empty cue id. The two setters
    // that cannot fail do not take it.
    virtual ObsEnvironment enumerate_environment() = 0;
    virtual void set_program_scene(const std::string& scene, const std::string& cue_id) = 0;
    // scene empty = the current program scene, resolved at fire time.
    virtual void set_source_visible(const std::string& scene, const std::string& source,
                                    bool visible, const std::string& cue_id) = 0;
    virtual void set_muted(const std::string& source, bool muted,
                           const std::string& cue_id) = 0;
    virtual void set_filter_enabled(const std::string& source, const std::string& filter,
                                    bool enabled, const std::string& cue_id) = 0;
    // No-op + report if studio mode is inactive; uses the active transition.
    virtual void trigger_transition(const std::string& preview_scene,
                                    const std::string& cue_id) = 0;
    virtual void set_recording(bool active) = 0;   // idempotent
    virtual void set_streaming(bool active) = 0;    // idempotent
    // By stable registration name.
    virtual void trigger_hotkey(const std::string& hotkey_name, const std::string& cue_id) = 0;

    // --- Source lifecycle, for the obs capability only ---
    // No cue-type reaches these: they answer their caller instead of reporting
    // to a row, which is why they return a result and take no cue id. They run
    // on the calling thread, like enumerate_environment, because the caller
    // needs the answer; the setters above have nothing to answer and are queued.
    // settings crosses as JSON text so this seam keeps its own vocabulary; the
    // real backend hands it to obs_data_create_from_json.
    virtual ObsEdit create_source(const std::string& scene, const std::string& name,
                                  const std::string& kind, const std::string& settings_json,
                                  bool visible) = 0;
    virtual ObsEdit remove_source(const std::string& name) = 0;
    virtual ObsEdit set_source_settings(const std::string& name,
                                        const std::string& settings_json) = 0;
    virtual ObsEdit set_source_monitoring(const std::string& source, MonitoringType) = 0;
    virtual ObsEdit restart_media(const std::string& source) = 0;
    virtual std::vector<std::string> source_kinds() = 0;
    // Where OBS wrote the last finished recording. Empty until there is one:
    // a caller that just stopped one polls this, because the file is finished
    // after the stop returns.
    virtual std::string last_recording() = 0;

    // Where a failure of the setters above goes. Set once at startup; unset
    // means the OBS log is still the only destination.
    virtual void set_error_reporter(
        std::function<void(const std::string& cue_id, const std::string& message)>) = 0;
};

}  // namespace spectra::host
