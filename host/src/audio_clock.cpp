// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/audio_clock.h>

#include <algorithm>
#include <chrono>

namespace spectra::host {

namespace detail {
std::atomic<std::size_t>& alloc_counter() {
    static std::atomic<std::size_t> n{0};
    return n;
}
}   // namespace detail

namespace {
constexpr std::size_t kMaxChannels = 8;
constexpr std::uint64_t kNsPerSecond = 1000000000ull;
// Eight blocks of slack for a member libobs delivers ahead of the clock.
constexpr std::size_t kForeignBlocks = 8;
}   // namespace

AudioClock::AudioClock(std::uint32_t rate, std::size_t channels)
    : rate_(rate), channels_(std::min(channels, kMaxChannels)) {
    now_ = [] {
        return static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now().time_since_epoch())
                .count());
    };
    for (std::size_t ch = 0; ch < channels_; ++ch) scratch_[ch].assign(kBlockFrames, 0.0f);
    scratch_planes_.resize(channels_);
    for (std::size_t ch = 0; ch < channels_; ++ch) scratch_planes_[ch] = scratch_[ch].data();
    publish_buses();
    publish_voices();
    publish_foreigns();
}

AudioClock::~AudioClock() { stop(); }

std::uint64_t AudioClock::timestamp_for(std::uint64_t block) const {
    // Anchor plus block number, never an accumulated sum: a per-block addition
    // carries its rounding forward and the stamps drift off the sample count.
    return anchor_ns_ + block * kBlockFrames * kNsPerSecond / rate_;
}

void AudioClock::publish_buses() {
    auto list = std::make_shared<BusList>();
    list->reserve(buses_.size());
    for (auto& e : buses_) list->push_back(e.second.get());
    std::atomic_store_explicit(&live_buses_, std::shared_ptr<const BusList>(list),
                               std::memory_order_release);
}

void AudioClock::publish_voices() {
    auto list = std::make_shared<VoiceList>();
    list->reserve(voices_.size());
    for (auto& e : voices_) list->push_back(e.second);
    std::atomic_store_explicit(&live_voices_, std::shared_ptr<const VoiceList>(list),
                               std::memory_order_release);
}

void AudioClock::publish_foreigns() {
    auto list = std::make_shared<ForeignList>();
    list->reserve(foreigns_.size());
    for (auto& e : foreigns_) list->push_back(ForeignRef{e.first, e.second.get()});
    std::atomic_store_explicit(&live_foreigns_, std::shared_ptr<const ForeignList>(list),
                               std::memory_order_release);
}

// Called after publishing a list without the retired entry, and outside mx_. A
// block already under way may have read the previous list; one that starts from
// here on cannot. Bounded by that one block.
void AudioClock::wait_out_block() const {
    // Pairs with the fence in render_block: either the render sees the new list,
    // or this sees the block that took the old one.
    std::atomic_thread_fence(std::memory_order_seq_cst);
    const std::uint64_t seq = render_seq_.load(std::memory_order_acquire);
    if ((seq & 1) == 0) return;
    while (render_seq_.load(std::memory_order_acquire) == seq) std::this_thread::yield();
}

void AudioClock::add_bus(void* key, BusSink* sink) {
    std::lock_guard<std::mutex> lock(mx_);
    auto st = std::make_unique<BusState>();
    st->key = key;
    st->sink = sink;
    // The accumulator belongs to the bus and is filled here, on the engine
    // thread, so the render never has to size anything.
    for (std::size_t ch = 0; ch < channels_; ++ch) st->acc[ch].assign(kBlockFrames, 0.0f);
    st->planes.resize(channels_);
    for (std::size_t ch = 0; ch < channels_; ++ch) st->planes[ch] = st->acc[ch].data();
    buses_[key] = std::move(st);
    publish_buses();
}

void AudioClock::remove_bus(void* key) {
    decltype(buses_)::node_type retired;   // freed on the way out, after the wait
    {
        std::lock_guard<std::mutex> lock(mx_);
        retired = buses_.extract(key);
        publish_buses();
        routing_.remove_bus(key);
        routing_.publish();
    }
    wait_out_block();
}

void AudioClock::add_voice(void* key, CueVoice* voice) {
    std::lock_guard<std::mutex> lock(mx_);
    pending_[key] = VoiceState{key, voice};
}

void AudioClock::release_pending() {
    std::lock_guard<std::mutex> lock(mx_);
    if (pending_.empty()) return;
    for (auto& e : pending_) voices_[e.first] = e.second;
    pending_.clear();
    // One publish for the whole burst: two publishes would put the second
    // voice a block behind the first, which is the defect this exists to
    // remove.
    publish_voices();
}

void AudioClock::remove_voice(void* key) {
    {
        std::lock_guard<std::mutex> lock(mx_);
        // A cue can be stopped before it was ever released, so both sides are
        // cleared.
        pending_.erase(key);
        voices_.erase(key);
        publish_voices();
        routing_.remove_voice(key);
        routing_.publish();
    }
    wait_out_block();
}

void AudioClock::add_foreign(void* key) {
    std::lock_guard<std::mutex> lock(mx_);
    auto st = std::make_unique<ForeignState>();
    st->key = key;
    st->cap = kForeignBlocks * kBlockFrames;
    for (std::size_t ch = 0; ch < channels_; ++ch) st->buf[ch].assign(st->cap, 0.0f);
    foreigns_[key] = std::move(st);
    publish_foreigns();
}

void AudioClock::remove_foreign(void* key) {
    decltype(foreigns_)::node_type retired;   // freed on the way out, after the wait
    {
        std::lock_guard<std::mutex> lock(mx_);
        retired = foreigns_.extract(key);
        publish_foreigns();
        routing_.remove_voice(key);
        routing_.publish();
    }
    wait_out_block();
}

AudioClock::ForeignDrain AudioClock::foreign_drain(void* key) const {
    std::lock_guard<std::mutex> lock(mx_);
    auto it = foreigns_.find(key);
    if (it == foreigns_.end()) return {};
    return {it->second->short_frames.load(std::memory_order_relaxed),
            it->second->gaps.load(std::memory_order_relaxed),
            it->second->held_max.load(std::memory_order_relaxed),
            it->second->held_last.load(std::memory_order_relaxed)};
}

void AudioClock::set_sends(void* source, std::vector<RoutedSend> sends) {
    routing_.set_sends(source, std::move(sends));
    routing_.publish();
}

void AudioClock::push_foreign(void* key, const float* const* data, std::size_t frames) {
    auto list = std::atomic_load_explicit(&live_foreigns_, std::memory_order_acquire);
    if (!list) return;
    ForeignState* st = nullptr;
    for (const ForeignRef& f : *list)
        if (f.key == key) { st = f.st; break; }
    if (!st || st->cap == 0) return;

    const std::size_t w = st->w.load(std::memory_order_relaxed);
    const std::size_t r = st->r.load(std::memory_order_acquire);
    const std::size_t used = w - r;
    const std::size_t room = st->cap > used ? st->cap - used : 0;
    const std::size_t n = std::min(frames, room);
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t slot = (w + i) % st->cap;
        for (std::size_t ch = 0; ch < channels_; ++ch) st->buf[ch][slot] = data[ch][i];
    }
    st->w.store(w + n, std::memory_order_release);
}

void AudioClock::mix_into(const RoutingTable::Table* routes, const BusList& buses, void* source) {
    if (!routes) return;
    auto it = routes->find(source);
    if (it == routes->end()) return;
    for (const RoutedSend& s : it->second) {
        for (BusState* b : buses) {
            if (b->key != s.bus) continue;
            for (std::size_t ch = 0; ch < channels_; ++ch) {
                float* dst = b->acc[ch].data();
                const float* src = scratch_[ch].data();
                // Sums in float with no clamp, the same as the bus mixer does
                // today: a mix change must not ride inside an engine change.
                for (std::size_t i = 0; i < kBlockFrames; ++i) dst[i] += src[i] * s.level;
            }
            break;
        }
    }
}

void AudioClock::render_block() {
    struct InBlock {
        std::atomic<std::uint64_t>& seq;
        explicit InBlock(std::atomic<std::uint64_t>& s) : seq(s) {
            seq.fetch_add(1, std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_seq_cst);
        }
        ~InBlock() { seq.fetch_add(1, std::memory_order_release); }
    } in_block{render_seq_};

    auto buses = std::atomic_load_explicit(&live_buses_, std::memory_order_acquire);
    auto voices = std::atomic_load_explicit(&live_voices_, std::memory_order_acquire);
    auto foreigns = std::atomic_load_explicit(&live_foreigns_, std::memory_order_acquire);
    auto routes = routing_.snapshot();
    if (!buses) return;

    for (BusState* b : *buses)
        for (std::size_t ch = 0; ch < channels_; ++ch)
            std::fill(b->acc[ch].begin(), b->acc[ch].end(), 0.0f);

    if (voices) {
        for (const VoiceState& v : *voices) {
            const AudioReader::ReadState st =
                v.voice->render(kBlockFrames, scratch_planes_.data());
            if (st == AudioReader::ReadState::underrun) faults_.note_underrun(v.key, block_);
            mix_into(routes.get(), *buses, v.key);
        }
    }
    faults_.close_open_runs(block_);

    if (foreigns) {
        for (const ForeignRef& ref : *foreigns) {
            ForeignState* f = ref.st;
            const std::size_t w = f->w.load(std::memory_order_acquire);
            const std::size_t r = f->r.load(std::memory_order_relaxed);
            const std::size_t avail = w - r;
            const std::size_t n = std::min(avail, kBlockFrames);
            // What is missing is only a splice once content comes after it:
            // a member that has stopped delivering for good is silent from
            // there to its removal, and charging that would report the tail of
            // every cue as a fault. So it is held, and charged by the block
            // that resumes.
            if (n > 0) {
                if (f->begun && f->dry_pending) {
                    f->short_frames.fetch_add(f->dry_pending, std::memory_order_relaxed);
                    f->gaps.fetch_add(1, std::memory_order_relaxed);
                }
                f->dry_pending = 0;
                f->begun = true;
            }
            if (f->begun && n < kBlockFrames) f->dry_pending += kBlockFrames - n;
            for (std::size_t i = 0; i < n; ++i) {
                const std::size_t slot = (r + i) % f->cap;
                for (std::size_t ch = 0; ch < channels_; ++ch) scratch_[ch][i] = f->buf[ch][slot];
            }
            // What the member did not supply is silence, never the last block again.
            for (std::size_t ch = 0; ch < channels_; ++ch)
                std::fill(scratch_[ch].begin() + static_cast<std::ptrdiff_t>(n),
                          scratch_[ch].end(), 0.0f);
            f->r.store(r + n, std::memory_order_release);
            if (f->begun) {
                const std::size_t held = w - (r + n);
                f->held_last.store(held, std::memory_order_relaxed);
                if (held > f->held_max.load(std::memory_order_relaxed))
                    f->held_max.store(held, std::memory_order_relaxed);
            }
            mix_into(routes.get(), *buses, f->key);
        }
    }

    const std::uint64_t ts = timestamp_for(block_++);
    for (BusState* b : *buses) b->sink->emit_block(b->planes.data(), kBlockFrames, ts);
}

void AudioClock::add_reconfigure_hook(void* key, ReconfigureHook hook) {
    std::lock_guard<std::mutex> lock(mx_);
    hooks_[key] = std::move(hook);
}

void AudioClock::remove_reconfigure_hook(void* key) {
    std::lock_guard<std::mutex> lock(mx_);
    hooks_.erase(key);
}

void AudioClock::reconfigure(std::uint32_t rate, std::size_t channels) {
    const bool was_running = running_.load();
    stop();

    rate_ = rate;
    channels_ = std::min(channels, kMaxChannels);
    for (std::size_t ch = 0; ch < channels_; ++ch) scratch_[ch].assign(kBlockFrames, 0.0f);
    scratch_planes_.resize(channels_);
    for (std::size_t ch = 0; ch < channels_; ++ch) scratch_planes_[ch] = scratch_[ch].data();

    std::vector<ReconfigureHook> hooks;
    {
        std::lock_guard<std::mutex> lock(mx_);
        for (auto& b : buses_) {
            for (std::size_t ch = 0; ch < channels_; ++ch)
                b.second->acc[ch].assign(kBlockFrames, 0.0f);
            b.second->planes.resize(channels_);
            for (std::size_t ch = 0; ch < channels_; ++ch)
                b.second->planes[ch] = b.second->acc[ch].data();
        }
        for (auto& f : foreigns_) {
            // Whatever a foreign member had buffered was in the old format.
            for (std::size_t ch = 0; ch < channels_; ++ch)
                f.second->buf[ch].assign(f.second->cap, 0.0f);
            f.second->w.store(0, std::memory_order_relaxed);
            f.second->r.store(0, std::memory_order_relaxed);
            // The stream starts over in the new format, so its debt does too:
            // the gap between the two formats is not one the member spliced.
            f.second->short_frames.store(0, std::memory_order_relaxed);
            f.second->gaps.store(0, std::memory_order_relaxed);
            f.second->held_max.store(0, std::memory_order_relaxed);
            f.second->held_last.store(0, std::memory_order_relaxed);
            f.second->begun = false;
            f.second->dry_pending = 0;
        }
        for (auto& h : hooks_) hooks.push_back(h.second);
    }
    // Outside the lock: a hook rebuilds a voice, which calls back in here.
    for (auto& h : hooks) h(rate_, channels_);

    block_ = 0;
    anchor_ns_ = 0;
    if (was_running) start();
}

void AudioClock::start() {
    if (running_.exchange(true)) return;
    thread_ = std::thread([this] {
        const std::uint64_t period = kBlockFrames * kNsPerSecond / rate_;
        // Both references are taken here, one line apart, on the thread that
        // uses them: whatever the caller did to get this far -- opening the
        // prefetch pool, creating this thread -- is already behind and cannot
        // reach the stamps. It used to be taken by the caller, and the distance
        // between the two went into every block for the rest of the session,
        // never recovered: the loop's grid is absolute, so what it can pay back
        // is a late wake-up, not its own origin. Measured at -50.4 ms permanent
        // for 50 ms of caller.
        //
        // The grid is kept on now_ and not on steady_clock, because the two can
        // part: on macOS steady_clock counts the time the machine was suspended
        // and os_gettime_ns() does not. Paced by the first, the loop woke up
        // owing the whole suspension and rendered it in one burst, stamped far
        // ahead of libobs, which then played everything 21 s late for good.
        std::uint64_t next = now_();
        if (anchor_ns_ == 0) anchor_ns_ = now_();
        while (running_.load()) {
            render_block();
            next += period;
            // Asked again after each sleep: it is now_ that has to reach the
            // grid, and a sleep only promises time on its own clock.
            for (std::uint64_t t = now_(); t < next && running_.load(); t = now_())
                std::this_thread::sleep_for(std::chrono::nanoseconds(next - t));
        }
    });
}

void AudioClock::stop() {
    if (!running_.exchange(false)) return;
    if (thread_.joinable()) thread_.join();
}

std::size_t AudioClock::allocations_during_render() const {
    return detail::alloc_counter().load(std::memory_order_relaxed);
}

}   // namespace spectra::host
