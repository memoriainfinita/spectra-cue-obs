// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <cstdio>

// Minimal 16-bit mono wav, written as the file grows.
//
// Lifted verbatim out of poc_audio_source.cpp, where both lived in an anonymous
// namespace and were therefore unreachable from any other translation unit --
// round 6 taps the bus mix from its own file and needs exactly the same header,
// because every analyzer in tools/audio_bench/ already reads it.

inline void write_wav_header(std::FILE* f, int rate) {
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

inline void patch_wav_sizes(std::FILE* f) {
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
