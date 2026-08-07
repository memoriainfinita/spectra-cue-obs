// SPDX-License-Identifier: GPL-3.0
#include "real_child_process.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace spectra::host {
namespace {

#ifdef _WIN32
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

void adopt(qint64 pid) {
    HANDLE job = job_handle();
    if (!job || pid <= 0) return;
    HANDLE proc =
        OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, static_cast<DWORD>(pid));
    if (!proc) return;
    AssignProcessToJobObject(job, proc);
    CloseHandle(proc);
}
#else
void adopt(qint64) {}
#endif

}  // namespace

RealChildProcess::RealChildProcess() {
    connect(&proc_, &QProcess::started, this, [this] {
        adopt(proc_.processId());
        ProcessEvent e;
        e.kind = ProcessEvent::Kind::started;
        e.pid = static_cast<long long>(proc_.processId());
        emit_event(e);
    });
    connect(&proc_, &QProcess::readyReadStandardOutput, this, [this] {
        const QByteArray bytes = proc_.readAllStandardOutput();
        if (bytes.isEmpty()) return;
        ProcessEvent e;
        e.kind = ProcessEvent::Kind::stdout_data;
        e.data.assign(bytes.begin(), bytes.end());
        emit_event(e);
    });
    connect(&proc_, &QProcess::readyReadStandardError, this, [this] {
        const QByteArray bytes = proc_.readAllStandardError();
        if (bytes.isEmpty()) return;
        ProcessEvent e;
        e.kind = ProcessEvent::Kind::stderr_data;
        e.data.assign(bytes.begin(), bytes.end());
        emit_event(e);
    });
    connect(&proc_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) {
        ProcessEvent e;
        e.kind = ProcessEvent::Kind::exited;
        e.code = code;
        emit_event(e);
    });
    connect(&proc_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
        // A program that does not exist never reaches finished, so a plugin
        // waiting on the exit event would wait forever.
        if (err != QProcess::FailedToStart) return;
        ProcessEvent e;
        e.kind = ProcessEvent::Kind::exited;
        e.code = -1;
        e.error = proc_.errorString().toStdString();
        emit_event(e);
    });
}

RealChildProcess::~RealChildProcess() {
    handler_ = nullptr;   // the capability is going away; do not call back into it
    if (proc_.state() != QProcess::NotRunning) {
        proc_.kill();
        proc_.waitForFinished(2000);
    }
}

void RealChildProcess::start(const std::string& program, const std::vector<std::string>& args,
                             const std::string& cwd) {
    QStringList qargs;
    for (const auto& a : args) qargs << QString::fromStdString(a);
    if (!cwd.empty()) proc_.setWorkingDirectory(QString::fromStdString(cwd));
    proc_.start(QString::fromStdString(program), qargs);
}

bool RealChildProcess::write(const std::vector<unsigned char>& data, std::string& error) {
    if (proc_.state() != QProcess::Running) {
        error = "not running";
        return false;
    }
    const qint64 n = proc_.write(reinterpret_cast<const char*>(data.data()),
                                 static_cast<qint64>(data.size()));
    if (n < 0) {
        error = proc_.errorString().toStdString();
        return false;
    }
    return true;
}

void RealChildProcess::kill() {
    if (proc_.state() != QProcess::NotRunning) proc_.kill();
}

void RealChildProcess::on_event(std::function<void(const ProcessEvent&)> h) {
    handler_ = std::move(h);
}

void RealChildProcess::emit_event(const ProcessEvent& e) {
    if (handler_) handler_(e);
}

std::unique_ptr<ChildProcess> RealChildProcessFactory::create() {
    return std::make_unique<RealChildProcess>();
}

}  // namespace spectra::host
