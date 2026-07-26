// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/image_cue.h>

#include <spectra_host/corner_pin.h>
#include <spectra_host/fade_ramp.h>
#include <spectra_host/fadeout.h>
#include <spectra_host/geometry_params.h>

#include <array>
#include <filesystem>

namespace spectra::host {

using spectra::Ms;

namespace {
class ImageCueInstance : public spectra::CueInstance {
public:
    // No callbacks: the engine drives the image's end via duration_override and
    // an image emits no progress, so the instance has no use for them.
    ImageCueInstance(ObsBackend& obs, ChannelPool& pool, std::string file, GeometryParams geom,
                     std::optional<spectra::FadeSpec> fade_in,
                     std::optional<spectra::FadeSpec> fade_out,
                     std::optional<spectra::Ms> duration_override)
        : obs_(obs), pool_(pool), file_(std::move(file)), geom_(geom),
          fade_in_(fade_in), fade_out_(fade_out), duration_override_(duration_override),
          last_opacity_(geom.opacity) {}

    ~ImageCueInstance() override { stop(); }

    bool start() override {
        auto ch = pool_.acquire();
        if (!ch) return false;                       // pool exhausted -> cue broken
        channel_ = *ch;
        handle_ = obs_.create_image_source("spectra_image", file_);
        if (!handle_) { pool_.release(channel_); channel_ = -1; return false; }
        obs_.set_geometry(handle_, geom_);
        obs_.set_corner_pin(handle_, geom_.corners);
        obs_.set_opacity(handle_, geom_.opacity);
        last_opacity_ = geom_.opacity;
        obs_.set_output_channel(channel_, handle_);
        if (fade_in_ && fade_in_->duration > Ms{0}) {
            obs_.set_opacity(handle_, 0.0);
            last_opacity_ = 0.0;
            opacity_fade_.arm(0.0, geom_.opacity, fade_in_->curve, fade_in_->duration);
        }
        return true;
    }

    void stop() override {
        if (channel_ >= 0) {
            obs_.set_output_channel(channel_, SourceHandle{});
            pool_.release(channel_);
            channel_ = -1;
        }
        if (handle_) { obs_.release_source(handle_); handle_ = SourceHandle{}; }
    }

    void pause() override { paused_ = true; }
    void resume() override { paused_ = false; opacity_fade_.reseat(); have_last_now_ = false; }
    void set_corner_pin(const std::array<double, 8>& c) override {
        geom_.corners = {{c[0], c[1]}, {c[2], c[3]}, {c[4], c[5]}, {c[6], c[7]}};
        if (handle_) obs_.set_corner_pin(handle_, geom_.corners);
    }

    void fade_to(const std::string& param, double value, const spectra::Curve& curve,
                 Ms duration) override {
        if (param != "opacity" || !handle_) return;
        opacity_fade_.arm(last_opacity_, value, curve, duration);
    }

    void update(Ms now) override {
        if (paused_ || !handle_) return;
        if (!have_last_now_) { last_now_ = now; have_last_now_ = true; }
        Ms delta = now - last_now_;
        last_now_ = now;
        if (delta < Ms{0}) delta = Ms{0};
        elapsed_ += delta;
        double base_op = last_opacity_;
        if (opacity_fade_.active()) { base_op = opacity_fade_.advance(now); last_opacity_ = base_op; }
        double fo = 1.0;
        if (fade_out_ && fade_out_->duration > Ms{0} && duration_override_ && *duration_override_ > Ms{0}) {
            long long remaining = (*duration_override_ - elapsed_).count();
            fo = fadeout_gain(remaining, fade_out_->duration.count(), fade_out_->curve);
        }
        double shown = base_op * fo;
        if (shown != last_shown_opacity_) {
            obs_.set_opacity(handle_, shown);
            last_shown_opacity_ = shown;
        }
    }

    // The engine drives the on-screen end via the cue's duration_override; the
    // instance reports no duration of its own.
    std::optional<Ms> duration() const override { return std::nullopt; }

private:
    ObsBackend& obs_;
    ChannelPool& pool_;
    std::string file_;
    GeometryParams geom_;
    std::optional<spectra::FadeSpec> fade_in_;
    std::optional<spectra::FadeSpec> fade_out_;
    std::optional<spectra::Ms> duration_override_;
    Ms elapsed_{0};
    Ms last_now_{0};
    bool have_last_now_{false};
    double last_shown_opacity_{-1.0};
    int channel_{-1};
    SourceHandle handle_{};
    bool paused_{false};
    double last_opacity_{1.0};
    FadeRamp opacity_fade_;
};
}  // namespace

spectra::PropertyDescriptor ImageCueType::descriptor() const {
    spectra::PropertyDescriptor d;
    d.default_fade_param = "opacity";
    d.properties = {
        {"file", "Image file", "file", {{"filters", "*.png *.jpg *.jpeg *.bmp *.gif *.webp"}}},
        {"x", "X (px)", "number", {}},
        {"y", "Y (px)", "number", {}},
        {"scale", "Scale (x)", "number", {{"min", 0.0}}},
        {"rotation", "Rotation (deg)", "number", {}},
        {"opacity", "Opacity (0-1)", "number", {{"min", 0.0}, {"max", 1.0}}},
        {"anchor", "Anchor", "enum",
         {{"values", {"top_left", "top_center", "top_right", "center_left", "center",
                      "center_right", "bottom_left", "bottom_center", "bottom_right"}}}},
        {"fill", "Fill mode", "enum", {{"values", {"fit", "fill", "stretch"}}}},
    };
    return d;
}

nlohmann::json ImageCueType::default_params() const {
    return {{"x", 0.0}, {"y", 0.0}, {"scale", 1.0}, {"rotation", 0.0},
            {"opacity", 1.0}, {"anchor", "center"}, {"fill", "fit"}};
}

bool ImageCueType::validate(const spectra::Cue& cue) const {
    if (cue.target.empty()) return false;
    std::error_code ec;
    return std::filesystem::exists(cue.target, ec);
}

std::unique_ptr<spectra::CueInstance> ImageCueType::create_instance(
    const spectra::Cue& cue, spectra::CueTypeCallbacks) {
    GeometryParams g = geometry_params_from_cue(cue);
    return std::make_unique<ImageCueInstance>(obs_, pool_, cue.target, g, cue.fade_in,
                                              cue.fade_out, cue.duration_override);
}

}  // namespace spectra::host
