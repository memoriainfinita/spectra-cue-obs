// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace spectra::host {

struct ProcessEvent {
    enum class Kind { started, stdout_data, stderr_data, exited };
    Kind kind{Kind::started};
    long long pid{0};                  // kind == started
    int code{0};                       // kind == exited
    std::vector<unsigned char> data;   // kind == stdout_data / stderr_data
    std::string error;                 // set when the process could not start
};

// A child process the plugin owns. Everything after start() is an event: a
// spawn that resolves a program name and creates a process is not bounded work
// and must not sit on the Qt thread.
class ChildProcess {
public:
    virtual ~ChildProcess() = default;
    virtual void start(const std::string& program, const std::vector<std::string>& args,
                       const std::string& cwd) = 0;
    virtual bool write(const std::vector<unsigned char>& data, std::string& error) = 0;
    virtual void kill() = 0;
    virtual void on_event(std::function<void(const ProcessEvent&)> h) = 0;
};

class ChildProcessFactory {
public:
    virtual ~ChildProcessFactory() = default;
    virtual std::unique_ptr<ChildProcess> create() = 0;
};

}  // namespace spectra::host
