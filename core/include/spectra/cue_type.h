// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>
#include <spectra/clock.h>
#include <spectra/curve.h>

namespace spectra {

class Cue;  // defined in spectra/cue.h (task 6)

// One inspector field, declared by the cue-type. The UI renders it;
// the core never interprets `key` (spec §2: property descriptor).
struct PropertySpec {
    std::string key;
    std::string label;
    std::string kind;  // "number" | "bool" | "string" | "enum" | "file" | "bus" | "sends"
    nlohmann::json extra;  // kind-specific: min/max, enum values, file filters...
};

struct PropertyDescriptor {
    int schema_version{1};  // versioned like the show file (spec §2)
    std::vector<PropertySpec> properties;
    // Parameter panic fades and plain fade-out act on, if any.
    std::optional<std::string> default_fade_param;
};

// plugin -> core callbacks (spec §1): without on_finished,
// "trigger after end" cannot work.
struct CueTypeCallbacks {
    std::function<void()> on_finished;
    std::function<void(double progress, Ms position)> on_progress;
    std::function<void(const std::string& message)> on_error;
};

// One live playback of a cue. The core may hold several per cue
// (retrigger policy "new instance").
class CueInstance {
public:
    virtual ~CueInstance() = default;
    virtual bool start() = 0;
    virtual void stop() = 0;
    virtual void pause() = 0;   // the cue-type decides how to pause its media
    virtual void resume() = 0;
    virtual void fade_to(const std::string& param, double value, const Curve& curve, Ms duration) = 0;
    // Per-tick heartbeat on the engine thread; engine passes engine time
    // (frozen by global pause). Instances drive fade ramps and progress here.
    virtual void update(Ms engine_now) {}
    // Reposition playback to `position` (playback time from the audible start).
    // Default no-op: metadata-only and instant cue-types ignore it.
    virtual void seek(Ms position) {}
    // Live-edit the projective warp (spec 2026-07-24). Coordinates cross the
    // core/host boundary raw (core cannot see the host CornerPin type):
    // tl.x,tl.y, tr.x,tr.y, br.x,br.y, bl.x,bl.y. Default no-op; only visual
    // cue-types implement it.
    virtual void set_corner_pin(const std::array<double, 8>&) {}
    // Leave a loop and continue into whatever follows it. Cue-types without a
    // loop ignore it. vamping() reports whether the instance is still looping,
    // so a surface can offer the verb only while it applies.
    virtual void devamp() {}
    virtual bool vamping() const { return false; }
    // Loop/play counting for a surface to show progress across passes. total 0 =
    // infinite (no fixed number of passes); total 1 = a single play (not shown).
    // done = passes completed so far.
    virtual int loops_done() const { return 0; }
    virtual int loops_total() const { return 1; }
    // Real in-relative playback position (non-monotonic: a loop jumps it back),
    // for surfaces that map to media time (waveform playhead). nullopt = the
    // instance has no media position; progress falls back to the monotonic one.
    virtual std::optional<Ms> media_position() const { return std::nullopt; }
    // Effective duration (rate, play count, slices applied) reported by the
    // cue-type; nullopt = indefinite / unknown (spec §1).
    virtual std::optional<Ms> duration() const = 0;
};

// core -> plugin contract (spec §1): load/start/stop/pause/resume/fade_to.
// `create_instance` is `load`. Out-of-sequence starts are an Engine concern
// (direct trigger), not a cue-type method.
class CueType {
public:
    virtual ~CueType() = default;
    virtual std::string id() const = 0;
    virtual PropertyDescriptor descriptor() const = 0;
    // Target/params check at load and arm time; false marks the cue broken.
    virtual bool validate(const Cue& cue) const = 0;
    // Effective duration for display (rate, play count, slices applied),
    // computed without loading media. nullopt = unknown / indefinite.
    virtual std::optional<Ms> duration_of(const Cue& cue) const { return std::nullopt; }
    // Params a freshly added cue starts with (spec 3b: add_cue defaults).
    virtual nlohmann::json default_params() const { return nlohmann::json::object(); }
    virtual std::unique_ptr<CueInstance> create_instance(const Cue& cue, CueTypeCallbacks callbacks) = 0;
};

// Own and third-party cue-types register through the same API (spec §2).
class CueTypeRegistry {
public:
    bool register_type(std::shared_ptr<CueType> type) {
        if (!type) return false;
        auto [it, inserted] = types_.emplace(type->id(), std::move(type));
        return inserted;
    }
    CueType* find(const std::string& id) const {
        auto it = types_.find(id);
        return it == types_.end() ? nullptr : it->second.get();
    }
    std::vector<CueType*> all() const {
        std::vector<CueType*> out;
        out.reserve(types_.size());
        for (auto& [id, t] : types_) out.push_back(t.get());
        return out;
    }

private:
    std::map<std::string, std::shared_ptr<CueType>> types_;
};

}  // namespace spectra
