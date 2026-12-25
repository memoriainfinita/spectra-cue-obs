// SPDX-License-Identifier: GPL-3.0
#include "serial_device.h"

#include <algorithm>
#include <cerrno>
#include <chrono>

#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#ifdef __APPLE__
#include <IOKit/serial/ioss.h>
#endif

namespace spectra::host {
namespace {

using Clock = std::chrono::steady_clock;

std::string open_error_name(int err) {
    if (err == EBUSY) return "busy";
    if (err == ENOENT || err == ENXIO || err == ENODEV) return "not_found";
    return "denied";
}

int ms_left(Clock::time_point deadline) {
    const auto left =
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
    return static_cast<int>(std::max<long long>(0, left));
}

#ifndef __APPLE__
bool standard_speed(int baud, speed_t& out) {
    switch (baud) {
        case 1200: out = B1200; return true;
        case 2400: out = B2400; return true;
        case 4800: out = B4800; return true;
        case 9600: out = B9600; return true;
        case 19200: out = B19200; return true;
        case 38400: out = B38400; return true;
        case 57600: out = B57600; return true;
        case 115200: out = B115200; return true;
        case 230400: out = B230400; return true;
        default: return false;
    }
}
#endif

bool configure(int fd, const SerialConfig& cfg) {
    termios t{};
    if (tcgetattr(fd, &t) != 0) return false;
    cfmakeraw(&t);
    t.c_cflag |= CLOCAL | CREAD;
    t.c_cflag &= ~static_cast<tcflag_t>(CSIZE | PARENB | PARODD | CSTOPB | CRTSCTS);
    switch (cfg.data_bits) {
        case 5: t.c_cflag |= CS5; break;
        case 6: t.c_cflag |= CS6; break;
        case 7: t.c_cflag |= CS7; break;
        default: t.c_cflag |= CS8; break;
    }
    if (cfg.parity != "none") t.c_cflag |= PARENB;
    if (cfg.parity == "odd") t.c_cflag |= PARODD;
    if (cfg.stop_bits == 2) t.c_cflag |= CSTOPB;
    if (cfg.flow == "hardware") t.c_cflag |= CRTSCTS;
    t.c_iflag &= ~static_cast<tcflag_t>(IXON | IXOFF | IXANY);
    if (cfg.flow == "software") t.c_iflag |= IXON | IXOFF;
    t.c_cc[VMIN] = 0;
    t.c_cc[VTIME] = 0;
#ifdef __APPLE__
    // tcsetattr only takes the classic speeds; the driver call after it takes
    // any the hardware can do, 250000 included.
    cfsetspeed(&t, B9600);
    if (tcsetattr(fd, TCSANOW, &t) != 0) return false;
    speed_t speed = static_cast<speed_t>(cfg.baud);
    if (ioctl(fd, IOSSIOSPEED, &speed) == 0) return true;
    // Only IOKit's serial driver knows that call. A pseudo-terminal does not,
    // and takes any speed the plain way.
    if (errno != ENOTTY) return false;
    return cfsetspeed(&t, speed) == 0 && tcsetattr(fd, TCSANOW, &t) == 0;
#else
    speed_t speed{};
    if (!standard_speed(cfg.baud, speed) || cfsetspeed(&t, speed) != 0) return false;
    return tcsetattr(fd, TCSANOW, &t) == 0;
#endif
}

class PosixSerialDevice : public SerialDevice {
public:
    PosixSerialDevice() {
        if (pipe(cancel_) != 0) cancel_[0] = cancel_[1] = -1;
        for (int fd : cancel_)
            if (fd != -1) fcntl(fd, F_SETFD, FD_CLOEXEC);
    }

    ~PosixSerialDevice() override {
        close();
        for (int fd : cancel_)
            if (fd != -1) ::close(fd);
    }

    std::string open(const std::string& path, const SerialConfig& cfg) override {
        if (cancel_[0] == -1) return "denied";
        const int fd = ::open(path.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
        if (fd == -1) return open_error_name(errno);
        // Nobody else can open it from here on, as on Windows.
        if (!isatty(fd) || ioctl(fd, TIOCEXCL) != 0 || !configure(fd, cfg)) {
            ::close(fd);
            return "denied";
        }
        fd_ = fd;
        return "";
    }

    bool read(std::vector<unsigned char>& out, std::string& error) override {
        out.clear();
        const Wait first = wait(POLLIN, -1);
        if (first == Wait::cancelled) return false;
        if (first == Wait::failed) {
            error = "denied";
            return false;
        }
        const auto deadline = Clock::now() + std::chrono::milliseconds(kSerialReadWindowMs);
        unsigned char buf[kSerialReadChunk];
        while (out.size() < static_cast<std::size_t>(kSerialReadChunk)) {
            const ssize_t n = ::read(fd_, buf, kSerialReadChunk - out.size());
            if (n > 0) {
                out.insert(out.end(), buf, buf + n);
            } else if (n == 0 || (errno != EAGAIN && errno != EINTR)) {
                // Readable with nothing to read is a device that went away. What
                // was already read is delivered first; the next call fails.
                if (!out.empty()) return true;
                error = "denied";
                return false;
            }
            const int left = std::min(kSerialReadGapMs, ms_left(deadline));
            if (left == 0 || wait(POLLIN, left) != Wait::ready) break;
        }
        return true;
    }

    bool write(const std::vector<unsigned char>& data, std::string& error) override {
        const auto deadline =
            Clock::now() + std::chrono::milliseconds(
                               kSerialWriteConstMs +
                               kSerialWritePerByteMs * static_cast<long long>(data.size()));
        std::size_t sent = 0;
        while (sent < data.size()) {
            const ssize_t n = ::write(fd_, data.data() + sent, data.size() - sent);
            if (n > 0) {
                sent += static_cast<std::size_t>(n);
                continue;
            }
            if (n == -1 && errno != EAGAIN && errno != EINTR) return fail("closed", error);
            const Wait w = wait(POLLOUT, ms_left(deadline));
            if (w == Wait::cancelled || w == Wait::failed) return fail("closed", error);
            // Ready is no promise: a line held by flow control can say so and
            // still take nothing, so the limit counts and the retry is paced.
            if (ms_left(deadline) == 0) return fail("timeout", error);
            if (pause(2)) return fail("closed", error);
        }
        // write() only hands the bytes to the kernel, and the answer is about
        // the wire. tcdrain would say so, but it has no limit: a device holding
        // flow control off would keep it here for good.
        for (;;) {
            int queued = 0;
            if (ioctl(fd_, TIOCOUTQ, &queued) != 0) return fail("closed", error);
            if (queued == 0) return true;
            if (ms_left(deadline) == 0) return fail("timeout", error);
            if (pause(2)) return fail("closed", error);
        }
    }

    // Written and never read, so it stays readable for every later wait.
    void cancel() override {
        const char one = 1;
        if (cancel_[1] != -1 && ::write(cancel_[1], &one, 1) == -1) return;
    }

    void close() override {
        if (fd_ == -1) return;
        // Closing a terminal waits for its output, and nothing says it will go.
        tcflush(fd_, TCIOFLUSH);
        ioctl(fd_, TIOCNXCL);
        ::close(fd_);
        fd_ = -1;
    }

private:
    enum class Wait { ready, timeout, cancelled, failed };

    Wait wait(short what, int ms) {
        pollfd p[2] = {{fd_, what, 0}, {cancel_[0], POLLIN, 0}};
        for (;;) {
            const int n = poll(p, 2, ms);
            if (n == -1 && errno == EINTR) continue;
            if (n == -1) return Wait::failed;
            if (n == 0) return Wait::timeout;
            if (p[1].revents) return Wait::cancelled;
            return p[0].revents & what ? Wait::ready : Wait::failed;
        }
    }

    // True when it was cut short by a cancel.
    bool pause(int ms) {
        pollfd stop{cancel_[0], POLLIN, 0};
        return poll(&stop, 1, ms) > 0;
    }

    // What did not go out is dropped, so the next write does not send it late.
    bool fail(const char* why, std::string& error) {
        tcflush(fd_, TCOFLUSH);
        error = why;
        return false;
    }

    int fd_{-1};
    int cancel_[2]{-1, -1};
};

}  // namespace

std::unique_ptr<SerialDevice> make_serial_device() {
    return std::make_unique<PosixSerialDevice>();
}

}  // namespace spectra::host
