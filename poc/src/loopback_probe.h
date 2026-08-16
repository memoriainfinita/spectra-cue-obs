// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <thread>
#include <vector>

struct IAudioCaptureClient;
struct IAudioClient;
struct IMMDevice;
struct IMMDeviceEnumerator;
struct tWAVEFORMATEX;

// IAudioCaptureClient hands back a QPC position in 100 ns units, and
// os_gettime_ns is QueryPerformanceCounter converted to ns
// (libobs/util/platform-windows.c). The two are the same clock, which is the
// whole reason the GO stamp and the sound stamp can be subtracted.
//
// That is the assumption B3 rests on: if OBS ever changes clock, B3 lies in
// silence. The test on this function is what fixes it in writing.
inline std::uint64_t qpc100_to_ns(std::uint64_t qpc100) { return qpc100 * 100ULL; }

// Instant, in the os_gettime_ns domain, of the first sample past the threshold.
// Zero means no sample crossed it -- a silent take is a failure, not a zero.
inline std::uint64_t first_over(const float* block, std::size_t n, float threshold,
                                std::uint64_t block_ns, int rate) {
    for (std::size_t i = 0; i < n; ++i) {
        if (block[i] > threshold || block[i] < -threshold)
            return block_ns + static_cast<std::uint64_t>(i) * 1000000000ULL / rate;
    }
    return 0;
}

// Loopback capture of one endpoint, polled on its own thread.
//
// The probe converts the QPC itself and never calls os_gettime_ns: no test
// executable here links libobs, and one call would drag the whole link in.
class LoopbackProbe {
public:
    ~LoopbackProbe();

    bool start(const char* device_id, float threshold, bool keep_samples = false);
    // Peak seen between start() and arm_expectation(): the floor OF THIS take.
    // The threshold is set against it and not against a hand-written number:
    // the floor depends on the endpoint (median 135 on Synaptics against 19 on
    // HDMI in round 4).
    float floor_peak() const { return floor_peak_; }
    void arm_expectation();       // closes the floor window and starts looking
    std::uint64_t first_sound_ns() const { return first_ns_; }
    float peak() const { return peak_; }
    std::size_t frames_captured() const { return frames_; }
    int rate() const { return rate_; }
    const std::vector<float>& samples() const { return samples_; }
    void stop();
    const char* last_error() const { return error_; }

private:
    void run();

    IMMDeviceEnumerator* enumerator_{nullptr};
    IMMDevice* device_{nullptr};
    IAudioClient* client_{nullptr};
    IAudioCaptureClient* capture_{nullptr};
    tWAVEFORMATEX* mix_{nullptr};
    std::thread thread_;
    std::atomic<bool> run_{false};
    std::atomic<bool> armed_{false};
    float threshold_{0.0f};
    float floor_peak_{0.0f};
    float peak_{0.0f};
    std::uint64_t first_ns_{0};
    std::size_t frames_{0};
    int rate_{0};
    int channels_{0};
    bool keep_{false};
    std::vector<float> samples_;   // first channel only, when keep_ is set
    const char* error_{""};
};

// Minimal 16-bit mono wav, for takes that have to be listened to or analysed
// with the tools that already exist.
bool write_wav16(const char* path, const std::vector<float>& mono, int rate);
