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

    virtual void set_volume(SourceHandle, float linear) = 0;
    virtual void set_audio_mixers(SourceHandle, std::uint32_t track_mask) = 0;
    virtual void set_monitoring(SourceHandle, MonitoringType) = 0;

    virtual void pause_backing(SourceHandle) = 0;   // pause the underlying media
    virtual void resume_backing(SourceHandle) = 0;

    virtual std::optional<Ms> media_time(SourceHandle) = 0;              // current playhead
    virtual std::optional<Ms> probe_duration(const std::string& file) = 0;  // without playing
};

}  // namespace spectra::host
