// SPDX-License-Identifier: GPL-3.0
#include "real_child_process.h"

#include "child_guard.h"

#ifndef _WIN32
#include <signal.h>
#include <unistd.h>
#endif

namespace spectra::host {
namespace {

// With what the program started in turn. On Windows the job object ends those
// with OBS; here nothing would, because the group leaves the guard's list as
// soon as its leader ends.
void kill_all(QProcess& proc) {
#ifndef _WIN32
    if (const qint64 pid = proc.processId(); pid > 0) ::kill(-static_cast<pid_t>(pid), SIGKILL);
#endif
    proc.kill();
}

}  // namespace

RealChildProcess::RealChildProcess() {
#ifndef _WIN32
    proc_.setChildProcessModifier([] { ::setpgid(0, 0); });   // see child_guard.h
#endif
    connect(&proc_, &QProcess::started, this, [this] {
        pid_ = static_cast<long long>(proc_.processId());
        guard_child(pid_);
        ProcessEvent e;
        e.kind = ProcessEvent::Kind::started;
        e.pid = pid_;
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
        release_child(pid_);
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
        kill_all(proc_);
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
    if (proc_.state() != QProcess::NotRunning) kill_all(proc_);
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
