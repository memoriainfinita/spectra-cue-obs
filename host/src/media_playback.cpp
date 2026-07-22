// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/media_playback.h>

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

bool MediaPlayback::create(const std::string& name, const MediaSettings& s,
                           std::function<void()> on_finished) {
    if (!pool_) return false;                      // channel mode requires a pool
    auto ch = pool_->acquire();
    if (!ch) return false;                         // pool exhausted -> caller marks cue broken
    channel_ = *ch;
    play_count_ = s.play_count;
    on_finished_ = std::move(on_finished);
    // Native infinite loop (no in-point): let ffmpeg loop gaplessly, no signal.
    // Otherwise the signal only bumps the atomic; update() (engine thread) loops.
    std::function<void()> ended =
        s.looping ? std::function<void()>{} : [this] { pending_ends_.fetch_add(1); };
    handle_ = obs_.create_media_source(name, s, std::move(ended));
    if (!handle_) { pool_->release(channel_); channel_ = -1; return false; }
    start_ms_ = s.start_ms;
    setup_region(s);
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
