// SPDX-License-Identifier: GPL-3.0
#include "midi_setup.h"

#include <mutex>
#include <set>
#include <string>
#include <vector>

#include <windows.h>
#include <cfgmgr32.h>
#include <mmsystem.h>
// From mmddk.h, which is not in every SDK installation.
#ifndef DRV_QUERYDEVICEINTERFACE
#define DRV_QUERYDEVICEINTERFACE (DRV_RESERVED + 12)
#define DRV_QUERYDEVICEINTERFACESIZE (DRV_RESERVED + 13)
#endif

namespace spectra::host {
namespace {

// Windows spells one path with different capitals in the notice and in the list.
struct NoCase {
    bool operator()(const std::wstring& a, const std::wstring& b) const {
        return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    }
};

std::mutex g_mx;
std::vector<std::wstring> g_moved;   // interfaces that came or went since the last look
HCMNOTIFICATION g_notice = nullptr;
bool g_asked = false;
// Qt main thread only.
unsigned int g_changes = 0;
std::set<std::wstring, NoCase> g_midi;   // the interface of every MIDI port ever listed

// On a thread of the system's: it only takes note.
DWORD CALLBACK on_notice(HCMNOTIFICATION, PVOID, CM_NOTIFY_ACTION action,
                         PCM_NOTIFY_EVENT_DATA data, DWORD) {
    if (action == CM_NOTIFY_ACTION_DEVICEINTERFACEARRIVAL ||
        action == CM_NOTIFY_ACTION_DEVICEINTERFACEREMOVAL) {
        std::lock_guard<std::mutex> lock(g_mx);
        g_moved.emplace_back(data->u.DeviceInterface.SymbolicLink);
    }
    return ERROR_SUCCESS;
}

// The interface behind each listed port. None for a port that has none, like the
// system's own synthesizer.
template <class Handle, class Message>
void add_interfaces(UINT count, Message message, std::set<std::wstring, NoCase>& out) {
    for (UINT i = 0; i < count; ++i) {
        const auto id = reinterpret_cast<Handle>(static_cast<UINT_PTR>(i));
        ULONG bytes = 0;
        if (message(id, DRV_QUERYDEVICEINTERFACESIZE, reinterpret_cast<DWORD_PTR>(&bytes), 0) != MMSYSERR_NOERROR ||
            bytes <= sizeof(wchar_t))
            continue;
        std::vector<wchar_t> path(bytes / sizeof(wchar_t) + 1, L'\0');
        if (message(id, DRV_QUERYDEVICEINTERFACE, reinterpret_cast<DWORD_PTR>(path.data()), bytes) == MMSYSERR_NOERROR)
            out.emplace(path.data());
    }
}

}  // namespace

unsigned int midi_setup_changes() {
    if (!g_asked) {
        g_asked = true;
        // Every class, because which one a MIDI driver answers with is its own
        // business; the comparison below leaves the other devices out.
        CM_NOTIFY_FILTER filter{};
        filter.cbSize = sizeof(filter);
        filter.Flags = CM_NOTIFY_FILTER_FLAG_ALL_INTERFACE_CLASSES;
        filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE;
        if (CM_Register_Notification(&filter, nullptr, on_notice, &g_notice) != CR_SUCCESS) g_notice = nullptr;
    }
    std::vector<std::wstring> moved;
    {
        std::lock_guard<std::mutex> lock(g_mx);
        moved.swap(g_moved);
    }
    // Remembered, not just listed now: while a device goes and comes back there
    // is a moment when its notice is here and the port is not in the list.
    add_interfaces<HMIDIOUT>(midiOutGetNumDevs(), midiOutMessage, g_midi);
    add_interfaces<HMIDIIN>(midiInGetNumDevs(), midiInMessage, g_midi);
    bool ours = false;
    for (const auto& m : moved) ours = ours || g_midi.count(m) != 0;
    if (ours) ++g_changes;
    return g_changes;
}

void midi_setup_stop() {
    // Waits for a notice in progress, so none can arrive once the DLL is gone.
    if (g_notice) CM_Unregister_Notification(g_notice);
    g_notice = nullptr;
}

}  // namespace spectra::host
