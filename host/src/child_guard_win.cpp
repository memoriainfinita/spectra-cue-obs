// SPDX-License-Identifier: GPL-3.0
#include "child_guard.h"

#include <windows.h>

namespace spectra::host {
namespace {

// One job for the whole module, created on first spawn. Never closed by hand:
// the handle dying with the process is exactly the mechanism being relied on.
HANDLE job_handle() {
    static HANDLE job = [] {
        HANDLE h = CreateJobObjectW(nullptr, nullptr);
        if (!h) return HANDLE(nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(h, JobObjectExtendedLimitInformation, &info, sizeof(info));
        return h;
    }();
    return job;
}

}  // namespace

void guard_child(long long pid) {
    HANDLE job = job_handle();
    if (!job || pid <= 0) return;
    HANDLE proc =
        OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, static_cast<DWORD>(pid));
    if (!proc) return;
    AssignProcessToJobObject(job, proc);
    CloseHandle(proc);
}

void release_child(long long) {}   // a process that ended leaves the job by itself

}  // namespace spectra::host
