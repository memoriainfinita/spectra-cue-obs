// SPDX-License-Identifier: GPL-3.0
#include "serial_device.h"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/serial/IOSerialKeys.h>

namespace spectra::host {
namespace {

// Takes ownership of value. Empty when it is missing or not a string.
std::string take_string(CFTypeRef value) {
    std::string out;
    if (!value) return out;
    char buf[1024];
    if (CFGetTypeID(value) == CFStringGetTypeID() &&
        CFStringGetCString(static_cast<CFStringRef>(value), buf, sizeof(buf),
                           kCFStringEncodingUTF8))
        out = buf;
    CFRelease(value);
    return out;
}

}  // namespace

// The callout device of each port (/dev/cu.*): its twin /dev/tty.* waits for a
// carrier signal that show gear does not send.
std::vector<SerialPortInfo> list_serial_ports() {
    std::vector<SerialPortInfo> out;
    io_iterator_t it{};
    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching(kIOSerialBSDServiceValue),
                                     &it) != KERN_SUCCESS)
        return out;
    while (const io_object_t port = IOIteratorNext(it)) {
        SerialPortInfo info;
        info.path = take_string(IORegistryEntryCreateCFProperty(
            port, CFSTR(kIOCalloutDeviceKey), kCFAllocatorDefault, 0));
        // The product name belongs to the USB device, some levels up.
        info.name = take_string(IORegistryEntrySearchCFProperty(
            port, kIOServicePlane, CFSTR("USB Product Name"), kCFAllocatorDefault,
            kIORegistryIterateRecursively | kIORegistryIterateParents));
        IOObjectRelease(port);
        if (info.path.empty()) continue;
        if (info.name.empty()) info.name = info.path;
        out.push_back(info);
    }
    IOObjectRelease(it);
    return out;
}

}  // namespace spectra::host
