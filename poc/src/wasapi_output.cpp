// SPDX-License-Identifier: GPL-3.0
#include "wasapi_output.h"

#include <windows.h>

#include <audioclient.h>
#include <avrt.h>
#include <mmdeviceapi.h>

#include <cstdio>
#include <cstring>
#include <vector>

namespace {

constexpr REFERENCE_TIME kHundredNsPerSecond = 10000000;

void fill_extensible(WAVEFORMATEXTENSIBLE& w, int rate, int channels, int bits,
                     bool is_float) {
    w.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    w.Format.nChannels = static_cast<WORD>(channels);
    w.Format.nSamplesPerSec = static_cast<DWORD>(rate);
    w.Format.wBitsPerSample = static_cast<WORD>(bits);
    w.Format.nBlockAlign = static_cast<WORD>(channels * bits / 8);
    w.Format.nAvgBytesPerSec = w.Format.nSamplesPerSec * w.Format.nBlockAlign;
    w.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    w.Samples.wValidBitsPerSample = static_cast<WORD>(bits);
    w.dwChannelMask = channels == 1 ? SPEAKER_FRONT_CENTER
                                    : (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT);
    w.SubFormat = is_float ? KSDATAFORMAT_SUBTYPE_IEEE_FLOAT
                           : KSDATAFORMAT_SUBTYPE_PCM;
}

bool describe(const WAVEFORMATEX* fmt, WasapiFormat& out) {
    if (!fmt) return false;
    out.rate = static_cast<int>(fmt->nSamplesPerSec);
    out.channels = static_cast<int>(fmt->nChannels);
    out.bits = static_cast<int>(fmt->wBitsPerSample);
    if (fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) {
        out.is_float = true;
    } else if (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
        const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(fmt);
        out.is_float = IsEqualGUID(ext->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT) != 0;
    } else {
        out.is_float = false;
    }
    return true;
}

}  // namespace

void* mmcss_join(const char* task_name) {
    DWORD index = 0;
    const char* name = (task_name && *task_name) ? task_name : "Audio";
    wchar_t wide[64];
    MultiByteToWideChar(CP_UTF8, 0, name, -1, wide, 64);
    return AvSetMmThreadCharacteristicsW(wide, &index);
}

void mmcss_leave(void* handle) {
    if (handle) AvRevertMmThreadCharacteristics(handle);
}

WasapiOutput::~WasapiOutput() { close(); }

bool WasapiOutput::activate(const wchar_t* wide_id) {
    // The endpoint is addressed by id and never by "default": the default
    // endpoint moved on its own twice in nine hours (s109), and a take cannot
    // say which endpoint it listened to.
    HRESULT hr = enumerator_->GetDevice(wide_id, &device_);
    if (FAILED(hr)) {
        error_ = "GetDevice failed";
        return false;
    }
    hr = device_->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                           reinterpret_cast<void**>(&client_));
    if (FAILED(hr)) {
        error_ = "Activate failed";
        return false;
    }
    return true;
}

bool WasapiOutput::open(const char* device_id, bool exclusive, int rate, int channels) {
    close();
    exclusive_ = exclusive;

    // COM is initialised on the thread that uses the client, not on the one
    // that constructed the object.
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    com_owned_ = SUCCEEDED(co) && co != S_FALSE;

    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof(IMMDeviceEnumerator),
                                  reinterpret_cast<void**>(&enumerator_));
    if (FAILED(hr)) {
        error_ = "CoCreateInstance(MMDeviceEnumerator) failed";
        return false;
    }

    wchar_t wide_id[256];
    MultiByteToWideChar(CP_UTF8, 0, device_id, -1, wide_id, 256);
    if (!activate(wide_id)) return false;

    const AUDCLNT_SHAREMODE share =
        exclusive ? AUDCLNT_SHAREMODE_EXCLUSIVE : AUDCLNT_SHAREMODE_SHARED;

    WAVEFORMATEXTENSIBLE want = {};
    const WAVEFORMATEX* chosen = nullptr;

    if (!exclusive) {
        // Shared: the format is the mix format and nothing else. Anything we
        // ask for that differs would be resampled by Windows, and B2 would
        // count its transients.
        hr = client_->GetMixFormat(&mix_);
        if (FAILED(hr) || !mix_) {
            error_ = "GetMixFormat failed";
            return false;
        }
        chosen = mix_;
    } else {
        // Exclusive does not negotiate: the endpoint takes the format or the
        // call fails. Candidates in descending fidelity; whatever is accepted
        // is published in negotiated() and belongs in the take's result.
        const struct {
            int bits;
            bool is_float;
        } candidates[] = {{32, true}, {32, false}, {24, false}, {16, false}};
        for (const auto& c : candidates) {
            fill_extensible(want, rate, channels, c.bits, c.is_float);
            WAVEFORMATEX* closest = nullptr;
            hr = client_->IsFormatSupported(share, &want.Format, &closest);
            if (closest) CoTaskMemFree(closest);
            if (hr == S_OK) {
                chosen = &want.Format;
                break;
            }
        }
        if (!chosen) {
            error_ = "no candidate format accepted in exclusive mode";
            return false;
        }
    }

    REFERENCE_TIME def_period = 0, min_period = 0;
    client_->GetDevicePeriod(&def_period, &min_period);
    const REFERENCE_TIME period = exclusive ? min_period : 0;

    hr = client_->Initialize(share, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, period,
                             exclusive ? period : 0, chosen, nullptr);

    if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED) {
        // The WASAPI exclusive-mode contract: take the aligned size, RELEASE
        // the client and activate a fresh one with the duration that size
        // corresponds to. Reinitialising the same client is not allowed.
        UINT32 aligned = 0;
        client_->GetBufferSize(&aligned);
        WAVEFORMATEXTENSIBLE retry = want;
        client_->Release();
        client_ = nullptr;
        device_->Release();
        device_ = nullptr;
        if (!activate(wide_id)) return false;
        const REFERENCE_TIME aligned_period = static_cast<REFERENCE_TIME>(
            kHundredNsPerSecond * static_cast<double>(aligned) / retry.Format.nSamplesPerSec +
            0.5);
        want = retry;
        hr = client_->Initialize(share, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                 aligned_period, aligned_period, &want.Format, nullptr);
        chosen = &want.Format;
    }

    if (FAILED(hr)) {
        std::snprintf(error_buf_, sizeof(error_buf_), "Initialize failed 0x%08lx",
                      static_cast<unsigned long>(hr));
        error_ = error_buf_;
        return false;
    }

    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!event_) {
        error_ = "CreateEvent failed";
        return false;
    }
    hr = client_->SetEventHandle(event_);
    if (FAILED(hr)) {
        error_ = "SetEventHandle failed";
        return false;
    }

    hr = client_->GetService(__uuidof(IAudioRenderClient),
                             reinterpret_cast<void**>(&render_));
    if (FAILED(hr)) {
        error_ = "GetService(IAudioRenderClient) failed";
        return false;
    }

    client_->GetBufferSize(&buffer_frames_);

    REFERENCE_TIME latency = 0;
    if (SUCCEEDED(client_->GetStreamLatency(&latency)))
        latency_ns_ = static_cast<std::uint64_t>(latency) * 100ULL;

    describe(chosen, format_);

    hr = client_->Start();
    if (FAILED(hr)) {
        error_ = "Start failed";
        return false;
    }
    return true;
}

bool WasapiOutput::wait() {
    if (!event_) return false;
    return WaitForSingleObject(event_, 2000) == WAIT_OBJECT_0;
}

std::uint32_t WasapiOutput::writable_frames() {
    if (!client_) return 0;
    // Exclusive event-driven hands over the whole buffer on every event; in
    // shared, only what the engine has already consumed.
    if (exclusive_) return buffer_frames_;
    UINT32 padding = 0;
    if (FAILED(client_->GetCurrentPadding(&padding))) return 0;
    return buffer_frames_ - padding;
}

bool WasapiOutput::write(const float* mono, std::uint32_t frames) {
    if (!render_ || frames == 0) return false;
    BYTE* dst = nullptr;
    if (FAILED(render_->GetBuffer(frames, &dst))) return false;

    const std::size_t n = static_cast<std::size_t>(frames) * format_.channels;
    scratch_.resize(n);
    spread_to_channels(mono, scratch_.data(), frames, format_.channels);

    if (format_.is_float && format_.bits == 32) {
        convert_passthrough(scratch_.data(), reinterpret_cast<float*>(dst), n);
    } else if (format_.bits == 16) {
        convert_to_int16(scratch_.data(), reinterpret_cast<std::int16_t*>(dst), n);
    } else if (format_.bits == 32) {
        convert_to_int32(scratch_.data(), reinterpret_cast<std::int32_t*>(dst), n);
    } else if (format_.bits == 24) {
        // Packed 24: the low three bytes of the 32-bit value, little-endian.
        std::vector<std::int32_t> wide(n);
        convert_to_int32(scratch_.data(), wide.data(), n);
        for (std::size_t i = 0; i < n; ++i) {
            const std::uint32_t v = static_cast<std::uint32_t>(wide[i]) >> 8;
            dst[i * 3 + 0] = static_cast<BYTE>(v & 0xFF);
            dst[i * 3 + 1] = static_cast<BYTE>((v >> 8) & 0xFF);
            dst[i * 3 + 2] = static_cast<BYTE>((v >> 16) & 0xFF);
        }
    } else {
        render_->ReleaseBuffer(frames, AUDCLNT_BUFFERFLAGS_SILENT);
        error_ = "unhandled negotiated format";
        return false;
    }

    return SUCCEEDED(render_->ReleaseBuffer(frames, 0));
}

void WasapiOutput::close() {
    if (client_) client_->Stop();
    if (render_) {
        render_->Release();
        render_ = nullptr;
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
    if (event_) {
        CloseHandle(event_);
        event_ = nullptr;
    }
    if (com_owned_) {
        CoUninitialize();
        com_owned_ = false;
    }
    buffer_frames_ = 0;
    latency_ns_ = 0;
    format_ = WasapiFormat{};
}
