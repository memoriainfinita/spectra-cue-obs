// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include <spectra/clock.h>  // spectra::Ms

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
    double rate{1.0};          // 0.03..33
    bool preserve_pitch{true};
    spectra::Ms start_ms{0};   // media in-point: start playback from here (spec 3c-3b)
    // Loop region and out-point, absolute file ms (spec 2026-07-21). The host
    // drives the loop by polling the media position when a region is effective.
    std::optional<spectra::Ms> loop_start_ms{};
    std::optional<spectra::Ms> loop_end_ms{};
    std::optional<spectra::Ms> out_ms{};
};

enum class Anchor {
    top_left, top_center, top_right,
    center_left, center, center_right,
    bottom_left, bottom_center, bottom_right
};
enum class FillMode { fit, fill, stretch };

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
    // Seek a media source to an absolute time (media in-point, spec 3c-3b).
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

    // Bus seam (spec 3b §A, PoC-validated): a bus is a public audio source in a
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
};

}  // namespace spectra::host
