// SPDX-License-Identifier: GPL-3.0
#include <wav_fixtures.h>

#include <atomic>
#include <cstdio>
#include <string>
#include <vector>

namespace spectra::host {

namespace {

void put_u32(std::vector<unsigned char>& v, std::uint32_t x) {
    v.push_back(static_cast<unsigned char>(x & 0xff));
    v.push_back(static_cast<unsigned char>((x >> 8) & 0xff));
    v.push_back(static_cast<unsigned char>((x >> 16) & 0xff));
    v.push_back(static_cast<unsigned char>((x >> 24) & 0xff));
}

void put_u16(std::vector<unsigned char>& v, std::uint16_t x) {
    v.push_back(static_cast<unsigned char>(x & 0xff));
    v.push_back(static_cast<unsigned char>((x >> 8) & 0xff));
}

void put_tag(std::vector<unsigned char>& v, const char* tag) {
    for (int i = 0; i < 4; ++i) v.push_back(static_cast<unsigned char>(tag[i]));
}

std::filesystem::path write_wav(const std::string& stem, std::uint32_t rate,
                                std::uint16_t channels, const std::vector<std::int16_t>& samples) {
    const std::uint32_t data_bytes = static_cast<std::uint32_t>(samples.size() * 2);
    std::vector<unsigned char> bytes;
    bytes.reserve(44 + data_bytes);
    put_tag(bytes, "RIFF");
    put_u32(bytes, 36 + data_bytes);
    put_tag(bytes, "WAVE");
    put_tag(bytes, "fmt ");
    put_u32(bytes, 16);
    put_u16(bytes, 1);          // PCM
    put_u16(bytes, channels);
    put_u32(bytes, rate);
    put_u32(bytes, rate * channels * 2);
    put_u16(bytes, static_cast<std::uint16_t>(channels * 2));
    put_u16(bytes, 16);
    put_tag(bytes, "data");
    put_u32(bytes, data_bytes);

    static std::atomic<int> serial{0};
    auto path = std::filesystem::temp_directory_path() /
                (stem + "-" + std::to_string(serial.fetch_add(1)) + ".wav");
    std::FILE* f = std::fopen(path.string().c_str(), "wb");
    if (!f) return {};
    std::fwrite(bytes.data(), 1, bytes.size(), f);
    std::fwrite(samples.data(), 2, samples.size(), f);
    std::fclose(f);
    return path;
}

}   // namespace

std::filesystem::path write_ramp_wav(std::uint32_t rate, std::uint16_t channels,
                                     std::int64_t frames) {
    std::vector<std::int16_t> samples;
    samples.reserve(static_cast<std::size_t>(frames) * channels);
    for (std::int64_t i = 0; i < frames; ++i) {
        const std::int16_t v = static_cast<std::int16_t>(i % 32768);
        for (std::uint16_t ch = 0; ch < channels; ++ch) samples.push_back(v);
    }
    return write_wav("spectra-ramp-" + std::to_string(rate) + "-" + std::to_string(channels),
                     rate, channels, samples);
}

std::filesystem::path write_silence_wav_with_spike(std::uint32_t rate, std::uint16_t channels,
                                                   std::int64_t frames, std::int64_t spike_at) {
    std::vector<std::int16_t> samples(static_cast<std::size_t>(frames) * channels, 0);
    if (spike_at >= 0 && spike_at < frames)
        for (std::uint16_t ch = 0; ch < channels; ++ch)
            samples[static_cast<std::size_t>(spike_at) * channels + ch] = 32767;
    return write_wav("spectra-spike-" + std::to_string(rate) + "-" + std::to_string(channels),
                     rate, channels, samples);
}

}   // namespace spectra::host
