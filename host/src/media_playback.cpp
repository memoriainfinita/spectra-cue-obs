// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/media_playback.h>

#include <algorithm>

namespace spectra::host {

using spectra::Ms;

std::optional<Ms> effective_media_duration(std::optional<Ms> base, double rate, int play_count,
                                           Ms media_in, std::optional<Ms> media_out) {
    if (!base || play_count == 0 || rate <= 0.0) return std::nullopt;  // infinite/unknown
    Ms end = *base;
    if (media_out && *media_out < end) end = *media_out;               // out trims, never extends
    long long usable = end.count() - media_in.count();
    if (usable <= 0) return std::nullopt;                              // in-point past the end
    return Ms{static_cast<long long>(static_cast<double>(usable) * play_count / rate)};
}

std::optional<Ms> finite_loop_duration(std::optional<Ms> base, double rate, int play_count,
                                       int loop_count, Ms media_in, std::optional<Ms> media_out,
                                       std::optional<Ms> loop_start, std::optional<Ms> loop_end) {
    // A region exists when there are explicit handles or an out that makes [in,out]
    // a loop. A plain whole-clip loop (none of these) is folded into play_count
    // upstream, so play_count 0 here always means a region.
    bool has_region = loop_start || loop_end || media_out;
    bool effective = play_count == 0 && loop_count >= 1 && base && rate > 0.0 && has_region;
    if (!effective)
        return effective_media_duration(base, rate, play_count, media_in, media_out);
    Ms end = (media_out && *media_out < *base) ? *media_out : *base;   // tail end
    long long ls = std::max(loop_start.value_or(media_in).count(), media_in.count());
    long long le = std::min(loop_end.value_or(end).count(), end.count());
    long long window = end.count() - media_in.count();
    if (window <= 0 || le <= ls)
        return effective_media_duration(base, rate, play_count, media_in, media_out);
    long long total = window + static_cast<long long>(loop_count - 1) * (le - ls);
    return Ms{static_cast<long long>(static_cast<double>(total) / rate)};
}

bool MediaPlayback::create(const std::string& name, const MediaSettings& s,
                           std::function<void()> on_finished) {
    if (!pool_) return false;                      // channel mode requires a pool
    auto ch = pool_->acquire();
    if (!ch) return false;                         // pool exhausted -> caller marks cue broken
    channel_ = *ch;
    play_count_ = s.play_count;
    on_finished_ = std::move(on_finished);
    // Native infinite loop (settings.looping): let ffmpeg loop gaplessly, no signal.
    // Otherwise the signal only bumps the atomic; update() (engine thread) loops.
    std::function<void()> ended =
        s.looping ? std::function<void()>{} : [this] { pending_ends_.fetch_add(1); };
    handle_ = obs_.create_media_source(name, s, std::move(ended));
    if (!handle_) { pool_->release(channel_); channel_ = -1; return false; }
    start_ms_ = s.start_ms;
    setup_region(s);
    envelope_ = s.volume_envelope;
    pan_envelope_ = s.pan_envelope;
    rate_ = s.rate;
    fade_out_ms_ = s.fade_out_ms;
    fade_out_curve_ = s.fade_out_curve;
    natural_end_ = s.natural_end_ms;
    return true;
}

bool MediaPlayback::create_for_bus(const std::string& name, const MediaSettings& s,
                                   std::function<void()> on_finished) {
    play_count_ = s.play_count;
    on_finished_ = std::move(on_finished);
    std::function<void()> ended =
        s.looping ? std::function<void()>{} : [this] { pending_ends_.fetch_add(1); };
    handle_ = obs_.create_media_source(name, s, std::move(ended));
    start_ms_ = s.start_ms;
    setup_region(s);
    envelope_ = s.volume_envelope;
    pan_envelope_ = s.pan_envelope;
    rate_ = s.rate;
    fade_out_ms_ = s.fade_out_ms;
    fade_out_curve_ = s.fade_out_curve;
    natural_end_ = s.natural_end_ms;
    return static_cast<bool>(handle_);
}

void MediaPlayback::stop() {
    if (channel_ >= 0) {
        obs_.set_output_channel(channel_, SourceHandle{});
        if (pool_) pool_->release(channel_);
        channel_ = -1;
    }
    if (handle_) {
        for (SourceHandle b : buses_) obs_.detach_from_bus(b, handle_);
        buses_.clear();
    }
    if (handle_) { obs_.release_source(handle_); handle_ = SourceHandle{}; }
}

}  // namespace spectra::host
