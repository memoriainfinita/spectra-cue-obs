// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <vector>

struct SwrContext;

struct DecodedFile {
    std::vector<float> samples;   // first channel only, file rate, no resampling
    int rate{0};
    int channels{0};
};

// Whole file into memory. Deliberate: streaming from disk is a product concern
// and would put I/O inside the clock measurement this bench exists to make.
bool decode_to_ram(const char* path, DecodedFile& out);

// Rate conversion applied AFTER the loop concatenation, never reset at a seam:
// its filter crosses the seam with continuous state. Resampling before
// concatenating would put the loop points on fractional output samples, which
// loses the precision exactly where it is being claimed.
struct Resampler {
    Resampler(int in_rate, int out_rate, int channels);
    ~Resampler();
    Resampler(const Resampler&) = delete;
    Resampler& operator=(const Resampler&) = delete;
    std::size_t process(const float* in, std::size_t in_frames, float* out, std::size_t out_cap);
    bool passthrough() const { return swr_ == nullptr; }

private:
    SwrContext* swr_{nullptr};
    int channels_{1};
};
