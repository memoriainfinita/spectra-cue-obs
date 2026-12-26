// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <optional>
#include <string>

#include <spectra/clock.h>
#include <spectra/curve.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

struct MediaSettings;

// What an audio cue asks of whatever is playing it. Exactly the members
// audio_cue.cpp calls, so a second implementation can take over the audio path
// without video changing at all.
//
// `create` is deliberately absent. It is the channel-pool path, which only
// video uses: audio_cue constructs its playback with no pool and only ever
// calls create_for_bus, so an interface holding create would force an
// implementation to carry a member that could only ever fail.
class Playback {
public:
    virtual ~Playback() = default;

    virtual bool create_for_bus(const std::string& name, const MediaSettings& settings,
                                std::function<void()> on_finished) = 0;
    virtual void attach_send(SourceHandle bus, float trim) = 0;
    virtual void set_master(float v) = 0;
    virtual void apply_in_point() = 0;
    virtual void arm_volume_fade(float from, float to, const spectra::Curve& c,
                                 spectra::Ms d) = 0;
    // From whatever level is sounding, which mid-fade is neither of its ends.
    // Only the implementation knows it, so the caller does not pass it.
    virtual void fade_volume_to(float to, const spectra::Curve& c, spectra::Ms d) = 0;

    virtual void stop() = 0;
    virtual void pause() = 0;
    virtual void resume() = 0;
    virtual void seek(spectra::Ms t) = 0;
    virtual void devamp() = 0;

    virtual bool vamping() const = 0;
    virtual int loops_done() const = 0;
    virtual int loops_total() const = 0;
    virtual int plays_done() const = 0;
    virtual spectra::Ms region_consumed() const = 0;
    virtual std::optional<spectra::Ms> media_time() const = 0;

    virtual void update(spectra::Ms engine_now) = 0;
};

}   // namespace spectra::host
