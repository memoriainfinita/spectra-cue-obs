// SPDX-License-Identifier: GPL-3.0
#include "loopback_probe.h"

#include <windows.h>

#include <audioclient.h>
#include <mmdeviceapi.h>

#include <cstdio>
#include <cstring>

namespace {

float sample_at(const BYTE* data, std::size_t frame, int channels, const WAVEFORMATEX* fmt) {
    // The capture format is not a choice: shared loopback delivers the engine's
    // mix format, usually float32 but not guaranteed. Converting here keeps the
    // threshold meaning the same thing on every endpoint.
    const std::size_t i = frame * channels;   // first channel only
    if (fmt->wBitsPerSample == 32) {
        bool is_float = fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
        if (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
            const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(fmt);
            is_float = IsEqualGUID(ext->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT) != 0;
        }
        if (is_float) return reinterpret_cast<const float*>(data)[i];
        return reinterpret_cast<const std::int32_t*>(data)[i] / 2147483648.0f;
    }
    if (fmt->wBitsPerSample == 16)
        return reinterpret_cast<const std::int16_t*>(data)[i] / 32768.0f;
    if (fmt->wBitsPerSample == 24) {
        const BYTE* p = data + i * 3;
        std::int32_t v = (p[0] << 8) | (p[1] << 16) | (p[2] << 24);
        return v / 2147483648.0f;
    }
    return 0.0f;
}

}  // namespace

LoopbackProbe::~LoopbackProbe() { stop(); }

bool LoopbackProbe::start(const char* device_id, float threshold, bool keep_samples) {
    stop();
    threshold_ = threshold;
    keep_ = keep_samples;
    floor_peak_ = 0.0f;
    peak_ = 0.0f;
    first_ns_ = 0;
    frames_ = 0;
    samples_.clear();
    armed_.store(false);

    CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                __uuidof(IMMDeviceEnumerator),
                                reinterpret_cast<void**>(&enumerator_)))) {
        error_ = "CoCreateInstance(MMDeviceEnumerator) failed";
        return false;
    }

    wchar_t wide_id[256];
    MultiByteToWideChar(CP_UTF8, 0, device_id, -1, wide_id, 256);
    if (FAILED(enumerator_->GetDevice(wide_id, &device_))) {
        error_ = "GetDevice failed";
        return false;
    }
    if (FAILED(device_->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                 reinterpret_cast<void**>(&client_)))) {
        error_ = "Activate failed";
        return false;
    }
    if (FAILED(client_->GetMixFormat(&mix_)) || !mix_) {
        error_ = "GetMixFormat failed";
        return false;
    }
    rate_ = static_cast<int>(mix_->nSamplesPerSec);
    channels_ = static_cast<int>(mix_->nChannels);

    // Loopback is shared by definition: it takes the mix of the shared engine.
    if (FAILED(client_->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
                                   2000000, 0, mix_, nullptr))) {
        error_ = "Initialize(loopback) failed";
        return false;
    }
    if (FAILED(client_->GetService(__uuidof(IAudioCaptureClient),
                                   reinterpret_cast<void**>(&capture_)))) {
        error_ = "GetService(IAudioCaptureClient) failed";
        return false;
    }
    if (FAILED(client_->Start())) {
        error_ = "Start failed";
        return false;
    }

    run_.store(true);
    thread_ = std::thread(&LoopbackProbe::run, this);
    return true;
}

void LoopbackProbe::arm_expectation() { armed_.store(true); }

void LoopbackProbe::run() {
    // Polled, not event-driven: loopback does not signal the event reliably.
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    while (run_.load()) {
        UINT32 packet = 0;
        if (FAILED(capture_->GetNextPacketSize(&packet)) || packet == 0) {
            Sleep(1);
            continue;
        }
        while (packet > 0 && run_.load()) {
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            UINT64 qpc = 0;
            if (FAILED(capture_->GetBuffer(&data, &frames, &flags, nullptr, &qpc))) break;

            // The QPC position is the device's instant for the first frame of
            // the packet, not the instant we read it: using the latter would
            // put our own polling delay inside the measured latency.
            const std::uint64_t block_ns = qpc100_to_ns(qpc);
            const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;

            for (UINT32 i = 0; i < frames; ++i) {
                const float v = silent ? 0.0f : sample_at(data, i, channels_, mix_);
                const float a = v < 0 ? -v : v;
                if (armed_.load()) {
                    if (a > peak_) peak_ = a;
                    if (first_ns_ == 0 && a > threshold_)
                        first_ns_ = block_ns + static_cast<std::uint64_t>(i) * 1000000000ULL /
                                                   static_cast<std::uint64_t>(rate_);
                } else if (a > floor_peak_) {
                    floor_peak_ = a;
                }
                if (keep_) samples_.push_back(v);
            }
            frames_ += frames;
            capture_->ReleaseBuffer(frames);
            if (FAILED(capture_->GetNextPacketSize(&packet))) break;
        }
    }
}

void LoopbackProbe::stop() {
    run_.store(false);
    if (thread_.joinable()) thread_.join();
    if (client_) client_->Stop();
    if (capture_) {
        capture_->Release();
        capture_ = nullptr;
    }
    if (client_) {
        client_->Release();
        client_ = nullptr;
    }
    if (device_) {
        device_->Release();
        device_ = nullptr;
    }
    if (enumerator_) {
        enumerator_->Release();
        enumerator_ = nullptr;
    }
    if (mix_) {
        CoTaskMemFree(mix_);
        mix_ = nullptr;
    }
}

bool write_wav16(const char* path, const std::vector<float>& mono, int rate) {
    std::FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    const std::uint32_t data_size = static_cast<std::uint32_t>(mono.size() * 2);
    const std::uint32_t riff = data_size + 36;
    const std::uint32_t fmt_size = 16;
    const std::uint16_t pcm = 1, channels = 1, bits = 16, align = 2;
    const std::uint32_t byte_rate = static_cast<std::uint32_t>(rate) * 2;
    std::fwrite("RIFF", 1, 4, f);
    std::fwrite(&riff, 4, 1, f);
    std::fwrite("WAVEfmt ", 1, 8, f);
    std::fwrite(&fmt_size, 4, 1, f);
    std::fwrite(&pcm, 2, 1, f);
    std::fwrite(&channels, 2, 1, f);
    std::fwrite(&rate, 4, 1, f);
    std::fwrite(&byte_rate, 4, 1, f);
    std::fwrite(&align, 2, 1, f);
    std::fwrite(&bits, 2, 1, f);
    std::fwrite("data", 1, 4, f);
    std::fwrite(&data_size, 4, 1, f);
    for (float v : mono) {
        float s = v * 32768.0f;
        if (s > 32767.0f) s = 32767.0f;
        if (s < -32768.0f) s = -32768.0f;
        const std::int16_t q = static_cast<std::int16_t>(s);
        std::fwrite(&q, 2, 1, f);
    }
    std::fclose(f);
    return true;
}
