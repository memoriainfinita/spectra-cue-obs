// SPDX-License-Identifier: GPL-3.0
#include "round6.h"

#include "decode_to_ram.h"
#include "loop_reader.h"
#include "producer.h"
#include "pull_mixer.h"
#include "push_mixer.h"
#include "wav_out.h"

#include <obs-module.h>
#include <util/platform.h>

// After the OBS headers, never before: this one declares blogva itself, and
// getting in front of util/base.h makes the two declarations disagree on
// linkage. plugin-main.cpp includes it in this same order.
#include "plugin-support.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr std::size_t kBlock = 1024;
// Below POC_ROUND5_BASE (40), so round 6 collides with no earlier round.
constexpr int kBusChannel = 39;

struct Member {
    std::unique_ptr<DecodedFile> file;
    std::unique_ptr<LoopReader> reader;
    std::thread thread;                    // F1 only
    std::size_t loop_start{0};
    std::size_t loop_end{0};
};

struct Round6 {
    bool f1{false};
    int n_members{0};
    obs_source_t* bus{nullptr};
    std::vector<Member> members;
    std::unique_ptr<std::atomic<std::uint64_t>[]> sounded;   // non-zero samples
    std::unique_ptr<std::atomic<bool>[]> member_run;         // F1: one per member
    PushMixer push_mixer{48000};
    PullMixer pull_mixer;
    std::mutex pull_mx_;                   // guards pull_mixer against a member leaving
    std::thread bus_thread;                // F2 only
    std::thread census_thread;
    std::thread stop_thread;
    std::atomic<bool> run{false};
    // F1: which member drives the mix. Starts at 0 (the first attached, matching
    // real_obs_backend.cpp:446-448) and moves when that member leaves.
    std::atomic<int> clock_id{0};
    // F2: the member that is pushed instead of pulled, or -1. A source that is
    // not ours cannot be pulled, and every bus will have one for as long as
    // video cues exist.
    int foreign_id{-1};
    std::FILE* derive{nullptr};
    std::FILE* census{nullptr};
    std::FILE* trace{nullptr};
    std::uint64_t anchor{0};
    std::uint64_t blocks{0};
    std::uint64_t frames_done{0};
    int rate{48000};
};

Round6* g = nullptr;

// Semicolon-separated fields, which is what the harness builds.
std::vector<std::string> split(const char* s, char sep) {
    std::vector<std::string> out;
    if (!s) return out;
    std::string cur;
    for (const char* p = s; *p; ++p) {
        if (*p == sep) { out.push_back(cur); cur.clear(); }
        else cur.push_back(*p);
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

// The single point where the mix reaches OBS, shared by both frontiers. The tap
// sits on this side of obs_source_output_audio, the same side as the product's
// tap (host/src/real_obs_backend.cpp:639), so the two are comparable sample for
// sample.
void emit(Round6* r, const float* mix, std::size_t frames) {
    const std::uint64_t ts = stamp_for(r->anchor, r->frames_done, r->rate);
    if (r->derive) {
        for (std::size_t i = 0; i < frames; ++i) {
            // 32768, the divisor the decoder uses. Scaling by 32767 moved 98% of
            // samples by one LSB in s108 and made an exact loop look inexact.
            float v = mix[i] * 32768.0f;
            if (v > 32767.0f) v = 32767.0f;
            if (v < -32768.0f) v = -32768.0f;
            const std::int16_t q = static_cast<std::int16_t>(v);
            std::fwrite(&q, 2, 1, r->derive);
        }
        // Every block, like the product's tap (derivation_tap.h): every 256
        // left up to 5,5 s written but undeclared whenever OBS did not complete
        // its shutdown, and the analyzers then measured a file shorter than the
        // take. The cost was the suspect for three dry blocks in s120 and a
        // control take without the tap put the same three in the same places,
        // so it is not what starves the clock.
        patch_wav_sizes(r->derive);
    }
    struct obs_source_audio out = {};
    out.data[0] = reinterpret_cast<const std::uint8_t*>(mix);
    out.frames = static_cast<std::uint32_t>(frames);
    out.format = AUDIO_FORMAT_FLOAT_PLANAR;
    out.samples_per_sec = static_cast<std::uint32_t>(r->rate);
    out.speakers = SPEAKERS_MONO;
    out.timestamp = ts;
    obs_source_output_audio(r->bus, &out);
    // Same four columns as the producer of rounds 4 and 5
    // (poc_audio_source.cpp:63), so analyze_trace reads a round-6 trace with no
    // change: block, stamp, os_gettime_ns() - stamp, frames. Without this E1 has
    // no instrument at all -- the OBS log cannot serve, because the global audio
    // buffer is monotonic and stops logging once it caps.
    if (r->trace) {
        std::fprintf(r->trace, "%llu %llu %lld %zu\n",
                     static_cast<unsigned long long>(r->blocks),
                     static_cast<unsigned long long>(ts),
                     static_cast<long long>(os_gettime_ns()) - static_cast<long long>(ts),
                     frames);
    }
    ++r->blocks;
    r->frames_done += frames;
}

// F2: no member thread at all. One clock asks every member for the same count,
// which is what makes the alignment a property of the structure.
void f2_bus_thread(Round6* r) {
    const std::uint64_t block_ns = kBlock * 1000000000ULL / r->rate;
    std::vector<float> mix(kBlock);
    while (r->run.load()) {
        {
            std::lock_guard<std::mutex> lk(r->pull_mx_);
            r->pull_mixer.mix(kBlock, mix.data());
            // Read back what each member actually contributed. Adding kBlock per
            // member here instead would count the frames ASKED FOR and rise
            // identically for a member reading silence -- the one member the
            // census exists to name.
            for (int i = 0; i < r->n_members; ++i)
                r->sounded[i].store(r->pull_mixer.nonzero(i));
        }
        emit(r, mix.data(), kBlock);
        const std::uint64_t next = r->anchor + r->blocks * block_ns;
        const std::uint64_t now = os_gettime_ns();
        if (next > now) os_sleepto_ns(next);
    }
}

// F2's foreign member: not ours, so it cannot be pulled. It runs on its own
// clock and pushes, which is how a video cue or an OBS source reaches the bus,
// and it will keep being how for as long as those exist. The pull gives exact
// alignment only among the members it pulls, and this thread is what lets the
// tanda say what happens to the one it does not.
void f2_foreign_thread(Round6* r, int id) {
    const std::uint64_t block_ns = kBlock * 1000000000ULL / r->rate;
    std::vector<float> block(kBlock);
    const std::uint64_t anchor = os_gettime_ns();
    std::uint64_t n = 0;
    while (r->run.load() && r->member_run[id].load()) {
        r->members[id].reader->fill(block.data(), kBlock);
        {
            // Capped at one second of material, the same cap on_member_audio
            // applies (real_obs_backend.cpp:592).
            std::lock_guard<std::mutex> lk(r->pull_mx_);
            r->pull_mixer.push(id, block.data(), kBlock,
                               static_cast<std::size_t>(r->rate));
        }
        ++n;
        const std::uint64_t next = anchor + n * block_ns;
        const std::uint64_t now = os_gettime_ns();
        if (next > now) os_sleepto_ns(next);
    }
}

// F1: one thread per member, and member 0 starts as the clock -- matching
// real_obs_backend.cpp:446-448, where the first member attached becomes the one
// that drives the mix. Every other thread only pushes into its ring.
void f1_member_thread(Round6* r, int id) {
    const std::uint64_t block_ns = kBlock * 1000000000ULL / r->rate;
    std::vector<float> block(kBlock), mix(kBlock);
    const std::uint64_t anchor = os_gettime_ns();
    std::uint64_t n = 0;
    while (r->run.load() && r->member_run[id].load()) {
        r->members[id].reader->fill(block.data(), kBlock);
        std::uint64_t sounded = 0;
        for (std::size_t i = 0; i < kBlock; ++i)
            if (block[i] != 0.0f) ++sounded;
        r->sounded[id].fetch_add(sounded);
        // Read every block, not once at start: the clock moves when the clock
        // member leaves, and the member promoted in its place has to pick the
        // role up from its own thread.
        if (id == r->clock_id.load()) {
            r->push_mixer.mix(id, block.data(), kBlock, mix.data());
            emit(r, mix.data(), kBlock);
        } else {
            r->push_mixer.push(id, block.data(), kBlock);
        }
        ++n;
        const std::uint64_t next = anchor + n * block_ns;
        const std::uint64_t now = os_gettime_ns();
        if (next > now) os_sleepto_ns(next);
    }
}

// One line per member per second. members_sounding.check_members reads this and
// the last line per member wins, so an append-only file is what it expects.
void census_thread(Round6* r) {
    while (r->run.load()) {
        for (int i = 0; i < r->n_members; ++i)
            std::fprintf(r->census, "%d %llu\n", i,
                         static_cast<unsigned long long>(r->sounded[i].load()));
        std::fflush(r->census);
        os_sleep_ms(1000);
    }
}

// E4: a member leaves while the others keep playing.
void stop_member(Round6* r, int id) {
    if (r->f1) {
        r->member_run[id].store(false);
        const std::size_t left = r->push_mixer.remove_member(id);
        obs_log(LOG_INFO, "[poc] round 6: member %d left with %zu samples in its ring",
                id, left);
        // Promotion, copied from detach_from_bus (real_obs_backend.cpp:483-486).
        // Without it the mix simply stops when the clock leaves, and the take
        // measures a hole in this bench instead of the product's behaviour.
        if (r->clock_id.load() == id) {
            int next = -1;
            for (int i = 0; i < r->n_members; ++i) {
                if (i != id && r->member_run[i].load()) { next = i; break; }
            }
            if (next < 0) {
                obs_log(LOG_WARNING,
                        "[poc] round 6: the clock left with no survivor; the bus stops");
            } else {
                // Order matters: the role first, then the backlog. The promoted
                // member mixes from its own block and its ring is skipped from
                // that moment, so clearing after cannot drop a sample the mix
                // was still going to take.
                r->clock_id.store(next);
                const std::size_t dropped = r->push_mixer.clear_ring(next);
                obs_log(LOG_INFO,
                        "[poc] round 6: member %d promoted to clock, %zu samples of its "
                        "backlog dropped", next, dropped);
            }
        }
    } else {
        // Stops the foreign member's thread too, when the one leaving is it.
        // A pulled member has no thread and this is simply ignored.
        r->member_run[id].store(false);
        std::size_t left = 0;
        {
            std::lock_guard<std::mutex> lk(r->pull_mx_);
            left = r->pull_mixer.ring_size(id);
            r->pull_mixer.remove_member(id);
        }
        if (id == r->foreign_id) {
            obs_log(LOG_INFO,
                    "[poc] round 6: foreign member %d left with %zu samples in its ring",
                    id, left);
        } else {
            obs_log(LOG_INFO, "[poc] round 6: member %d left, no ring to leave behind", id);
        }
    }
}

}  // namespace

void round6_start(void)
{
    const char* frontier = getenv("SPECTRA_POC_ROUND6");
    if (!frontier || g) return;

    auto r = std::make_unique<Round6>();
    r->f1 = std::strcmp(frontier, "F1") == 0;
    if (!r->f1 && std::strcmp(frontier, "F2") != 0) {
        obs_log(LOG_WARNING, "[poc] round 6: SPECTRA_POC_ROUND6 must be F1 or F2, got %s",
                frontier);
        return;
    }
    r->rate = static_cast<int>(audio_output_get_sample_rate(obs_get_audio()));

    const auto files = split(getenv("SPECTRA_POC_MEMBER_FILES"), ';');
    const auto regions = split(getenv("SPECTRA_POC_MEMBER_REGIONS"), ';');
    const char* n_env = getenv("SPECTRA_POC_MEMBERS");
    const int n = n_env ? std::atoi(n_env) : 0;
    if (n <= 0 || static_cast<int>(files.size()) != n ||
        static_cast<int>(regions.size()) != n) {
        obs_log(LOG_WARNING,
                "[poc] round 6: need SPECTRA_POC_MEMBERS with as many files and regions "
                "(members %d, files %zu, regions %zu)",
                n, files.size(), regions.size());
        return;
    }
    r->n_members = n;

    r->members.resize(n);
    for (int i = 0; i < n; ++i) {
        r->members[i].file = std::make_unique<DecodedFile>();
        if (!decode_to_ram(files[i].c_str(), *r->members[i].file)) {
            obs_log(LOG_WARNING, "[poc] round 6: member %d undecodable: %s", i,
                    files[i].c_str());
            return;
        }
        // There is no resampler anywhere in the pull path: the mix is the
        // members' file samples added together. A 44100 file would play at the
        // wrong speed and every criterion would still produce a number. E2's
        // sample-exact comparison only exists because file rate == mix rate, so
        // this is a precondition and not an assumption.
        if (r->members[i].file->rate != r->rate) {
            obs_log(LOG_WARNING,
                    "[poc] round 6 refused: member %d is %d Hz, mix is %d Hz", i,
                    r->members[i].file->rate, r->rate);
            return;
        }
        int ls_ms = 0, le_ms = 0;
        if (std::sscanf(regions[i].c_str(), "%d-%d", &ls_ms, &le_ms) != 2) {
            obs_log(LOG_WARNING, "[poc] round 6: member %d region unparsable: %s", i,
                    regions[i].c_str());
            return;
        }
        r->members[i].loop_start = static_cast<std::size_t>(r->rate) * ls_ms / 1000;
        r->members[i].loop_end = static_cast<std::size_t>(r->rate) * le_ms / 1000;
        r->members[i].reader.reset(new LoopReader(
            r->members[i].file->samples.data(), r->members[i].file->samples.size(),
            r->members[i].loop_start, r->members[i].loop_end));
    }

    // std::atomic is neither copyable nor movable, so a vector of them cannot be
    // resized after the fact: allocated once, now that N is known.
    r->sounded.reset(new std::atomic<std::uint64_t>[n]);
    r->member_run.reset(new std::atomic<bool>[n]);
    for (int i = 0; i < n; ++i) {
        r->sounded[i].store(0);
        r->member_run[i].store(true);
    }

    if (const char* d = getenv("SPECTRA_POC_BUS_DERIVE")) {
        r->derive = fopen(d, "wb");
        if (r->derive) write_wav_header(r->derive, r->rate);
    }
    if (const char* c = getenv("SPECTRA_POC_MEMBER_CENSUS")) r->census = fopen(c, "w");
    if (const char* t = getenv("SPECTRA_POC_TRACE")) r->trace = fopen(t, "w");

    // Only meaningful in F2: in F1 every non-clock member is already pushed.
    if (const char* f = getenv("SPECTRA_POC_MEMBER_FOREIGN")) {
        const int fid = std::atoi(f);
        if (r->f1) {
            obs_log(LOG_INFO, "[poc] round 6: SPECTRA_POC_MEMBER_FOREIGN ignored in F1, "
                              "where every non-clock member is pushed already");
        } else if (fid >= 0 && fid < n) {
            r->foreign_id = fid;
        } else {
            obs_log(LOG_WARNING, "[poc] round 6: SPECTRA_POC_MEMBER_FOREIGN out of range: %s", f);
            return;
        }
    }

    obs_data_t* bus_settings = obs_data_create();
    obs_data_set_bool(bus_settings, "sink", true);
    r->bus = obs_source_create_private("spectra_poc_audio", "spectra-poc-round6-bus",
                                       bus_settings);
    obs_data_release(bus_settings);
    if (!r->bus) {
        obs_log(LOG_WARNING, "[poc] round 6: bus source failed to create");
        return;
    }
    obs_source_set_hidden(r->bus, true);
    obs_set_output_source(kBusChannel, r->bus);

    g = r.release();
    g->run.store(true);
    // One anchor for the whole round, taken before any thread runs. Set inside
    // the F2 thread and nowhere else, it left F1 stamping from zero: every block
    // of an F1 take carried a timestamp hours behind the system clock, which is
    // not a comparison OBS can make sense of and not a lag the trace can report.
    g->anchor = os_gettime_ns();
    if (g->f1) {
        for (int i = 0; i < n; ++i) g->push_mixer.add_member(i);
        for (int i = 0; i < n; ++i)
            g->members[i].thread = std::thread(f1_member_thread, g, i);
    } else {
        for (int i = 0; i < n; ++i) {
            if (i == g->foreign_id) g->pull_mixer.add_pushed_member(i);
            else g->pull_mixer.add_member(i, g->members[i].reader.get());
        }
        g->bus_thread = std::thread(f2_bus_thread, g);
        if (g->foreign_id >= 0)
            g->members[g->foreign_id].thread =
                std::thread(f2_foreign_thread, g, g->foreign_id);
    }
    if (g->census) g->census_thread = std::thread(census_thread, g);

    if (const char* s = getenv("SPECTRA_POC_MEMBER_STOP_MS")) {
        int id = 0, ms = 0;
        if (std::sscanf(s, "%d@%d", &id, &ms) == 2 && id >= 0 && id < n) {
            g->stop_thread = std::thread([id, ms]() {
                os_sleep_ms(ms);
                if (g && g->run.load()) stop_member(g, id);
            });
        } else {
            obs_log(LOG_WARNING, "[poc] round 6: SPECTRA_POC_MEMBER_STOP_MS wants id@ms, "
                                 "got %s", s);
        }
    }

    obs_log(LOG_INFO,
            "[poc] round 6 started: frontier %s, %d members, %d Hz, channel %d, foreign %d",
            frontier, n, g->rate, kBusChannel, g->foreign_id);
}

void round6_stop(void)
{
    if (!g) return;
    g->run.store(false);
    for (int i = 0; i < g->n_members; ++i) {
        g->member_run[i].store(false);
        if (g->members[i].thread.joinable()) g->members[i].thread.join();
    }
    if (g->bus_thread.joinable()) g->bus_thread.join();
    if (g->census_thread.joinable()) g->census_thread.join();
    if (g->stop_thread.joinable()) g->stop_thread.join();
    // Material that ran out is silence that reads like signal: the blocks keep
    // coming and the census keeps the count it already had. Said here, per
    // member, because a control take whose material is shorter than the take
    // would otherwise hand E3 a noise floor measured partly on zeros.
    for (int i = 0; i < g->n_members; ++i) {
        const std::size_t past = g->members[i].reader->past_end();
        if (past)
            obs_log(LOG_WARNING,
                    "[poc] round 6: member %d ran out of material and delivered %zu "
                    "samples of silence", i, past);
    }
    obs_set_output_source(kBusChannel, nullptr);
    if (g->bus) obs_source_release(g->bus);
    if (g->derive) {
        patch_wav_sizes(g->derive);
        fclose(g->derive);
    }
    if (g->census) fclose(g->census);
    if (g->trace) fclose(g->trace);
    delete g;
    g = nullptr;
}
