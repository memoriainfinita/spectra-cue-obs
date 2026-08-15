// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <array>
#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <spectra/cue.h>
#include <spectra/cue_type.h>

// Test double. The recorder (FakeInstance) holds every contract call count
// and the cue-type callbacks; tests drive callbacks by hand to simulate
// media finishing, progress or errors. The recorder is owned by the
// FakeCueType and outlives the engine's CueInstance, so tests can read call
// counts even after the instance has been reaped.
struct FadeCall {
    std::string param;
    double value;
    spectra::Ms duration;
};

class FakeInstance {
public:
    FakeInstance(spectra::CueTypeCallbacks cb, std::optional<spectra::Ms> dur)
        : callbacks(std::move(cb)), dur(dur) {}

    void finish() { callbacks.on_finished(); }
    void fail(const std::string& msg) { callbacks.on_error(msg); }

    spectra::CueTypeCallbacks callbacks;
    int starts{0}, stops{0}, pauses{0}, resumes{0}, devamps{0};
    bool start_result{true};
    bool vamping_flag{false};
    int loops_done_v{0};
    int loops_total_v{1};
    std::optional<spectra::Ms> media_pos_v;
    std::vector<FadeCall> fades;
    std::optional<spectra::Ms> dur;
    spectra::Ms last_update_{0};
    std::atomic<int> updates{0};      // read from another thread while the engine runs
    bool progress_on_update{false};   // see FakeProxy::update
    std::vector<spectra::Ms> seeks;
    std::vector<std::array<double, 8>> corner_pins;
};

// Non-owning forwarder handed to the engine; the engine owns this and may
// destroy it on reap, but the recorder it points to lives on in FakeCueType.
class FakeProxy : public spectra::CueInstance {
public:
    explicit FakeProxy(std::shared_ptr<FakeInstance> rec) : rec_(std::move(rec)) {}

    bool start() override { ++rec_->starts; return rec_->start_result; }
    void stop() override { ++rec_->stops; }
    void pause() override { ++rec_->pauses; }
    void resume() override { ++rec_->resumes; }
    void fade_to(const std::string& param, double value, const spectra::Curve&, spectra::Ms d) override {
        rec_->fades.push_back({param, value, d});
    }
    void update(spectra::Ms t) override {
        rec_->last_update_ = t;
        ++rec_->updates;
        // Opt-in: the media instances report progress on every tick, and that
        // callback goes back through the marshaler. Reproducing it here is what
        // lets a test see the loop feeding itself.
        if (rec_->progress_on_update && rec_->callbacks.on_progress)
            rec_->callbacks.on_progress(0.0, t);
    }
    void seek(spectra::Ms position) override { rec_->seeks.push_back(position); }
    void set_corner_pin(const std::array<double, 8>& c) override { rec_->corner_pins.push_back(c); }
    void devamp() override { ++rec_->devamps; }
    bool vamping() const override { return rec_->vamping_flag; }
    int loops_done() const override { return rec_->loops_done_v; }
    int loops_total() const override { return rec_->loops_total_v; }
    std::optional<spectra::Ms> media_position() const override { return rec_->media_pos_v; }
    std::optional<spectra::Ms> duration() const override { return rec_->dur; }

private:
    std::shared_ptr<FakeInstance> rec_;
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
        auto rec = std::make_shared<FakeInstance>(std::move(cb), instance_duration);
        rec->start_result = start_result;
        rec->progress_on_update = progress_on_update;
        owned.push_back(rec);
        last = rec.get();
        last_cue = cue;   // snapshot handed to the instance (fade_in overrides etc.)
        created.push_back(rec.get());
        return std::make_unique<FakeProxy>(rec);
    }

    bool valid{true};
    bool throw_on_create{false};
    bool start_result{true};
    bool progress_on_update{false};
    std::optional<spectra::Ms> instance_duration{spectra::Ms{1000}};
    FakeInstance* last{nullptr};
    spectra::Cue last_cue;
    std::vector<FakeInstance*> created;
    std::vector<std::shared_ptr<FakeInstance>> owned;
};
