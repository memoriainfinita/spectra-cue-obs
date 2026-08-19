// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra_host/audio_source.h>

#include <algorithm>

namespace spectra::host {

// Every sample equals its own index, so a test can assert exactly which part of
// the file arrived instead of only that something did.
class FakeAudioSource : public AudioSource {
public:
    FakeAudioSource(std::int64_t length, std::uint32_t rate, std::size_t channels)
        : length_(length), rate_(rate), channels_(channels) {}

    std::uint32_t rate() const override { return rate_; }
    std::size_t channels() const override { return channels_; }
    std::int64_t length() const override { return length_; }

    bool seek(std::int64_t index) override {
        if (index < 0 || index > length_) return false;
        pos_ = index;
        ++seeks;
        return true;
    }

    std::size_t read(std::size_t frames, float* const* out) override {
        std::size_t n = static_cast<std::size_t>(std::min<std::int64_t>(
            static_cast<std::int64_t>(frames), length_ - pos_));
        for (std::size_t ch = 0; ch < channels_; ++ch)
            for (std::size_t i = 0; i < n; ++i)
                out[ch][i] = static_cast<float>(pos_ + static_cast<std::int64_t>(i));
        pos_ += static_cast<std::int64_t>(n);
        return n;
    }

    void set_rate(double rate) override { asked_rate = rate; }

    int seeks{0};        // tests assert the reader did not seek when it should not
    double asked_rate{1.0};   // and that varispeed reached the source at all

private:
    std::int64_t length_{0};
    std::int64_t pos_{0};
    std::uint32_t rate_{48000};
    std::size_t channels_{2};
};

}   // namespace spectra::host
