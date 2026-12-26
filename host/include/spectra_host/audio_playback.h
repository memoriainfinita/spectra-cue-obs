// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <spectra_host/audio_clock.h>
#include <spectra_host/audio_reader.h>
#include <spectra_host/audio_source.h>
#include <spectra_host/cue_voice.h>
#include <spectra_host/playback.h>
#include <spectra_host/prefetch_pool.h>

namespace spectra::host {

// The playback contract over the clock instead of over a media source. Same
// eighteen members audio_cue already calls, so the cue does not learn anything
// new about how its sound is made.
//
// It registers itself with the clock and the pool, so it must not move once
// constructed.
class AudioPlayback : public Playback {
public:
    using SourceFactory = std::function<std::unique_ptr<AudioSource>(const std::string&)>;

    AudioPlayback(AudioClock& clock, PrefetchPool& pool, SourceFactory factory);
    ~AudioPlayback() override;
    AudioPlayback(const AudioPlayback&) = delete;
    AudioPlayback& operator=(const AudioPlayback&) = delete;

    bool create_for_bus(const std::string& name, const MediaSettings& settings,
                        std::function<void()> on_finished) override;
    void attach_send(SourceHandle bus, float trim) override;
    void set_master(float v) override;
    // A position assignment. There is no pause-seek-resume dance because there
    // is no demux thread whose EOF detector a mid-flight seek could trip.
    void apply_in_point() override;
    void arm_volume_fade(float from, float to, const spectra::Curve& c, spectra::Ms d) override;
    void fade_volume_to(float to, const spectra::Curve& c, spectra::Ms d) override;

    void stop() override;
    void pause() override;
    void resume() override;
    void seek(spectra::Ms t) override;
    void devamp() override;

    bool vamping() const override;
    int loops_done() const override;
    int loops_total() const override;
    int plays_done() const override;
    spectra::Ms region_consumed() const override;
    std::optional<spectra::Ms> media_time() const override;

    void update(spectra::Ms engine_now) override;

    // Where a dry ring is announced. Set by whoever owns the cue; unset, the
    // runs are still drained so they do not pile up.
    using FaultReporter = std::function<void(const UnderrunRun&)>;
    void set_fault_reporter(FaultReporter r) { on_fault_ = std::move(r); }

    // What the cue's reader had left in hand at its worst moment, reported once
    // when the cue stops. Zero events is a fact about one machine under one
    // load; the margin is what says anything about another. `measured` is false
    // for a cue that never depended on the disk -- a resident loop -- and there
    // the number would be meaningless rather than good.
    struct SlackReport {
        bool measured{false};
        std::size_t frames{0};
        std::uint64_t at_read{0};
        std::uint32_t rate{48000};
    };
    using SlackReporter = std::function<void(const SlackReport&)>;
    void set_slack_reporter(SlackReporter r) { on_slack_ = std::move(r); }

    // How much RAM a reader gets, from its region. Public so a test can assert
    // the sizing rule without building a cue: the rule is what decides whether
    // a loop's seam costs anything at all.
    static constexpr std::size_t kDefaultRingSeconds = 2;
    static constexpr std::size_t kMaxRingSeconds = 30;
    static std::size_t ring_capacity_for(const ReaderRegion& region, std::uint32_t rate);

    // Only a test reaches past the contract, to put the reader somewhere the
    // ring cannot serve without going through seek, which would re-prime it.
    AudioReader& reader_for_test() { return *reader_; }

private:
    void post(const VoiceCommand& cmd);
    void post_fade(VoiceCommand cmd, const spectra::Curve& curve, spectra::Ms d);
    void rebuild_at(std::uint32_t rate, std::size_t channels);

    AudioClock& clock_;
    PrefetchPool& pool_;
    SourceFactory factory_;

    std::unique_ptr<CueVoice> voice_;
    AudioReader* reader_{nullptr};
    SlackReporter on_slack_;
    ReaderRegion region_{};
    std::uint32_t rate_{48000};

    MediaSettings settings_;
    std::vector<RoutedSend> sends_;
    std::function<void()> on_finished_;
    FaultReporter on_fault_;
    bool finished_reported_{false};
    bool registered_{false};

    // The curves a posted fade points at. Four slots because a command sits in
    // the ring only until the next block, and nothing arms four fades inside
    // one.
    spectra::Curve curve_slots_[4];
    std::size_t next_curve_{0};
};

}   // namespace spectra::host
