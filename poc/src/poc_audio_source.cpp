// SPDX-License-Identifier: GPL-3.0
#include "poc_audio_source.h"

#include "decode_to_ram.h"
#include "loop_reader.h"

#include <obs-module.h>
#include <util/platform.h>

#include <windows.h>
#include <timeapi.h>   // timeBeginPeriod; links winmm

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <thread>
#include <vector>

namespace {

constexpr std::size_t kBlock = 1024;   // AUDIO_OUTPUT_FRAMES
constexpr int kLoopStartMs = 1000;
constexpr int kLoopEndMs = 3000;

struct PocSource {
    obs_source_t* source{nullptr};
    bool sink{false};              // bus role: re-injects, does not generate
    DecodedFile file;
    std::vector<float> block;      // out-rate, handed to OBS
    std::vector<float> raw;        // file-rate, what the loop reader fills
    std::unique_ptr<LoopReader> reader;
    std::unique_ptr<Resampler> resampler;
    std::thread thread;
    std::atomic<bool> run{false};
    std::FILE* derive{nullptr};
    std::FILE* trace{nullptr};
    std::uint64_t anchor{0};
    std::uint64_t blocks{0};
    int out_rate{48000};
};

// Minimal 16-bit mono wav header. Sizes are patched in place as the file grows.
void write_wav_header(std::FILE* f, int rate) {
    const std::uint32_t zero = 0;
    const std::uint32_t fmt_size = 16;
    const std::uint16_t pcm = 1, channels = 1, bits = 16;
    const std::uint32_t byte_rate = static_cast<std::uint32_t>(rate) * 2;
    const std::uint16_t align = 2;
    std::fwrite("RIFF", 1, 4, f);
    std::fwrite(&zero, 4, 1, f);
    std::fwrite("WAVEfmt ", 1, 8, f);
    std::fwrite(&fmt_size, 4, 1, f);
    std::fwrite(&pcm, 2, 1, f);
    std::fwrite(&channels, 2, 1, f);
    std::fwrite(&rate, 4, 1, f);
    std::fwrite(&byte_rate, 4, 1, f);
    std::fwrite(&align, 2, 1, f);
    std::fwrite(&bits, 2, 1, f);
    std::fwrite("data", 1, 4, f);
    std::fwrite(&zero, 4, 1, f);
}

void patch_wav_sizes(std::FILE* f) {
    const long end = std::ftell(f);
    if (end < 44) return;
    const std::uint32_t data = static_cast<std::uint32_t>(end - 44);
    const std::uint32_t riff = static_cast<std::uint32_t>(end - 8);
    std::fseek(f, 4, SEEK_SET);
    std::fwrite(&riff, 4, 1, f);
    std::fseek(f, 40, SEEK_SET);
    std::fwrite(&data, 4, 1, f);
    std::fseek(f, end, SEEK_SET);
}

void clock_thread(PocSource* s) {
    // Redundant inside OBS, and kept only so this thread does not depend on
    // someone else's DllMain: libobs already raises the process timer to 1 ms
    // when it loads (platform-windows.c:785, DLL_PROCESS_ATTACH), so it is
    // already raised before any plugin exists. It is refcounted, so asking again
    // costs nothing -- and it does NOT explain the CPU step measured in round 5,
    // which an earlier version of this comment would have suggested.
    timeBeginPeriod(1);
    const std::uint64_t block_ns = kBlock * 1000000000ULL / s->out_rate;
    s->anchor = os_gettime_ns();

    const std::size_t need =
        s->resampler->passthrough() ? kBlock
                                    : kBlock * s->file.rate / s->out_rate + 2;

    while (s->run.load()) {
        // The timestamp comes from a single anchor plus the block number, never
        // from accumulating how long each sleep actually took: accumulating
        // measures our own drift and blames OBS for it.
        const std::uint64_t ts = s->anchor + s->blocks * block_ns;

        // Fill in file-rate samples first, always. Concatenation happens in the
        // file domain so the loop points stay on whole file samples.
        s->reader->fill(s->raw.data(), need);

        // The derivation is tapped HERE, before the resampler, so it is in the
        // file's sample domain -- the only domain where an exact comparison
        // against the source is possible for material at any rate.
        if (s->derive) {
            for (std::size_t i = 0; i < need; ++i) {
                // 32768, matching the divisor the decoder uses, so an int16
                // source round-trips exactly. Scaling by 32767 here instead
                // moved 98% of samples by one LSB -- measured, perfectly
                // symmetric at +1/-1 -- and made an exact loop look inexact.
                float v = s->raw[i] * 32768.0f;
                if (v > 32767.0f) v = 32767.0f;
                if (v < -32768.0f) v = -32768.0f;
                const std::int16_t q = static_cast<std::int16_t>(v);
                std::fwrite(&q, 2, 1, s->derive);
            }
            // Patched as it grows, not only on destroy: if OBS is killed rather
            // than closed, an unpatched header loses the whole take.
            if ((s->blocks % 256) == 0) patch_wav_sizes(s->derive);
        }

        if (s->resampler->passthrough()) {
            for (std::size_t i = 0; i < kBlock; ++i) s->block[i] = s->raw[i];
        } else {
            const std::size_t got =
                s->resampler->process(s->raw.data(), need, s->block.data(), kBlock);
            for (std::size_t i = got; i < kBlock; ++i) s->block[i] = 0.0f;
        }

        if (s->trace) {
            std::fprintf(s->trace, "%llu %llu %lld\n",
                         static_cast<unsigned long long>(s->blocks),
                         static_cast<unsigned long long>(ts),
                         static_cast<long long>(os_gettime_ns()) -
                             static_cast<long long>(ts));
        }

        struct obs_source_audio out = {};
        out.data[0] = reinterpret_cast<const std::uint8_t*>(s->block.data());
        out.frames = static_cast<std::uint32_t>(kBlock);
        out.format = AUDIO_FORMAT_FLOAT_PLANAR;
        out.samples_per_sec = static_cast<std::uint32_t>(s->out_rate);
        out.speakers = SPEAKERS_MONO;
        out.timestamp = ts;
        obs_source_output_audio(s->source, &out);

        ++s->blocks;
        const std::uint64_t next = s->anchor + s->blocks * block_ns;
        const std::uint64_t now = os_gettime_ns();
        if (next > now) os_sleepto_ns(next);
    }
    timeEndPeriod(1);
}

void* create(obs_data_t* settings, obs_source_t* source) {
    // The bus role is a sink: no file, no clock thread, it only re-injects what
    // the member's capture callback hands it. Decided by settings and not by the
    // source name, because whether libobs has set the name by the time create()
    // runs is an assumption this bench should not rest on.
    if (settings && obs_data_get_bool(settings, "sink")) {
        auto* sink = new PocSource();
        sink->source = source;
        sink->sink = true;
        return sink;
    }

    auto* s = new PocSource();
    s->source = source;
    const char* path = getenv("SPECTRA_POC_FILE");
    if (!path || !decode_to_ram(path, s->file)) {
        blog(LOG_WARNING, "[poc] SPECTRA_POC_FILE missing or undecodable");
        delete s;
        return nullptr;
    }
    s->out_rate = static_cast<int>(audio_output_get_sample_rate(obs_get_audio()));
    const std::size_t ls = static_cast<std::size_t>(s->file.rate) * kLoopStartMs / 1000;
    const std::size_t le = static_cast<std::size_t>(s->file.rate) * kLoopEndMs / 1000;
    s->reader.reset(new LoopReader(s->file.samples.data(), s->file.samples.size(), ls, le));
    s->resampler.reset(new Resampler(s->file.rate, s->out_rate, 1));
    s->block.resize(kBlock);
    // Sized for the worst case: a file rate above the mix rate needs more input
    // frames than a block.
    s->raw.resize(kBlock * s->file.rate / s->out_rate + kBlock);

    // Round 5 runs several instances at once and each needs its own trace file.
    // Zero means the single-instance rounds, whose paths stay exactly as they
    // were: an index appended there would break every tool that reads them.
    const int index = settings ? static_cast<int>(obs_data_get_int(settings, "index")) : 0;

    // The derivation is skipped for the multi-instance run on purpose. It writes
    // 97 KB/s from inside the clock thread, and that run exists to produce a CPU
    // figure. What it would have checked -- that a starved thread still delivers
    // correct samples -- the trace already answers: the loop reader shares
    // nothing between instances, so the only thing N can take away is CPU, and
    // CPU loss shows up as lag.
    if (const char* d = getenv("SPECTRA_POC_DERIVE"); d && index == 0) {
        s->derive = fopen(d, "wb");
        // File rate, not out rate: the tap is taken before the resampler.
        if (s->derive) write_wav_header(s->derive, s->file.rate);
    }
    if (const char* t = getenv("SPECTRA_POC_TRACE")) {
        if (index > 0) {
            char path[1024];
            std::snprintf(path, sizeof(path), "%s.%d", t, index);
            s->trace = fopen(path, "w");
        } else {
            s->trace = fopen(t, "w");
        }
    }

    blog(LOG_INFO, "[poc] %d Hz, %zu samples, loop %zu..%zu, out %d Hz",
         s->file.rate, s->file.samples.size(), ls, le, s->out_rate);
    // The thread is NOT started here. See poc_audio_start.
    return s;
}

void destroy(void* data) {
    auto* s = static_cast<PocSource*>(data);
    s->run.store(false);
    if (s->thread.joinable()) s->thread.join();
    if (s->derive) {
        patch_wav_sizes(s->derive);
        fclose(s->derive);
    }
    if (s->trace) fclose(s->trace);
    delete s;
}

const char* get_name(void*) { return "Spectra PoC Audio"; }

struct obs_source_info info = {};   // static storage, matching the other round

}  // namespace

void poc_audio_register() {
    info.id = "spectra_poc_audio";
    info.type = OBS_SOURCE_TYPE_INPUT;
    info.output_flags = OBS_SOURCE_AUDIO;
    info.get_name = get_name;
    info.create = create;
    info.destroy = destroy;
    obs_register_source(&info);
}

void poc_audio_start(obs_source_t* source) {
    if (!source) return;
    auto* s = static_cast<PocSource*>(obs_obj_get_data(source));
    if (!s || s->sink || s->run.load()) return;
    s->run.store(true);
    s->thread = std::thread(clock_thread, s);
    blog(LOG_INFO, "[poc] clock thread started");
}
