// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace spectra::host {

// What the bus handed over, written before OBS touched it. The mixer, the
// monitoring, the device and the encoder sit downstream of that point, and none
// of them resolve a sample; a claim about which part of the file sounded can
// only be made here.
//
// Mono int16 because that is what the bench analyzers read: compare_derived
// takes a flat array of samples with no de-interleaving.
//
// Quantization matches the PoC tap exactly (poc/src/poc_audio_source.cpp), so
// the two paths can be compared sample for sample: scale by 32768, the divisor
// the decoder uses, clamp, and truncate. Scaling by 32767 instead moved 98% of
// samples by one LSB and made an exact loop look inexact (s108).
// Where a bus's derivation goes, given the base from SPECTRA_DERIVE.
//
// The name is sanitized because bus names are not path components: the default
// one is "Spectra Bus: Main", and a colon in a Windows path opens an alternate
// data stream. Measured -- the derivation went into a stream, and what was left
// on disk was a zero-byte file that read exactly like a tap that never wrote.
//
// Sanitising alone is not enough to tell two buses apart. Windows compares file
// names without case, so "FX" and "fx" are one file: both taps open it with
// "wb" and write at their own offsets, and what is left belongs to neither
// (measured s123 -- a bus with no cues wrote silence over the one that sounded
// and the criterion read a peak of zero). The exact name is therefore folded
// into a short tag that case cannot collapse. A tag and not the whole name: the
// readable part stays, because these files get read out of a temp directory by
// a person.
inline std::string derivation_name_tag(const std::string& bus_name) {
    std::uint32_t h = 2166136261u;   // FNV-1a, 32 bit
    for (unsigned char c : bus_name) {
        h ^= c;
        h *= 16777619u;
    }
    char out[5];
    std::snprintf(out, sizeof(out), "%04x", static_cast<unsigned>(h & 0xffffu));
    return std::string(out);
}

inline std::string derivation_file_name(const std::string& base,
                                        const std::string& bus_name) {
    std::string safe = bus_name;
    for (char& c : safe)
        if (std::strchr("<>:\"/\\|?*", c) != nullptr) c = '_';
    return base + "-" + safe + "-" + derivation_name_tag(bus_name) + ".wav";
}

class DerivationTap {
public:
    DerivationTap(const std::string& path, int rate)
        : f_(std::fopen(path.c_str(), "wb")), rate_(rate) {
        if (f_) write_header();
    }
    ~DerivationTap() {
        if (!f_) return;
        write_header();
        std::fclose(f_);
    }
    DerivationTap(const DerivationTap&) = delete;
    DerivationTap& operator=(const DerivationTap&) = delete;

    explicit operator bool() const { return f_ != nullptr; }

    void write(const float* samples, std::size_t n) {
        if (!f_) return;
        for (std::size_t i = 0; i < n; ++i) {
            float v = samples[i] * 32768.0f;
            if (v > 32767.0f) v = 32767.0f;
            if (v < -32768.0f) v = -32768.0f;
            const std::int16_t q = static_cast<std::int16_t>(v);
            std::fwrite(&q, 2, 1, f_);
        }
        frames_ += n;
        // Patched as it grows, not only on destruction: a take is expensive to
        // set up, and OBS gets killed rather than closed often enough that a
        // header written only at the end would lose whole takes.
        write_header();
        std::fflush(f_);
    }

private:
    void write_header() {
        const std::uint32_t data = static_cast<std::uint32_t>(frames_ * 2);
        unsigned char h[44] = {};
        std::memcpy(h, "RIFF", 4);
        put32(h + 4, 36 + data);
        std::memcpy(h + 8, "WAVEfmt ", 8);
        put32(h + 16, 16);              // PCM chunk size
        put16(h + 20, 1);               // format: PCM
        put16(h + 22, 1);               // channels: mono
        put32(h + 24, static_cast<std::uint32_t>(rate_));
        put32(h + 28, static_cast<std::uint32_t>(rate_) * 2);   // byte rate
        put16(h + 32, 2);               // block align
        put16(h + 34, 16);              // bits per sample
        std::memcpy(h + 36, "data", 4);
        put32(h + 40, data);
        const long back = std::ftell(f_);
        std::fseek(f_, 0, SEEK_SET);
        std::fwrite(h, 1, sizeof h, f_);
        if (back > 0) std::fseek(f_, back, SEEK_SET);
    }
    static void put16(unsigned char* p, std::uint16_t v) {
        p[0] = static_cast<unsigned char>(v & 0xff);
        p[1] = static_cast<unsigned char>(v >> 8);
    }
    static void put32(unsigned char* p, std::uint32_t v) {
        p[0] = static_cast<unsigned char>(v & 0xff);
        p[1] = static_cast<unsigned char>((v >> 8) & 0xff);
        p[2] = static_cast<unsigned char>((v >> 16) & 0xff);
        p[3] = static_cast<unsigned char>(v >> 24);
    }

    std::FILE* f_{nullptr};
    int rate_{48000};
    std::size_t frames_{0};
};

}  // namespace spectra::host
