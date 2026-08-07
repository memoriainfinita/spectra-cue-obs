// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <memory>

#include <QObject>
#include <QProcess>

#include <spectra_host/child_process.h>

namespace spectra::host {

// QProcess on the Qt thread: start() returns immediately and everything else
// arrives as a signal, which is the shape the seam wants.
//
// Every child is put in one process-wide job object that kills its members when
// the last handle closes. The capability kills children when their owner goes
// away, but that path needs this process to still be running. If the host is
// terminated -- a crash, or the task manager -- the job handle closes with it
// and the OS ends the children, which is the only thing that can. Without it a
// plugin that spawned a long running tool would leave it behind with nothing
// able to address it.
//
// Known limit, stated rather than papered over: the child is assigned to the
// job from the started handler, so a process that spawns its own children and
// exits inside that window leaves grandchildren outside the job. Closing it
// needs a suspended launch instead of QProcess, which is a bigger change than
// the risk warrants today.
class RealChildProcess : public QObject, public ChildProcess {
    Q_OBJECT
public:
    RealChildProcess();
    ~RealChildProcess() override;
    void start(const std::string& program, const std::vector<std::string>& args,
               const std::string& cwd) override;
    bool write(const std::vector<unsigned char>& data, std::string& error) override;
    void kill() override;
    void on_event(std::function<void(const ProcessEvent&)> h) override;

private:
    void emit_event(const ProcessEvent& e);

    QProcess proc_;
    std::function<void(const ProcessEvent&)> handler_;
};

class RealChildProcessFactory : public ChildProcessFactory {
public:
    std::unique_ptr<ChildProcess> create() override;
};

}  // namespace spectra::host
