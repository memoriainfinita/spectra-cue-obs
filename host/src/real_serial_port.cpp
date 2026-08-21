// SPDX-License-Identifier: GPL-3.0
#include "real_serial_port.h"

// initguid before devguid so GUID_DEVCLASS_PORTS is defined in this object file
// rather than looked for at link time; without it MSVC can answer with an
// LNK2001 that reads like a missing library.
#include <initguid.h>
#include <setupapi.h>
#include <devguid.h>

#include <QMetaObject>

namespace spectra::host {
namespace {

// Reads end on a short gap rather than on the first byte: at 115200 baud a read
// that returned whatever arrived first would emit thousands of events a second
// and the queue would spend the busiest moment discarding.
constexpr DWORD kReadGapMs = 20;
constexpr DWORD kReadWindowMs = 50;
// A write is allowed a fixed grace plus a per-byte allowance; the point is that
// a device holding flow control off cannot hold the Qt thread forever.
constexpr DWORD kWriteConstMs = 2000;
constexpr DWORD kWritePerByteMs = 1;
constexpr DWORD kReadChunk = 4096;

std::string open_error_name(DWORD err) {
    if (err == ERROR_ACCESS_DENIED || err == ERROR_SHARING_VIOLATION) return "busy";
    if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) return "not_found";
    return "denied";
}

bool configure(HANDLE h, const SerialConfig& cfg) {
    DCB dcb{};
    dcb.DCBlength = sizeof(dcb);
    if (!GetCommState(h, &dcb)) return false;
    dcb.BaudRate = static_cast<DWORD>(cfg.baud);
    dcb.ByteSize = static_cast<BYTE>(cfg.data_bits);
    dcb.Parity = cfg.parity == "even" ? EVENPARITY
               : cfg.parity == "odd"  ? ODDPARITY
                                      : NOPARITY;
    dcb.fParity = cfg.parity != "none" ? TRUE : FALSE;
    dcb.StopBits = cfg.stop_bits == 2 ? TWOSTOPBITS : ONESTOPBIT;
    dcb.fBinary = TRUE;
    const bool hw = cfg.flow == "hardware";
    const bool sw = cfg.flow == "software";
    dcb.fOutxCtsFlow = hw ? TRUE : FALSE;
    dcb.fRtsControl = hw ? RTS_CONTROL_HANDSHAKE : RTS_CONTROL_ENABLE;
    dcb.fOutX = sw ? TRUE : FALSE;
    dcb.fInX = sw ? TRUE : FALSE;
    dcb.fDtrControl = DTR_CONTROL_ENABLE;
    if (!SetCommState(h, &dcb)) return false;

    COMMTIMEOUTS to{};
    to.ReadIntervalTimeout = kReadGapMs;
    to.ReadTotalTimeoutConstant = kReadWindowMs;
    to.ReadTotalTimeoutMultiplier = 0;
    to.WriteTotalTimeoutConstant = kWriteConstMs;
    to.WriteTotalTimeoutMultiplier = kWritePerByteMs;
    return SetCommTimeouts(h, &to) != 0;
}

}  // namespace

RealSerialPort::RealSerialPort() {
    cancel_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    // Started here and not in open(): a write can be queued against a port whose
    // open is still in flight, and a job with nobody to drain it would sit
    // there forever rather than come back as "closed".
    writer_ = std::thread(&RealSerialPort::write_loop, this);
}

RealSerialPort::~RealSerialPort() {
    stop_ = true;
    if (cancel_) SetEvent(cancel_);
    {
        // Under the write mutex because the reader thread now closes the handle
        // on its way out: without it this can cancel a handle already closed,
        // and by then the number can belong to something else.
        std::lock_guard<std::mutex> lock(write_mutex_);
        if (handle_ != INVALID_HANDLE_VALUE) CancelIoEx(handle_, nullptr);
    }
    queue_cv_.notify_all();
    if (writer_.joinable()) writer_.join();
    if (reader_.joinable()) reader_.join();
    close_handle();
    if (cancel_) CloseHandle(cancel_);
}

void RealSerialPort::close_handle() {
    std::lock_guard<std::mutex> lock(write_mutex_);
    if (handle_ != INVALID_HANDLE_VALUE) {
        CloseHandle(handle_);
        handle_ = INVALID_HANDLE_VALUE;
    }
}

void RealSerialPort::on_event(std::function<void(const SerialEvent&)> h) {
    handler_ = std::move(h);
}

void RealSerialPort::emit_event(const SerialEvent& e) {
    QMetaObject::invokeMethod(this, [this, e]() {
        if (handler_) handler_(e);
    }, Qt::QueuedConnection);
}

void RealSerialPort::open(const std::string& path, const SerialConfig& cfg) {
    reader_ = std::thread(&RealSerialPort::run, this, path, cfg);
}

void RealSerialPort::run(std::string path, SerialConfig cfg) {
    const std::string dev = "\\\\.\\" + path;
    HANDLE h = CreateFileA(dev.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                           OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        emit_event(SerialEvent{SerialEvent::Kind::closed, {}, open_error_name(GetLastError())});
        return;
    }
    if (!configure(h, cfg)) {
        CloseHandle(h);
        emit_event(SerialEvent{SerialEvent::Kind::closed, {}, "denied"});
        return;
    }
    {
        std::lock_guard<std::mutex> lock(write_mutex_);
        handle_ = h;   // published before the announcement, so a write that
                       // follows the open event finds it
    }
    emit_event(SerialEvent{SerialEvent::Kind::open, {}, ""});

    // Its own OVERLAPPED and its own event: reads and writes share the handle
    // from two threads, which is only legal while each operation carries its own.
    OVERLAPPED ov{};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::vector<unsigned char> buf(kReadChunk);
    std::string exit_error;
    while (!stop_) {
        DWORD n = 0;
        ResetEvent(ov.hEvent);
        if (!ReadFile(h, buf.data(), kReadChunk, &n, &ov)) {
            if (GetLastError() != ERROR_IO_PENDING) { exit_error = "denied"; break; }
            HANDLE waits[2] = {ov.hEvent, cancel_};
            const DWORD w = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
            if (w != WAIT_OBJECT_0) { CancelIoEx(h, &ov); break; }
            if (!GetOverlappedResult(h, &ov, &n, FALSE)) { exit_error = "denied"; break; }
        }
        if (n > 0)
            emit_event(SerialEvent{SerialEvent::Kind::data,
                                   std::vector<unsigned char>(buf.begin(), buf.begin() + n),
                                   ""});
    }
    CloseHandle(ov.hEvent);
    // The device goes before the announcement: a closed event has to mean this
    // port no longer holds the device, or the table that reads it hands the path
    // to a second owner while this handle is still open.
    close_handle();
    if (!stop_) emit_event(SerialEvent{SerialEvent::Kind::closed, {}, exit_error});
}

void RealSerialPort::write_async(std::vector<unsigned char> data,
                                 std::function<void(bool, const std::string&)> done) {
    {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        queue_.push_back(WriteJob{std::move(data), std::move(done)});
    }
    queue_cv_.notify_one();
}

void RealSerialPort::write_loop() {
    for (;;) {
        WriteJob job;
        {
            std::unique_lock<std::mutex> lock(queue_mutex_);
            queue_cv_.wait(lock, [this] { return stop_ || !queue_.empty(); });
            // Whatever is still queued is dropped without an answer, on purpose:
            // the port is being torn down, and the capability that would deliver
            // the answer is going with it.
            if (stop_) return;
            job = std::move(queue_.front());
            queue_.pop_front();
        }
        std::string error;
        const bool ok = write_blocking(job.data, error);
        finish_write(std::move(job.done), ok, std::move(error));
    }
}

void RealSerialPort::finish_write(std::function<void(bool, const std::string&)> done, bool ok,
                                  std::string error) {
    if (!done) return;
    // Same crossing the events make, and for the same reason: capability
    // delivery runs on the Qt thread. Qt drops a queued call whose object died
    // first, which is what makes a port torn down mid-write safe here.
    QMetaObject::invokeMethod(this, [done = std::move(done), ok, error = std::move(error)] {
        done(ok, error);
    }, Qt::QueuedConnection);
}

bool RealSerialPort::write_blocking(const std::vector<unsigned char>& data, std::string& error) {
    std::lock_guard<std::mutex> lock(write_mutex_);
    if (handle_ == INVALID_HANDLE_VALUE) { error = "closed"; return false; }
    OVERLAPPED ov{};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::size_t sent = 0;
    bool ok = true;
    while (sent < data.size()) {
        DWORD n = 0;
        ResetEvent(ov.hEvent);
        if (!WriteFile(handle_, data.data() + sent,
                       static_cast<DWORD>(data.size() - sent), &n, &ov)) {
            if (GetLastError() != ERROR_IO_PENDING) { error = "closed"; ok = false; break; }
            if (!GetOverlappedResult(handle_, &ov, &n, TRUE)) {
                error = "closed";
                ok = false;
                break;
            }
        }
        // A short write with no error is the timeout expiring: part of the bytes
        // are already on the wire and the plugin has to resync, so it is told a
        // different word than "closed".
        if (n == 0) { error = "timeout"; ok = false; break; }
        sent += n;
    }
    CloseHandle(ov.hEvent);
    return ok;
}

std::unique_ptr<SerialPort> RealSerialPortFactory::create() {
    return std::make_unique<RealSerialPort>();
}

std::vector<SerialPortInfo> RealSerialPortFactory::list() {
    std::vector<SerialPortInfo> out;
    HKEY key{};
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DEVICEMAP\\SERIALCOMM", 0, KEY_READ,
                      &key) != ERROR_SUCCESS)
        return out;
    for (DWORD i = 0;; ++i) {
        char name[256];
        BYTE value[256];
        DWORD nlen = sizeof(name);
        DWORD vlen = sizeof(value);
        DWORD type = 0;
        if (RegEnumValueA(key, i, name, &nlen, nullptr, &type, value, &vlen) != ERROR_SUCCESS)
            break;
        if (type != REG_SZ) continue;
        // The API does not promise a terminator on the value it hands back.
        if (vlen >= sizeof(value)) vlen = sizeof(value) - 1;
        value[vlen] = 0;
        SerialPortInfo info;
        info.path = reinterpret_cast<const char*>(value);
        info.name = info.path;   // replaced below when the device has a friendly name
        out.push_back(info);
    }
    RegCloseKey(key);

    // Friendly names, best effort: a port with none keeps its path, so name is
    // never empty.
    HDEVINFO set = SetupDiGetClassDevsW(&GUID_DEVCLASS_PORTS, nullptr, nullptr, DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE) return out;
    SP_DEVINFO_DATA dev{};
    dev.cbSize = sizeof(dev);
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &dev); ++i) {
        char friendly[256]{};
        DWORD type = 0;
        if (!SetupDiGetDeviceRegistryPropertyA(set, &dev, SPDRP_FRIENDLYNAME, &type,
                                               reinterpret_cast<PBYTE>(friendly),
                                               sizeof(friendly), nullptr))
            continue;
        const std::string text(friendly);
        for (auto& info : out) {
            // The friendly name carries the port in parentheses, which is how
            // Windows spells it in the device manager.
            if (text.find("(" + info.path + ")") != std::string::npos) info.name = text;
        }
    }
    SetupDiDestroyDeviceInfoList(set);
    return out;
}

}  // namespace spectra::host
