// SPDX-License-Identifier: GPL-3.0
// Exercises the POSIX serial device and the child guard without OBS, Qt or a
// serial port: a pseudo-terminal stands in for the device. See run.sh.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../../host/src/child_guard.h"
#include "../../host/src/serial_device.h"

using namespace spectra::host;
using Bytes = std::vector<unsigned char>;
using namespace std::chrono;

static int failures = 0;

static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "FAIL", what);
    if (!ok) ++failures;
}

struct Pty {
    int fd{posix_openpt(O_RDWR | O_NOCTTY)};
    std::string path;
    Pty() {
        grantpt(fd);
        unlockpt(fd);
        path = ptsname(fd);
    }
    ~Pty() { hang_up(); }
    void hang_up() {
        if (fd != -1) ::close(fd);
        fd = -1;
    }
    void put(const Bytes& b) { check(::write(fd, b.data(), b.size()) == ssize_t(b.size()), "  far end wrote"); }
    Bytes take(int ms) {
        Bytes out;
        pollfd p{fd, POLLIN, 0};
        while (poll(&p, 1, ms) > 0 && (p.revents & POLLIN)) {
            unsigned char b[4096];
            const ssize_t n = ::read(fd, b, sizeof b);
            if (n <= 0) break;
            out.insert(out.end(), b, b + n);
        }
        return out;
    }
};

static long long ms_since(steady_clock::time_point t) {
    return duration_cast<milliseconds>(steady_clock::now() - t).count();
}

#ifdef __APPLE__
// macOS accepts TIOCEXCL on a pseudo-terminal and does not enforce it, so this
// needs a port of the real serial driver. The debug console is part of the
// system and has nothing attached; no other port is touched.
static void exclusive_on_real_port(const SerialConfig& cfg) {
    const char* path = "/dev/cu.debug-console";
    if (geteuid() == 0 || access(path, F_OK) != 0) {
        std::printf("SKIP a second open is busy: needs %s and a normal user\n", path);
        return;
    }
    auto dev = make_serial_device();
    const bool opened = dev->open(path, cfg).empty();
    check(opened, "a real port opens");
    if (!opened) return;
    check(make_serial_device()->open(path, cfg) == "busy", "a second open is busy");
    dev->close();
    check(make_serial_device()->open(path, cfg).empty(), "and it is free after closing");
}
#endif

// Writes with the far end reading meanwhile, as a device does: on macOS the
// bytes count as queued until it has taken them, and write() waits for that.
static bool write_read(SerialDevice& dev, Pty& far, const Bytes& data, Bytes& arrived, std::string& error) {
    std::thread reader([&] { arrived = far.take(200); });
    const bool ok = dev.write(data, error);
    reader.join();
    return ok;
}

static void serial() {
    std::string error;
    Bytes in;
    SerialConfig cfg;
    cfg.baud = 115200;
    check(make_serial_device()->open("/dev/cu.not-there", cfg) == "not_found", "a missing port is not_found");
    check(make_serial_device()->open("/dev/null", cfg) == "denied", "something that is no terminal is denied");

    Pty far;
    auto dev = make_serial_device();
    const bool opened = dev->open(far.path, cfg).empty();
    check(opened, "opens");
    if (!opened) return;   // a read on a closed device would wait for good
#ifdef __APPLE__
    exclusive_on_real_port(cfg);
#else
    if (geteuid() != 0)
        check(make_serial_device()->open(far.path, cfg) == "busy", "a second open is busy");
#endif

    // Every byte value: nothing may be taken as a control character or translated.
    Bytes all;
    for (int i = 0; i < 256; ++i) all.push_back(static_cast<unsigned char>(i));
    Bytes arrived;
    check(write_read(*dev, far, all, arrived, error), "writes");
    check(arrived == all, "all 256 byte values arrive untouched");
    far.put(all);
    check(dev->read(in, error) && in == all, "and are read back in one batch");

    far.put({1});
    std::this_thread::sleep_for(milliseconds(5));
    far.put({2});
    check(dev->read(in, error) && in == Bytes({1, 2}), "bytes 5 ms apart come together");

    auto start = steady_clock::now();
    std::thread stop([&] { std::this_thread::sleep_for(milliseconds(200)); dev->cancel(); });
    const bool more = dev->read(in, error);
    stop.join();
    check(!more && error.empty() && ms_since(start) < 1000, "cancel ends a waiting read, with no error");
    check(!dev->read(in, error), "and every later one");
    dev->close();

    dev = make_serial_device();
    check(dev->open(far.path, cfg).empty(), "the port is free again after closing");
    dev->close();

    cfg.flow = "software";
    dev = make_serial_device();
    check(dev->open(far.path, cfg).empty(), "opens with software flow control");
    far.put({0x13});   // XOFF
    std::this_thread::sleep_for(milliseconds(100));
    start = steady_clock::now();
    error.clear();
    check(!dev->write({'o', 'l', 'd'}, error) && error == "timeout", "a held write times out");
    check(ms_since(start) >= 1900 && ms_since(start) < 3000, "after about 2 s");
    far.put({0x11});   // XON
    std::this_thread::sleep_for(milliseconds(100));
    check(write_read(*dev, far, {'n', 'e', 'w'}, arrived, error), "and the next one goes through");
    check(arrived == Bytes({'n', 'e', 'w'}), "without the bytes that were given up");

    std::thread leave([&] { std::this_thread::sleep_for(milliseconds(200)); far.hang_up(); });
    error.clear();
    check(!dev->read(in, error) && error == "denied", "a device that goes away ends the read with an error");
    leave.join();
    start = steady_clock::now();
    dev.reset();
    check(ms_since(start) < 500, "and closing it does not hang");
}

static pid_t child_with_grandchild(int report) {
    const pid_t pid = fork();
    if (pid == 0) {
        setpgid(0, 0);
        const pid_t inner = fork();
        if (inner == 0) {
            execlp("sleep", "sleep", "600", nullptr);
            _exit(1);
        }
        if (::write(report, &inner, sizeof inner) != ssize_t(sizeof inner)) _exit(1);
        execlp("sleep", "sleep", "600", nullptr);
        _exit(1);
    }
    return pid;
}

static bool alive(pid_t pid) { return ::kill(pid, 0) == 0; }

static void guard() {
    int p[2];
    if (pipe(p) != 0) return check(false, "pipe");
    const pid_t host = fork();
    if (host == 0) {   // stands in for OBS
        for (int i = 0; i < 3; ++i) {
            const pid_t c = child_with_grandchild(p[1]);
            guard_child(c);
            if (i == 1) release_child(c);
            if (::write(p[1], &c, sizeof c) != ssize_t(sizeof c)) _exit(1);
        }
        for (;;) pause();
    }
    pid_t got[6]{};
    for (auto& g : got)
        if (::read(p[0], &g, sizeof g) != ssize_t(sizeof g)) return check(false, "pids");
    // Which of each pair came first is a race; both belong to the same trio.
    std::this_thread::sleep_for(milliseconds(300));
    bool up = true;
    for (pid_t g : got) up = up && alive(g);
    check(up, "three children with a child each are running");
    ::kill(host, SIGKILL);
    waitpid(host, nullptr, 0);
    std::this_thread::sleep_for(milliseconds(700));
    int left = 0;
    for (pid_t g : got) left += alive(g);
    check(left == 2, "killing the host ends the guarded ones and spares the released one");
    for (pid_t g : got) ::kill(g, SIGKILL);
}

#ifndef __APPLE__
namespace spectra::host {
std::vector<SerialPortInfo> list_serial_ports() { return {}; }
}
#endif

int main() {
    std::setbuf(stdout, nullptr);
    serial();
    guard();
    for (const auto& p : list_serial_ports()) std::printf("port %s  %s\n", p.path.c_str(), p.name.c_str());
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures != 0;
}
