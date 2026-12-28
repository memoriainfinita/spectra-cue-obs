// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/audio_playback.h>

#include <algorithm>

#include <spectra_host/sample_index.h>

namespace spectra::host {

namespace {

// The settings are file time and the reader counts what it delivers, so the
// speed stands between them.
ReaderRegion region_from(const MediaSettings& s, std::uint32_t rate) {
    auto at = [&](spectra::Ms t) { return samples_from_ms(t, rate, s.rate); };
    ReaderRegion r;
    r.in = at(s.start_ms);
    r.out = s.out_ms ? at(*s.out_ms) : -1;
    if (s.play_count > 1) {
        // N plays are a loop over the whole window that leaves after N turns.
        r.play_count = 0;
        r.loop_count = s.play_count;
        return r;
    }
    r.loop_start = s.loop_start_ms ? at(*s.loop_start_ms) : -1;
    r.loop_end = s.loop_end_ms ? at(*s.loop_end_ms) : -1;
    r.loop_count = s.loop_count;
    r.play_count = s.play_count;
    return r;
}

}   // namespace

AudioPlayback::AudioPlayback(AudioClock& clock, PrefetchPool& pool, SourceFactory factory)
    : clock_(clock), pool_(pool), factory_(std::move(factory)) {}

AudioPlayback::~AudioPlayback() { stop(); }

std::size_t AudioPlayback::ring_capacity_for(const ReaderRegion& region,
                                             std::uint32_t rate) {
    const std::size_t base = kDefaultRingSeconds * rate;
    if (region.play_count != 0) return base;          // not looping: streams
    const std::int64_t start = region.loop_start >= 0 ? region.loop_start : region.in;
    const std::int64_t end = region.loop_end;
    if (end <= start) return base;
    const std::int64_t span = end - start;
    // A region held whole costs nothing at the seam; one that does not fit runs
    // dry once per wrap, measured at one block every 3.008 s for a 3 s region
    // against a 2 s ring. So the ring is sized to the region rather than the
    // region being asked to fit the ring.
    //
    // The cap is memory: stereo float is 384 KB per second, so the 30 s here is
    // 11.5 MB per sounding cue. Past it the reader streams, and its wrap is
    // served from the head of the region that AudioReader keeps aside
    // (kLoopHeadDivisor) rather than costing a block.
    const std::int64_t cap = static_cast<std::int64_t>(kMaxRingSeconds) * rate;
    if (span > cap) return base;
    return static_cast<std::size_t>(std::max<std::int64_t>(span, static_cast<std::int64_t>(base)));
}

bool AudioPlayback::create_for_bus(const std::string& name, const MediaSettings& settings,
                                   std::function<void()> on_finished) {
    (void)name;
    if (!factory_) return false;
    auto src = factory_(settings.file);
    if (!src) return false;

    // Before anything reads it: varispeed changes how much file a block eats,
    // and the region is computed against what the reader will deliver.
    if (settings.rate > 0.0 && settings.rate != 1.0) src->set_rate(settings.rate);
    rate_ = src->rate();
    region_ = region_from(settings, rate_);
    auto reader = std::make_unique<AudioReader>(std::move(src), region_);
    reader->set_ring_capacity(ring_capacity_for(region_, rate_));
    if (!reader->prime()) return false;

    reader_ = reader.get();
    voice_ = std::make_unique<CueVoice>(std::move(reader), rate_);
    voice_->set_volume_envelope(settings.volume_envelope);
    voice_->set_pan_envelope(settings.pan_envelope);
    voice_->set_speed(settings.rate);
    // No anchor: it is the reader's own end, the out point or the end of the
    // file, whichever comes first.
    if (settings.fade_out_ms.count() > 0)
        voice_->set_auto_fade_out(settings.fade_out_ms, settings.fade_out_curve);

    settings_ = settings;
    on_finished_ = std::move(on_finished);
    finished_reported_ = false;

    pool_.add(reader_);
    clock_.add_voice(voice_.get(), voice_.get());
    clock_.add_reconfigure_hook(this, [this](std::uint32_t r, std::size_t ch) {
        rebuild_at(r, ch);
    });
    registered_ = true;
    return true;
}

void AudioPlayback::rebuild_at(std::uint32_t rate, std::size_t channels) {
    (void)channels;
    if (!voice_ || !reader_ || !factory_) return;
    // Where the cue is now, in file time. The sample index means nothing across
    // a rate change; the milliseconds do.
    const spectra::Ms at = ms_from_samples(reader_->position(), rate_, settings_.rate);

    auto src = factory_(settings_.file);
    if (!src) return;
    if (settings_.rate > 0.0 && settings_.rate != 1.0) src->set_rate(settings_.rate);
    rate_ = src->rate();
    region_ = region_from(settings_, rate_);
    auto reader = std::make_unique<AudioReader>(std::move(src), region_);
    reader->set_position(samples_from_ms(at, rate_, settings_.rate));
    if (!reader->prime()) return;

    pool_.remove(reader_);
    reader_ = reader.get();
    voice_->replace_reader(std::move(reader), rate_);
    pool_.add(reader_);
    (void)rate;
}

void AudioPlayback::attach_send(SourceHandle bus, float trim) {
    if (!voice_ || !bus) return;
    sends_.push_back(RoutedSend{bus.ptr, trim});
    clock_.set_sends(voice_.get(), sends_);
}

void AudioPlayback::post(const VoiceCommand& cmd) {
    if (voice_) voice_->post(cmd);
}

void AudioPlayback::set_master(float v) {
    VoiceCommand c;
    c.kind = VoiceCommand::Kind::master;
    c.to = v;
    post(c);
}

void AudioPlayback::arm_volume_fade(float from, float to, const spectra::Curve& curve,
                                    spectra::Ms d) {
    VoiceCommand c;
    c.from = from;
    c.to = to;
    post_fade(c, curve, d);
}

void AudioPlayback::fade_volume_to(float to, const spectra::Curve& curve, spectra::Ms d) {
    VoiceCommand c;
    c.from_current = true;
    c.to = to;
    post_fade(c, curve, d);
}

void AudioPlayback::post_fade(VoiceCommand c, const spectra::Curve& curve, spectra::Ms d) {
    spectra::Curve& slot = curve_slots_[next_curve_];
    next_curve_ = (next_curve_ + 1) % 4;
    slot = curve;
    c.kind = VoiceCommand::Kind::fade;
    c.value = samples_from_ms(d, rate_);
    c.curve = &slot;
    post(c);
}

void AudioPlayback::apply_in_point() {
    // The reader was built on the region and primed at its in point, so there
    // is nothing to undo here. It stays in the contract because audio_cue calls
    // it, and because a reader that somehow drifted is put back.
    if (!voice_ || !reader_) return;
    if (reader_->position() == region_.in) return;
    seek(spectra::Ms{0});
}

void AudioPlayback::seek(spectra::Ms t) {
    if (!voice_ || !reader_) return;
    const std::int64_t target = region_.in + samples_from_ms(t, rate_, settings_.rate);
    // Repositioning may leave the ring holding nothing for the new position,
    // and refilling it is I/O. The voice goes quiet while that happens on this
    // thread, rather than the clock discovering an unprimed reader.
    //
    // Two threads have to be kept out, not one: the clock, which would read a
    // reader mid-move, and the prefetch thread, which would be inside the same
    // source. It takes the pool's turn first because set_position unprimes the
    // reader, and an unprimed reader is exactly what the pool jumps on.
    auto io = pool_.exclusive();
    voice_->suspend();
    reader_->set_position(target);
    if (!reader_->primed()) reader_->prime();
    voice_->unsuspend();
}

void AudioPlayback::devamp() {
    if (settings_.play_count != 0) return;
    VoiceCommand c;
    c.kind = VoiceCommand::Kind::devamp;
    post(c);
}

void AudioPlayback::pause() {
    VoiceCommand c;
    c.kind = VoiceCommand::Kind::pause;
    post(c);
}

void AudioPlayback::resume() {
    VoiceCommand c;
    c.kind = VoiceCommand::Kind::resume;
    post(c);
}

void AudioPlayback::stop() {
    if (!registered_) return;
    if (on_slack_ && reader_) {
        on_slack_(SlackReport{reader_->slack_measured(), reader_->min_slack(),
                              reader_->min_slack_read(), rate_});
    }
    clock_.remove_reconfigure_hook(this);
    clock_.remove_voice(voice_.get());
    pool_.remove(reader_);
    registered_ = false;
    voice_.reset();
    reader_ = nullptr;
    sends_.clear();
}

// Counted plays are not a loop anyone can leave.
bool AudioPlayback::vamping() const {
    return settings_.play_count == 0 && reader_ && reader_->vamping();
}

int AudioPlayback::loops_done() const {
    if (!reader_) return 0;
    return settings_.play_count != 0 ? plays_done() : reader_->loops_done();
}

int AudioPlayback::loops_total() const {
    if (settings_.play_count != 0) return settings_.play_count;
    return region_.loop_count;
}

int AudioPlayback::plays_done() const {
    if (!voice_ || !reader_) return 0;
    if (voice_->exhausted()) return std::max(1, settings_.play_count);
    return settings_.play_count > 1 ? reader_->loops_done() : 0;
}

spectra::Ms AudioPlayback::region_consumed() const {
    if (!reader_ || settings_.play_count != 0) return spectra::Ms{0};
    const std::int64_t span = reader_->loop_end() - reader_->loop_start();
    if (span <= 0) return spectra::Ms{0};
    return ms_from_samples(span * reader_->loops_done(), rate_, settings_.rate);
}

std::optional<spectra::Ms> AudioPlayback::media_time() const {
    if (!reader_) return std::nullopt;
    // Read while the clock may be advancing it. An aligned 64-bit load does not
    // tear on the platforms this ships to, and a position one block stale is
    // what a progress bar already tolerates.
    return ms_from_samples(reader_->position(), rate_, settings_.rate);
}

void AudioPlayback::update(spectra::Ms engine_now) {
    (void)engine_now;
    if (voice_) {
        // Drained even with nobody listening, so a session that never set a
        // reporter does not accumulate runs nothing will ever consume.
        for (const UnderrunRun& r : clock_.faults().drain_for(voice_.get()))
            if (on_fault_) on_fault_(r);
    }
    // The clock never calls up: it flags what it saw and the engine thread is
    // where the cue's end is announced.
    if (!voice_ || finished_reported_) return;
    if (!voice_->exhausted()) return;
    finished_reported_ = true;
    if (on_finished_) on_finished_();
}

}   // namespace spectra::host
