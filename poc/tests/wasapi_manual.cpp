// SPDX-License-Identifier: GPL-3.0
//
// The device path outside OBS. It answers the one thing that has to be known
// before any take is worth running: what each endpoint of this machine accepts,
// in shared and in exclusive, and how deep its buffer is.
//
// No libobs on purpose. Bringing OBS in would add its monitoring chain to a
// question that is not about it.
#include "decode_to_ram.h"
#include "loop_reader.h"
#include "wasapi_output.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

int play(const char* device_id, bool exclusive, const char* path, double seconds) {
    DecodedFile file;
    if (!decode_to_ram(path, file)) {
        std::fprintf(stderr, "cannot decode %s\n", path);
        return 1;
    }

    WasapiOutput out;
    if (!out.open(device_id, exclusive, file.rate, 2)) {
        std::fprintf(stderr, "open failed (%s): %s\n", exclusive ? "exclusive" : "shared",
                     out.last_error());
        return 1;
    }

    const WasapiFormat f = out.negotiated();
    std::printf("mode          : %s\n", exclusive ? "exclusive" : "shared");
    std::printf("negotiated    : %d Hz, %d ch, %d bits, %s\n", f.rate, f.channels, f.bits,
                f.is_float ? "float" : "int");
    std::printf("buffer frames : %u  (%.2f ms)\n", out.buffer_frames(),
                1000.0 * out.buffer_frames() / (f.rate ? f.rate : 1));
    std::printf("stream latency: %.2f ms\n", out.stream_latency_ns() / 1000000.0);
    std::printf("file rate     : %d Hz  (%s)\n", file.rate,
                file.rate == f.rate ? "no resampling" : "resampled by us, never by Windows");
    std::fflush(stdout);

    // The whole file is the region: this harness is about the device, not the
    // seam, and looping keeps it sounding for the requested duration.
    LoopReader reader(file.samples.data(), file.samples.size(), 0, file.samples.size());
    Resampler resampler(file.rate, f.rate, 1);

    // MMCSS class "Audio", the same one the OBS audio thread already uses
    // (media-io/audio-io.c:209), so nothing here measures a priority difference.
    void* mmcss = mmcss_join(getenv("SPECTRA_POC_MMCSS"));

    const std::uint32_t total = static_cast<std::uint32_t>(seconds * f.rate);
    std::uint32_t written = 0;
    std::vector<float> mono, raw;
    std::uint32_t underruns = 0;

    while (written < total) {
        if (!out.wait()) {
            std::fprintf(stderr, "device event timed out\n");
            break;
        }
        std::uint32_t want = out.writable_frames();
        if (want == 0) continue;
        if (want > total - written) want = total - written;

        mono.resize(want);
        if (resampler.passthrough()) {
            reader.fill(mono.data(), want);
        } else {
            const std::size_t need = want * file.rate / f.rate + 2;
            raw.resize(need);
            reader.fill(raw.data(), need);
            const std::size_t got = resampler.process(raw.data(), need, mono.data(), want);
            for (std::size_t i = got; i < want; ++i) mono[i] = 0.0f;
        }

        if (!out.write(mono.data(), want)) {
            ++underruns;
            std::fprintf(stderr, "write failed: %s\n", out.last_error());
            break;
        }
        written += want;
    }

    mmcss_leave(mmcss);
    out.close();
    std::printf("written       : %u frames (%.2f s), %u write failures\n", written,
                1.0 * written / (f.rate ? f.rate : 1), underruns);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr,
                     "usage: wasapi_manual <device_id> shared|exclusive [file] [seconds]\n");
        return 2;
    }
    const char* device_id = argv[1];
    const char* mode = argv[2];
    const char* file = argc > 3 ? argv[3] : "material-48000-plain.wav";
    const double seconds = argc > 4 ? std::atof(argv[4]) : 10.0;

    if (std::strcmp(mode, "shared") == 0) return play(device_id, false, file, seconds);
    if (std::strcmp(mode, "exclusive") == 0) return play(device_id, true, file, seconds);
    std::fprintf(stderr, "unknown mode %s\n", mode);
    return 2;
}
