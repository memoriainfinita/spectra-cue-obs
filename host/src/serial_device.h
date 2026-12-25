// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <memory>
#include <string>
#include <vector>

#include <spectra_host/serial_port.h>

namespace spectra::host {

// One serial device as the operating system sees it: the only part of a port
// that differs between systems. RealSerialPort owns the threads, the queue and
// the locking; there is one implementation of this per system, and neither
// needs Qt.
//
// read() runs on the reader thread and write() on the writer, at the same time.
// open() and close() are never called while either is running.
class SerialDevice {
public:
    virtual ~SerialDevice() = default;

    // Empty on success, else busy | not_found | denied.
    virtual std::string open(const std::string& path, const SerialConfig& cfg) = 0;

    // Waits for bytes and returns them batched: a read ends on a short gap, not
    // on the first byte. May come back true with nothing in it. False when there
    // will be no more: cancelled (error empty) or the device failed.
    virtual bool read(std::vector<unsigned char>& out, std::string& error) = 0;

    // Bounded: 2000 ms plus one a byte. "timeout" when that runs out, with part
    // of the bytes possibly on the wire, and "closed" when the device is gone.
    virtual bool write(const std::vector<unsigned char>& data, std::string& error) = 0;

    // Ends a read in progress and every later one. From any thread.
    virtual void cancel() = 0;

    virtual void close() = 0;
};

std::unique_ptr<SerialDevice> make_serial_device();
std::vector<SerialPortInfo> list_serial_ports();

// Reads end on a short gap rather than on the first byte: at 115200 baud a read
// that returned whatever arrived first would emit thousands of events a second
// and the queue would spend the busiest moment discarding.
constexpr int kSerialReadGapMs = 20;
constexpr int kSerialReadWindowMs = 50;
constexpr int kSerialReadChunk = 4096;
// A write is allowed a fixed grace plus a per-byte allowance; the point is that
// a device holding flow control off cannot hold the writer forever.
constexpr int kSerialWriteConstMs = 2000;
constexpr int kSerialWritePerByteMs = 1;

}  // namespace spectra::host
