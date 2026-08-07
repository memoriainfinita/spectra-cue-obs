// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <spectra_host/child_process.h>

namespace spectra::host {

struct FakeProcessState {
    struct Launch {
        std::string program;
        std::vector<std::string> args;
        std::string cwd;
    };
    std::vector<Launch> launches;
    std::vector<std::vector<unsigned char>> writes;
    int kills{0};
    std::vector<std::function<void(const ProcessEvent&)>> handlers;

    void fire(std::size_t idx, const ProcessEvent& e) {
        if (idx < handlers.size() && handlers[idx]) handlers[idx](e);
    }
};

class FakeChildProcess : public ChildProcess {
public:
    FakeChildProcess(FakeProcessState* st, std::size_t idx) : st_(st), idx_(idx) {}
    void start(const std::string& program, const std::vector<std::string>& args,
               const std::string& cwd) override {
        st_->launches.push_back({program, args, cwd});
    }
    bool write(const std::vector<unsigned char>& data, std::string& error) override {
        (void)error;
        st_->writes.push_back(data);
        return true;
    }
    void kill() override { ++st_->kills; }
    void on_event(std::function<void(const ProcessEvent&)> h) override {
        if (st_->handlers.size() <= idx_) st_->handlers.resize(idx_ + 1);
        st_->handlers[idx_] = std::move(h);
    }

private:
    FakeProcessState* st_;
    std::size_t idx_;
};

class FakeChildProcessFactory : public ChildProcessFactory {
public:
    explicit FakeChildProcessFactory(FakeProcessState* st) : st_(st) {}
    std::unique_ptr<ChildProcess> create() override {
        return std::make_unique<FakeChildProcess>(st_, next_++);
    }

private:
    FakeProcessState* st_;
    std::size_t next_{0};
};

}  // namespace spectra::host
