// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/media_playback.h>

namespace spectra::host {

using spectra::Ms;

std::optional<Ms> effective_media_duration(std::optional<Ms> base, double rate, int play_count) {
    if (!base || play_count == 0 || rate <= 0.0) return std::nullopt;  // infinite/unknown
    return Ms{static_cast<long long>(static_cast<double>(base->count()) / rate)};
}

bool MediaPlayback::create(const std::string& name, const MediaSettings& s, float master_volume,
                           std::uint32_t track_mask, MonitoringType monitoring,
                           std::function<void()> on_ended) {
    auto ch = pool_.acquire();
    if (!ch) return false;                        // pool exhausted -> caller marks cue broken
    channel_ = *ch;
    handle_ = obs_.create_media_source(name, s, std::move(on_ended));
    if (!handle_) { pool_.release(channel_); channel_ = -1; return false; }
    obs_.set_audio_mixers(handle_, track_mask);
    obs_.set_monitoring(handle_, monitoring);
    obs_.set_volume(handle_, master_volume);
    last_volume_ = master_volume;
    return true;
}

bool MediaPlayback::create_for_bus(const std::string& name, const MediaSettings& s,
                                   std::function<void()> on_ended) {
    handle_ = obs_.create_media_source(name, s, std::move(on_ended));
    return static_cast<bool>(handle_);
}

void MediaPlayback::attach_to_bus(SourceHandle bus, float gain) {
    if (!handle_ || !bus) return;
    bus_ = bus;
    obs_.attach_to_bus(bus, handle_);
    obs_.set_member_gain(handle_, gain);
    last_volume_ = gain;
}

void MediaPlayback::stop() {
    if (channel_ >= 0) {
        obs_.set_output_channel(channel_, SourceHandle{});
        pool_.release(channel_);
        channel_ = -1;
    }
    if (handle_ && bus_) { obs_.detach_from_bus(bus_, handle_); bus_ = SourceHandle{}; }
    if (handle_) { obs_.release_source(handle_); handle_ = SourceHandle{}; }
}

}  // namespace spectra::host
