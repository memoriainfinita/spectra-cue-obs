// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <atomic>
#include <functional>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include <spectra_host/audio_faults.h>
#include <spectra_host/audio_routing.h>
#include <spectra_host/bus_sink.h>
#include <spectra_host/cue_voice.h>

namespace spectra::host {

// The one clock. It pulls every voice once per block and routes that block into
// every bus the voice sends to. One clock and not one per bus, because a cue
// sends to several buses at once: two clocks pulling the same reader would each
// consume the samples the other needed.
//
// Registration publishes a new snapshot rather than taking a lock, so the render
// never waits on a bus being created or destroyed. The wait is on the other side:
// every remove_* returns only once no block can still be using what it removed,
// because the caller frees it next.
class AudioClock {
public:
    static constexpr std::size_t kBlockFrames = 1024;   // AUDIO_OUTPUT_FRAMES

    AudioClock(std::uint32_t rate, std::size_t channels);
    ~AudioClock();

    void add_bus(void* key, BusSink* sink);
    void remove_bus(void* key);
    // Registers a voice without making it audible. Preparing a cue costs a
    // file open and a prime, so a voice that went live at the end of its own
    // preparation started whenever that happened to finish -- measured in the
    // product at 0, +2048 and +3072 samples for three children of one timeline
    // group, which are supposed to start together.
    void add_voice(void* key, CueVoice* voice);
    // Publishes everything registered since the last call, on one block. The
    // engine loop calls it at the end of each of its passes, so cues started
    // together become audible together.
    void release_pending();
    void remove_voice(void* key);
    void add_foreign(void* key);
    void remove_foreign(void* key);
    // What a member's stream lost to the unevenness of its own deliveries.
    // The drain takes min(available, one block) and pads the rest with silence,
    // so a period that arrived short splices that silence INTO the stream:
    // everything after it leaves later, and a period that arrives long cannot
    // take it back, because the drain is capped at one block. So this is not a
    // rate to watch but a debt: frames is the delay the member has accumulated
    // since it started, and it only ever goes up. Measured offline at 724
    // frames over 20 deliveries averaging exactly one block.
    struct ForeignDrain {
        std::uint64_t frames{0};   // silence spliced in, in frames
        std::uint32_t gaps{0};     // block periods that had to splice any
        // What was still waiting when the block period ended, which is the
        // other half of the same latency and the half the splices do not show:
        // a member that delivers four blocks in one go and one block per period
        // after that splices nothing at all, and stays three blocks late for
        // the rest of the cue, because the drain never takes more than one.
        std::size_t held_max{0};
        std::size_t held_last{0};
    };
    ForeignDrain foreign_drain(void* key) const;
    // The source key is either a voice key or a foreign key: both route the
    // same way, which is what lets a video cue's audio reach the same buses.
    void set_sends(void* source, std::vector<RoutedSend> sends);
    // Called from whatever thread libobs delivers the foreign audio on.
    void push_foreign(void* key, const float* const* data, std::size_t frames);

    // Where the stamps start counting. Left alone, the clock thread takes it
    // itself on its first turn; setting it here overrides that, which is what
    // the tests that measure the grid against a known anchor do.
    void set_anchor(std::uint64_t ns) { anchor_ns_ = ns; }
    // The clock the anchor is read from, which has to be the one whatever
    // consumes the stamps times itself by -- os_gettime_ns() for libobs. The
    // default is the same steady_clock the loop sleeps on, so a clock nobody
    // configures still anchors itself somewhere consistent.
    using NowNs = std::function<std::uint64_t()>;
    void set_time_source(NowNs now) { now_ = std::move(now); }
    std::uint64_t timestamp_for(std::uint64_t block) const;
    void render_block();

    void start();
    void stop();

    // OBS can change the mix format while the show runs. Every ring then holds
    // the old one, so the clock stops, has each voice rebuilt at the new format
    // and starts again. Called on the engine thread.
    void reconfigure(std::uint32_t rate, std::size_t channels);
    // Rebuilding a voice needs the factory that opened its source, which lives
    // with the playback, not here.
    using ReconfigureHook = std::function<void(std::uint32_t, std::size_t)>;
    void add_reconfigure_hook(void* key, ReconfigureHook hook);
    void remove_reconfigure_hook(void* key);

    std::uint32_t rate() const { return rate_; }
    std::size_t channels() const { return channels_; }

    std::size_t allocations_during_render() const;
    // Where a voice that ran dry is recorded. The clock writes it; the engine
    // thread drains it in update().
    FaultCollector& faults() { return faults_; }

private:
    struct BusState {
        void* key{nullptr};
        BusSink* sink{nullptr};
        std::vector<float> acc[8];
        std::vector<float*> planes;
    };
    struct VoiceState {
        void* key{nullptr};
        CueVoice* voice{nullptr};
    };
    // Single producer (the libobs callback), single consumer (the clock).
    struct ForeignState {
        void* key{nullptr};
        std::vector<float> buf[8];
        std::size_t cap{0};
        std::atomic<std::size_t> w{0};
        std::atomic<std::size_t> r{0};
        // Drain side only, so plain members: what the block period did not
        // supply, which the drain pads with silence and the stream carries from
        // there on. See ForeignDrain.
        std::atomic<std::uint64_t> short_frames{0};
        std::atomic<std::uint32_t> gaps{0};
        std::atomic<std::size_t> held_max{0};
        std::atomic<std::size_t> held_last{0};
        bool begun{false};
        std::uint64_t dry_pending{0};
    };

    using BusList = std::vector<BusState*>;
    using VoiceList = std::vector<VoiceState>;
    // The key travels beside the pointer: push_foreign looks for its own member
    // from a libobs thread, which no removal waits for, so it must not read
    // another member's state to find it.
    struct ForeignRef {
        void* key{nullptr};
        ForeignState* st{nullptr};
    };
    using ForeignList = std::vector<ForeignRef>;

    void publish_buses();
    void publish_voices();
    void publish_foreigns();
    void wait_out_block() const;
    void mix_into(const RoutingTable::Table* routes, const BusList& buses, void* source);

    std::uint32_t rate_{48000};
    std::size_t channels_{2};

    mutable std::mutex mx_;                       // engine side only
    std::map<void*, std::unique_ptr<BusState>> buses_;
    std::map<void*, VoiceState> voices_;
    std::map<void*, VoiceState> pending_;
    std::map<void*, std::unique_ptr<ForeignState>> foreigns_;

    // Odd while a block is being rendered.
    std::atomic<std::uint64_t> render_seq_{0};

    std::shared_ptr<const BusList> live_buses_;
    std::shared_ptr<const VoiceList> live_voices_;
    std::shared_ptr<const ForeignList> live_foreigns_;
    RoutingTable routing_;
    FaultCollector faults_;
    std::map<void*, ReconfigureHook> hooks_;

    std::vector<float> scratch_[8];
    std::vector<float*> scratch_planes_;

    std::uint64_t anchor_ns_{0};
    std::uint64_t block_{0};
    NowNs now_;

    std::thread thread_;
    std::atomic<bool> running_{false};
};

namespace detail {
// Incremented by the counting operator new the test build installs. Lives here
// so the clock can report it without the plugin build carrying the override.
std::atomic<std::size_t>& alloc_counter();
}   // namespace detail

}   // namespace spectra::host
