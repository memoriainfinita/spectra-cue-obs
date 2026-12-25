// SPDX-License-Identifier: GPL-3.0
#include "serial_device.h"

#include <windows.h>
// initguid before devguid so GUID_DEVCLASS_PORTS is defined in this object file
// rather than looked for at link time; without it MSVC can answer with an
// LNK2001 that reads like a missing library.
#include <initguid.h>
#include <setupapi.h>
#include <devguid.h>

namespace spectra::host {
namespace {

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
    to.ReadIntervalTimeout = kSerialReadGapMs;
    to.ReadTotalTimeoutConstant = kSerialReadWindowMs;
    to.ReadTotalTimeoutMultiplier = 0;
    to.WriteTotalTimeoutConstant = kSerialWriteConstMs;
    to.WriteTotalTimeoutMultiplier = kSerialWritePerByteMs;
    return SetCommTimeouts(h, &to) != 0;
}

class WinSerialDevice : public SerialDevice {
public:
    WinSerialDevice()
        : cancel_(CreateEventW(nullptr, TRUE, FALSE, nullptr)),
          read_done_(CreateEventW(nullptr, TRUE, FALSE, nullptr)),
          write_done_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}

    ~WinSerialDevice() override {
        close();
        for (HANDLE h : {cancel_, read_done_, write_done_})
            if (h) CloseHandle(h);
    }

    std::string open(const std::string& path, const SerialConfig& cfg) override {
        const std::string dev = "\\\\.\\" + path;
        HANDLE h = CreateFileA(dev.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                               OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (h == INVALID_HANDLE_VALUE) return open_error_name(GetLastError());
        if (!configure(h, cfg)) {
            CloseHandle(h);
            return "denied";
        }
        handle_ = h;
        return "";
    }

    // Its own OVERLAPPED and its own event: reads and writes share the handle
    // from two threads, which is only legal while each operation carries its own.
    bool read(std::vector<unsigned char>& out, std::string& error) override {
        out.resize(kSerialReadChunk);
        OVERLAPPED ov{};
        ov.hEvent = read_done_;
        DWORD n = 0;
        ResetEvent(ov.hEvent);
        if (!ReadFile(handle_, out.data(), kSerialReadChunk, &n, &ov)) {
            if (GetLastError() != ERROR_IO_PENDING) {
                error = "denied";
                return false;
            }
            HANDLE waits[2] = {ov.hEvent, cancel_};
            if (WaitForMultipleObjects(2, waits, FALSE, INFINITE) != WAIT_OBJECT_0) {
                // Waited for: ov and the buffer are the driver's until it is done.
                CancelIoEx(handle_, &ov);
                GetOverlappedResult(handle_, &ov, &n, TRUE);
                return false;
            }
            if (!GetOverlappedResult(handle_, &ov, &n, FALSE)) {
                error = "denied";
                return false;
            }
        }
        out.resize(n);
        return true;
    }

    bool write(const std::vector<unsigned char>& data, std::string& error) override {
        OVERLAPPED ov{};
        ov.hEvent = write_done_;
        std::size_t sent = 0;
        while (sent < data.size()) {
            DWORD n = 0;
            ResetEvent(ov.hEvent);
            if (!WriteFile(handle_, data.data() + sent,
                           static_cast<DWORD>(data.size() - sent), &n, &ov)) {
                if (GetLastError() != ERROR_IO_PENDING ||
                    !GetOverlappedResult(handle_, &ov, &n, TRUE)) {
                    error = "closed";
                    return false;
                }
            }
            // A short write with no error is the timeout expiring: part of the
            // bytes are already on the wire and the plugin has to resync, so it
            // is told a different word than "closed".
            if (n == 0) {
                error = "timeout";
                return false;
            }
            sent += n;
        }
        return true;
    }

    void cancel() override {
        if (cancel_) SetEvent(cancel_);
    }

    void close() override {
        if (handle_ == INVALID_HANDLE_VALUE) return;
        CloseHandle(handle_);
        handle_ = INVALID_HANDLE_VALUE;
    }

private:
    HANDLE handle_{INVALID_HANDLE_VALUE};
    HANDLE cancel_;
    HANDLE read_done_;
    HANDLE write_done_;
};

}  // namespace

std::unique_ptr<SerialDevice> make_serial_device() {
    return std::make_unique<WinSerialDevice>();
}

std::vector<SerialPortInfo> list_serial_ports() {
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
