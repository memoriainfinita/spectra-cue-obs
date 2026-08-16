// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

// The COM interfaces are forward-declared on purpose: poc-tests builds this
// header without windows.h, and the conversions below are what it tests.
struct IAudioClient;
struct IAudioRenderClient;
struct IMMDevice;
struct IMMDeviceEnumerator;
struct tWAVEFORMATEX;

// 32768, the divisor the decoder uses, so an int16 source round-trips exactly.
// Scaling by 32767 instead moved 98% of samples by one LSB in round 4 and made
// an exact loop look inexact.
inline void convert_to_int16(const float* in, std::int16_t* out, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) {
        float v = in[i] * 32768.0f;
        if (v > 32767.0f) v = 32767.0f;
        if (v < -32768.0f) v = -32768.0f;
        out[i] = static_cast<std::int16_t>(v);
    }
}

inline void convert_to_int32(const float* in, std::int32_t* out, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) {
        double v = static_cast<double>(in[i]) * 2147483648.0;
        if (v > 2147483647.0) v = 2147483647.0;
        if (v < -2147483648.0) v = -2147483648.0;
        out[i] = static_cast<std::int32_t>(v);
    }
}

inline void convert_passthrough(const float* in, float* out, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) out[i] = in[i];
}

// The material is mono and the device almost certainly is not.
inline void spread_to_channels(const float* mono, float* out, std::size_t frames,
                               int channels) {
    for (std::size_t i = 0; i < frames; ++i)
        for (int c = 0; c < channels; ++c) out[i * channels + c] = mono[i];
}

struct WasapiFormat {
    int rate{0};
    int channels{0};
    int bits{0};
    bool is_float{false};
};

// A render client on one explicit endpoint, event-driven, shared or exclusive.
//
// Never opened with AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM: letting Windows
// resample would put its converter between our seam and the device, and B2
// would be counting transients of the Windows resampler. When the mix rate is
// not ours we resample with the Resampler that already exists, which crosses
// the seam with continuous state. Same thing OBS monitoring does
// (libobs/audio-monitoring/win32/wasapi-output.c:191).
class WasapiOutput {
public:
    ~WasapiOutput();

    bool open(const char* device_id, bool exclusive, int rate, int channels);
    WasapiFormat negotiated() const { return format_; }
    std::uint32_t buffer_frames() const { return buffer_frames_; }
    std::uint64_t stream_latency_ns() const { return latency_ns_; }
    bool wait();                          // waits on the device's own event
    std::uint32_t writable_frames();
    bool write(const float* mono, std::uint32_t frames);
    void close();
    const char* last_error() const { return error_; }

private:
    bool activate(const wchar_t* wide_id);

    IMMDeviceEnumerator* enumerator_{nullptr};
    IMMDevice* device_{nullptr};
    IAudioClient* client_{nullptr};
    IAudioRenderClient* render_{nullptr};
    tWAVEFORMATEX* mix_{nullptr};         // owned when shared; CoTaskMemFree'd
    void* event_{nullptr};
    std::uint32_t buffer_frames_{0};
    std::uint64_t latency_ns_{0};
    WasapiFormat format_{};
    std::vector<float> scratch_;          // mono spread to the negotiated channels
    bool exclusive_{false};
    bool com_owned_{false};
    const char* error_{""};
    char error_buf_[64]{};                // for the codes that need formatting
};

// MMCSS class for the thread that feeds the device.
//
// The OBS audio thread already registers as "Audio"
// (libobs/media-io/audio-io.c:209), so the monitoring chain B2 compares against
// already runs at audio priority. Registering ours as "Pro Audio" would measure
// the scheduling class and credit it to the own output. Default is "Audio", the
// same class; "Pro Audio" is a separate take, written up as what it is.
void* mmcss_join(const char* task_name);
void mmcss_leave(void* handle);
