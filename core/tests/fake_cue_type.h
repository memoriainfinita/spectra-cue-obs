// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <memory>
#include <string>
#include <vector>

#include <spectra/cue.h>
#include <spectra/cue_type.h>

// Test double. Instances record every contract call; tests drive
// callbacks by hand to simulate media finishing, progress or errors.
struct FadeCall {
    std::string param;
    double value;
    spectra::Ms duration;
};

class FakeInstance : public spectra::CueInstance {
public:
    FakeInstance(spectra::CueTypeCallbacks cb, std::optional<spectra::Ms> dur)
        : callbacks(std::move(cb)), dur_(dur) {}

    bool start() override { ++starts; return start_result; }
    void stop() override { ++stops; }
    void pause() override { ++pauses; }
    void resume() override { ++resumes; }
    void fade_to(const std::string& param, double value, const spectra::Curve&, spectra::Ms d) override {
        fades.push_back({param, value, d});
    }
    std::optional<spectra::Ms> duration() const override { return dur_; }

    void finish() { callbacks.on_finished(); }
    void fail(const std::string& msg) { callbacks.on_error(msg); }

    spectra::CueTypeCallbacks callbacks;
    int starts{0}, stops{0}, pauses{0}, resumes{0};
    bool start_result{true};
    std::vector<FadeCall> fades;

private:
    std::optional<spectra::Ms> dur_;
};

class FakeCueType : public spectra::CueType {
public:
    std::string id() const override { return "fake"; }
    spectra::PropertyDescriptor descriptor() const override {
        spectra::PropertyDescriptor d;
        d.schema_version = 1;
        d.properties = {{"volume", "Volume", "number", {}}};
        d.default_fade_param = "volume";
        return d;
    }
    bool validate(const spectra::Cue& cue) const override { return valid; }
    std::optional<spectra::Ms> duration_of(const spectra::Cue&) const override {
        return instance_duration;
    }
    std::unique_ptr<spectra::CueInstance> create_instance(
        const spectra::Cue& cue, spectra::CueTypeCallbacks cb) override {
        if (throw_on_create) throw std::runtime_error("create failed");
        auto inst = std::make_unique<FakeInstance>(std::move(cb), instance_duration);
        inst->start_result = start_result;
        last = inst.get();
        created.push_back(inst.get());
        return inst;
    }

    bool valid{true};
    bool throw_on_create{false};
    bool start_result{true};
    std::optional<spectra::Ms> instance_duration{spectra::Ms{1000}};
    FakeInstance* last{nullptr};
    std::vector<FakeInstance*> created;
};
