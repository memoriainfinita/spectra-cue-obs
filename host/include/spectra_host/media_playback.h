// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <spectra_host/playback.h>
#include <spectra_host/channel_pool.h>
#include <spectra_host/envelope.h>
#include <spectra_host/fadeout.h>
#include <spectra_host/fade_ramp.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

// Effective duration from a probed base and rate, minus the media in-point,
// times the play count. play_count 0 = infinite loop (unknown duration) -> nullopt.
// An in-point at/past the end also yields nullopt (no usable window, never zero).
// media_out (absolute file position) trims the base before the in-point is
// subtracted; it never extends past the file. Empty = play to the file end.
std::optional<spectra::Ms> effective_media_duration(std::optional<spectra::Ms> base,
                                                    double rate, int play_count,
                                                    spectra::Ms media_in,
                                                    std::optional<spectra::Ms> media_out = std::nullopt);

// Finite duration when a finite loop_count repeats an explicit loop region under
// an infinite play_count: the plain window (out - in) plus (loop_count - 1) extra
// region passes, scaled by rate. Falls back to effective_media_duration when there
// is no such finite region loop.
std::optional<spectra::Ms> finite_loop_duration(
    std::optional<spectra::Ms> base, double rate, int play_count, int loop_count,
    spectra::Ms media_in, std::optional<spectra::Ms> media_out,
    std::optional<spectra::Ms> loop_start, std::optional<spectra::Ms> loop_end);

// The instrument of the polled loop. Audio left this path with the engine's own
// clock; video is what still loops by polling media_time and seeking, and this
// is what was used to diagnose it. Opens nothing unless SPECTRA_LOOP_DEBUG names
// a file, so every build that does not set it behaves and performs as if it were
// not here.
inline std::FILE* loop_debug_file() {
    static std::FILE* f = [] {
        const char* p = std::getenv("SPECTRA_LOOP_DEBUG");
        return (p && *p) ? std::fopen(p, "a") : nullptr;
    }();
    return f;
}

// Channel + media-source lifecycle + volume (with fade). Video cue instances run
// on this; audio cues get their own reader and clock from the factory the plugin
// hands the cue type, and only fall back here when built without one. Start is
// split in two so a video instance can inject set_geometry between source
// creation and channel assignment (ordering contract in the geometry seam):
// call create(), then set geometry on handle(), then attach_to_channel().
class MediaPlayback : public Playback {
public:
    MediaPlayback(ObsBackend& obs, ChannelPool& pool) : obs_(obs), pool_(&pool) {}
    explicit MediaPlayback(ObsBackend& obs) : obs_(obs) {}   // bus mode only, no channel
    ~MediaPlayback() override { stop(); }
    MediaPlayback(const MediaPlayback&) = delete;
    MediaPlayback& operator=(const MediaPlayback&) = delete;

    // on_finished fires once at the true end of the cue (after all passes). The
    // host drives the loop from the media_ended signal; only a native infinite
    // loop with no in-point (settings.looping) leaves the loop to ffmpeg.
    bool create(const std::string& name, const MediaSettings& settings,
                std::function<void()> on_finished);
    // Bus mode: the source is a private bus member, no channel.
    bool create_for_bus(const std::string& name, const MediaSettings& settings,
                        std::function<void()> on_finished) override;
    // Bus mode: attach this member to one send bus with its trim. Call once per send.
    void attach_send(SourceHandle bus, float trim) override {
        if (!handle_ || !bus) return;
        buses_.push_back(bus);
        obs_.attach_to_bus(bus, handle_);
        obs_.set_send_gain(bus, handle_, trim);
    }
    // Master volume of the member (multiplies every send). Fades ramp this.
    void set_master(float v) override {
        if (!handle_) return;
        obs_.set_source_master(handle_, v);
        last_volume_ = v;
    }
    SourceHandle handle() const { return handle_; }
    int plays_done() const override { return plays_done_; }
    bool vamping() const override { return vamping_; }
    // Last auto fade-out multiplier computed in update() (1.0 = not fading).
    // Video reads it to couple opacity with the fade-out.
    double fadeout_factor() const { return last_fadeout_factor_; }
    Ms region_consumed() const override { return region_consumed_; }
    // Loop/play counting for a surface. total 0 = infinite; 1 = single play.
    int loops_total() const override { return play_count_ != 0 ? play_count_ : (finite_loop_ ? loop_count_ : 0); }
    int loops_done() const override { return play_count_ != 0 ? plays_done_ : region_reps_; }
    void attach_to_channel() { if (handle_ && channel_ >= 0) obs_.set_output_channel(channel_, handle_); }
    // Apply the media in-point (after attach): pause the backing media (this opens
    // the file synchronously), seek while paused (the demux thread honors a paused
    // seek without running its EOF detector, which a mid-flight seek can trip and
    // reap the cue), then resume playback from the in-point. No sound from 0 is
    // ever produced. No-op at 0.
    void apply_in_point() override {
        if (!handle_ || start_ms_ <= spectra::Ms{0}) return;
        obs_.pause_backing(handle_);
        obs_.seek_media(handle_, start_ms_);
        obs_.resume_backing(handle_);
    }

    // Reposition to playback time t (0 = first audible frame). Reuses the
    // in-point gate: pause the backing media so the demux thread honors the
    // seek without its EOF detector tripping, seek, then resume unless the
    // instance was already paused. t is offset by the in-point to land on the
    // real file position, consistent with apply_in_point.
    void seek(spectra::Ms t) override {
        if (!handle_) return;
        // Landing past the loop end is an implicit devamp: the seek asked for a
        // point in the tail, so do not yank playback back into the region.
        if (vamping_ && t + start_ms_ >= loop_end_) vamping_ = false;
        bool was_paused = paused_;
        obs_.pause_backing(handle_);
        obs_.seek_media(handle_, t + start_ms_);
        if (!was_paused) obs_.resume_backing(handle_);
    }

    // Leave the loop: playback continues past loop_end into the tail, which
    // ends at the out-point. No-op when not vamping.
    void devamp() override { vamping_ = false; }

    void stop() override;
    void pause() override { paused_ = true; if (handle_) obs_.pause_backing(handle_); }
    void resume() override { paused_ = false; vol_.reseat(); if (handle_) obs_.resume_backing(handle_); }

    void set_volume(float v) {
        if (!handle_) return;
        if (!buses_.empty()) obs_.set_source_master(handle_, v); else obs_.set_volume(handle_, v);
        last_volume_ = v;
    }
    void arm_volume_fade(float from, float to, const spectra::Curve& c, spectra::Ms d) override {
        vol_.arm(from, to, c, d);
    }
    void fade_volume_to(float to, const spectra::Curve& c, spectra::Ms d) override {
        vol_.arm(last_volume_, to, c, d);
    }
    // The position to publish (progress bar, media_pos). While a loop jump is
    // in flight the backend still reports the pre-jump position, but the pass
    // it closed is already in region_consumed_: adding the two counts the
    // region twice, which is a ~20 point spike on the bar for as long as the
    // seek takes to land. Report where the jump is headed, which is what
    // loops_done already says in that same window. The loop and out-point logic
    // in update() reads the backend directly and is unaffected.
    std::optional<spectra::Ms> media_time() const override {
        if (!handle_) return std::nullopt;
        if (vamping_ && !region_armed_) return loop_start_;
        if (!pass_armed_) return start_ms_;      // same, between two plays
        return obs_.media_time(handle_);
    }

    // Advance the volume fade on the engine clock; no-op while paused.
    void update(spectra::Ms engine_now) override {
        // Process media passes that ended since the last tick. The media_ended
        // signal (OBS thread) only bumped pending_ends_; all source control stays
        // on this (engine) thread. Reseat to the in-point between passes.
        for (int n = pending_ends_.exchange(0); n > 0 && handle_ && !done_; --n) {
            dbg("media_ended", n);
            // The file ran out before the jump back from the out-point landed:
            // that pass is already counted.
            if (!pass_armed_) {
                pass_armed_ = true;
                obs_.media_restart(handle_);
                apply_in_point();
                continue;
            }
            ++plays_done_;
            bool finite_done = play_count_ != 0 && plays_done_ >= play_count_;
            // A region cue that has been devamped ends when its tail hits the
            // file end; a plain infinite loop (no region) keeps restarting.
            bool devamped_end = play_count_ == 0 && has_region_ && !vamping_;
            // A finite region whose loop_end sits at the file end loops via the
            // ended signal, not the position poll: count the pass here too.
            bool region_eof = finite_loop_ && vamping_;
            if (region_eof) ++region_reps_;
            bool region_eof_done = region_eof && region_reps_ >= loop_count_;
            if (finite_done || devamped_end || region_eof_done) {
                dbg("end:finish", finite_done ? 1 : devamped_end ? 2 : 3);
                done_ = true;
                if (on_finished_) on_finished_();
            } else {
                dbg("end:restart", region_eof ? 1 : 0);
                if (region_eof) region_consumed_ += within_file(loop_end_) - loop_start_;
                obs_.media_restart(handle_);
                apply_in_point();
                dbg("end:restarted");
            }
        }
        if (paused_ || !handle_) return;
        // Position-driven loop and out-point. media_time is file-time. OBS
        // applies seeks on the media thread, so after the jump back the polled
        // position stays past loop_end for a few ticks: a crossing only counts
        // while armed, and re-arming needs a poll from inside the region.
        if (auto t = obs_.media_time(handle_)) {
            if (*t < loop_end_) {
                if (dbg_stale_) { dbg("stale:end", dbg_stale_); dbg_stale_ = 0; }
                region_armed_ = true;
            }
            // Polled past loop_end with the detector disarmed: the crossing is
            // being ignored on this tick. One line when the run starts, one
            // when it ends with the tick count -- a run that never ends is the
            // lost seek that would fall through to the region_eof path.
            if (vamping_ && *t >= loop_end_ && !region_armed_ && ++dbg_stale_ == 1)
                dbg("stale:begin");
            if (vamping_ && *t >= loop_end_ && region_armed_) {
                dbg("crossing");
                region_armed_ = false;
                if (finite_loop_) {
                    ++region_reps_;
                    if (region_reps_ >= loop_count_) {
                        vamping_ = false;                        // auto-devamp: into the tail
                        dbg("auto_devamp");
                    } else {
                        region_consumed_ += loop_end_ - loop_start_;
                        seek_file(loop_start_);
                        rearm_if_landed();
                    }
                } else {
                    seek_file(loop_start_);                      // infinite region, unchanged
                    rearm_if_landed();
                }
            } else if (out_ && play_count_ != 0 && *t < *out_) {
                pass_armed_ = true;
            } else if (!vamping_ && out_ && *t >= *out_ && !done_ && play_count_ != 0 &&
                       plays_done_ < play_count_ - 1) {
                // Plays left: back to the in-point. Counted once per crossing,
                // since the position stays past the out until the seek lands.
                if (pass_armed_) {
                    pass_armed_ = false;
                    ++plays_done_;
                    seek_file(start_ms_);
                }
            } else if (!vamping_ && out_ && *t >= *out_ && !done_ && pass_armed_) {
                // Reached the out-point. The engine hard-stop that used to fire
                // here is gone, so this is now the only mechanism that ends ANY
                // media cue with an out before the file end -- not just the
                // devamped tail. Guarded by done_ against a later media_ended.
                dbg("out_point");
                done_ = true;
                if (on_finished_) on_finished_();
            }
        }
        // Base volume = the fade output while a fade runs, else the last set
        // master. The envelope (file-time) multiplies it each tick, so with no
        // fade the gain still tracks the moving position. last_volume_ holds the
        // BASE (pre-envelope), which is what a later fade_to ramps from.
        // fadeTick is sampled BEFORE advance(): advance() clears active_ on the
        // finishing tick, and that tick must still write the fade's final value.
        double fo = compute_fadeout_factor();
        last_fadeout_factor_ = fo;
        bool below = fo < 1.0;
        bool fadeTick = vol_.active();
        double base = last_volume_;
        if (fadeTick) { base = vol_.advance(engine_now); last_volume_ = base; }
        // Pan automation is absolute (no base) and independent of the volume
        // write-skip below: apply it here so a pan-only cue still pans even when
        // the volume path early-returns. Only polls media_time when a lane exists.
        if (!pan_envelope_.empty()) {
            double bal = envelope_interp(pan_envelope_, obs_.media_time(handle_).value_or(Ms{0}));
            bal = bal < -1.0 ? -1.0 : bal > 1.0 ? 1.0 : bal;
            if (bal != last_balance_) {
                obs_.set_source_balance(handle_, static_cast<float>(bal));
                last_balance_ = bal;
            }
        }
        // Skip the write only when nothing shapes the gain: no fade, no envelope,
        // not fading out, and not the tick that returns to full after a seek back.
        if (!fadeTick && envelope_.empty() && !below && !was_fading_out_) return;
        was_fading_out_ = below;
        double g = base;
        if (!envelope_.empty())
            g = base * envelope_gain(envelope_, obs_.media_time(handle_).value_or(Ms{0}));
        g *= fo;
        if (!buses_.empty()) obs_.set_source_master(handle_, static_cast<float>(g));
        else obs_.set_volume(handle_, static_cast<float>(g));
    }

private:
    ObsBackend& obs_;
    ChannelPool* pool_{nullptr};
    int channel_{-1};
    SourceHandle handle_{};
    std::vector<SourceHandle> buses_;   // send buses this member is attached to
    Ms start_ms_{0};   // media in-point, applied once after activation
    bool paused_{false};
    double last_volume_{1.0};
    FadeRamp vol_;
    int play_count_{1};       // 0 = infinite; drives the host loop
    int plays_done_{0};
    bool done_{false};        // true once on_finished_ fired (guards extra passes)
    Ms loop_start_{0};
    Ms loop_end_{0};
    bool has_region_{false};  // an effective loop region: vamp until devamped
    bool vamping_{false};
    std::optional<Ms> out_{}; // out-point; ends the cue when the tail reaches it
    int loop_count_{0};       // finite region repeats; 0 = infinite
    int region_reps_{0};      // region passes completed (loop_end crossings)
    bool region_armed_{true}; // crossing detector armed (last poll was in-region)
    bool pass_armed_{true};   // same, for the out-point between counted plays
    Ms region_consumed_{0};   // file-time of the closed region passes (monotonic progress)
    bool finite_loop_{false}; // an explicit region with a finite loop_count
    std::vector<EnvPoint> envelope_;   // volume automation over file ms (empty = none)
    std::vector<EnvPoint> pan_envelope_;   // pan automation over file ms (empty = none)
    double last_balance_{2.0};             // out-of-range sentinel: first write always differs
    double rate_{1.0};                 // varispeed; sizes the fade-out window in file-time
    Ms fade_out_ms_{0};                // auto fade-out duration (wall-clock); 0 = none
    spectra::Curve fade_out_curve_{};
    std::optional<Ms> natural_end_{};  // probed end of the file
    double last_fadeout_factor_{1.0};
    bool was_fading_out_{false};

    // Derive the loop region from the settings (absolute file ms). Defaults:
    // start = in-point, end = out (or 0 if none). Clamp into [in, out], and an
    // inverted region (end <= start) disables looping. A region is effective
    // only for an infinite loop (play_count 0); a finite count never vamps.
    void setup_region(const MediaSettings& s) {
        out_ = s.out_ms;
        loop_start_ = s.loop_start_ms.value_or(start_ms_);
        loop_end_ = s.loop_end_ms.value_or(out_.value_or(Ms{0}));
        if (loop_start_ < start_ms_) loop_start_ = start_ms_;
        if (out_ && loop_end_ > *out_) loop_end_ = *out_;
        has_region_ = s.play_count == 0 && loop_end_ > loop_start_;
        vamping_ = has_region_;
        loop_count_ = s.loop_count;
        finite_loop_ = has_region_ && s.loop_count >= 1;
    }

    // A point past the end of the file is the end of the file.
    Ms within_file(Ms t) const { return natural_end_ && *natural_end_ < t ? *natural_end_ : t; }

    // Auto fade-out factor at the current position (1.0 when not applicable).
    // Active only while heading to the true end: single/last finite pass, or a
    // devamped region tail. Anchor = out_ or the probed file end, the first.
    double compute_fadeout_factor() {
        if (fade_out_ms_ <= Ms{0}) return 1.0;
        std::optional<Ms> anchor = out_ ? within_file(*out_) : natural_end_;
        if (!anchor) return 1.0;
        bool last_finite = play_count_ != 0 && plays_done_ == play_count_ - 1;
        bool devamped_region = play_count_ == 0 && has_region_ && !vamping_;
        if (!last_finite && !devamped_region) return 1.0;
        auto pos = obs_.media_time(handle_);
        if (!pos) return 1.0;
        long long window = static_cast<long long>(
            static_cast<double>(fade_out_ms_.count()) * rate_);
        long long remaining = (*anchor - *pos).count();
        return fadeout_gain(remaining, window, fade_out_curve_);
    }

    // One line per interesting transition. Polls media_time, which is a getter
    // on every backend, so the log cannot move the thing it is measuring. extra
    // carries whatever the call site knows that the members do not (a position
    // read before a seek, a tick count).
    void dbg(const char* tag, long long extra = -1) {
        std::FILE* f = loop_debug_file();
        if (!f) return;
        static const auto t0 = std::chrono::steady_clock::now();
        auto wall = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - t0).count();
        auto t = handle_ ? obs_.media_time(handle_) : std::nullopt;
        std::fprintf(f,
                     "%8lld %-14s pos=%7lld reps=%d/%d plays=%d/%d vamp=%d armed=%d "
                     "done=%d in=%lld ls=%lld le=%lld out=%lld extra=%lld\n",
                     static_cast<long long>(wall), tag,
                     t ? static_cast<long long>(t->count()) : -1,
                     region_reps_, loop_count_, plays_done_, play_count_,
                     static_cast<int>(vamping_), static_cast<int>(region_armed_),
                     static_cast<int>(done_), static_cast<long long>(start_ms_.count()),
                     static_cast<long long>(loop_start_.count()),
                     static_cast<long long>(loop_end_.count()),
                     out_ ? static_cast<long long>(out_->count()) : -1, extra);
        std::fflush(f);
    }
    int dbg_stale_{0};   // consecutive ticks polled past loop_end while disarmed

    // After a loop jump, re-arm only if the backend already reports a position
    // inside the region (a synchronous seek); an in-flight seek stays disarmed
    // until a later poll lands inside.
    void rearm_if_landed() {
        if (auto t = obs_.media_time(handle_)) region_armed_ = *t < loop_end_;
    }

    // Reposition to an absolute file position (not offset by the in-point, so
    // it cannot use seek()). Same gate as apply_in_point: the demux thread only
    // honors a seek while the backing media is paused.
    void seek_file(Ms file_pos) {
        if (!handle_) return;
        bool was_paused = paused_;
        auto before = obs_.media_time(handle_);
        obs_.pause_backing(handle_);
        obs_.seek_media(handle_, file_pos);
        if (!was_paused) obs_.resume_backing(handle_);
        // The three backend calls above are async in libobs: they queue on the
        // source's media thread. Logging the position after them says whether
        // the jump had landed by the time we returned, which is the fork
        // between "the seek costs time" and "the seek was lost".
        dbg("seek_file", before ? static_cast<long long>(before->count()) : -1);
    }
    std::atomic<int> pending_ends_{0};    // bumped by the media_ended signal (OBS thread)
    std::function<void()> on_finished_;   // true end of the cue (marshaled by the engine)
};

}  // namespace spectra::host
