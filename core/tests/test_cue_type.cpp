// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/cue_type.h>
#include <spectra/curve.h>

using namespace spectra;

namespace {
class MinimalType : public CueType {
public:
    explicit MinimalType(std::string id) : id_(std::move(id)) {}
    std::string id() const override { return id_; }
    PropertyDescriptor descriptor() const override { return {}; }
    bool validate(const Cue&) const override { return true; }
    std::unique_ptr<CueInstance> create_instance(const Cue&, CueTypeCallbacks) override {
        return nullptr;
    }
private:
    std::string id_;
};
}  // namespace

TEST_CASE("registry stores types and rejects duplicate ids", "[cue_type]") {
    CueTypeRegistry reg;
    REQUIRE(reg.register_type(std::make_shared<MinimalType>("audio")));
    REQUIRE_FALSE(reg.register_type(std::make_shared<MinimalType>("audio")));
    REQUIRE(reg.find("audio") != nullptr);
    REQUIRE(reg.find("audio")->id() == "audio");
    REQUIRE(reg.find("missing") == nullptr);
}

TEST_CASE("linear curve is identity", "[cue_type]") {
    Curve c;  // default linear
    REQUIRE(curve_value(c, 0.0) == Catch::Approx(0.0));
    REQUIRE(curve_value(c, 0.5) == Catch::Approx(0.5));
    REQUIRE(curve_value(c, 1.0) == Catch::Approx(1.0));
}

TEST_CASE("ease curves are monotonic and hit the endpoints", "[cue_type]") {
    for (auto shape : {Curve::Shape::ease_in, Curve::Shape::ease_out, Curve::Shape::s_curve}) {
        Curve c;
        c.shape = shape;
        REQUIRE(curve_value(c, 0.0) == Catch::Approx(0.0));
        REQUIRE(curve_value(c, 1.0) == Catch::Approx(1.0));
        double prev = 0.0;
        for (double t = 0.1; t <= 1.0; t += 0.1) {
            double v = curve_value(c, t);
            REQUIRE(v >= prev);
            prev = v;
        }
    }
}

TEST_CASE("custom curve interpolates its control points", "[cue_type]") {
    Curve c;
    c.shape = Curve::Shape::custom;
    c.points = {{0.0, 0.0}, {0.5, 1.0}, {1.0, 1.0}};  // fast attack, hold
    REQUIRE(curve_value(c, 0.25) == Catch::Approx(0.5));
    REQUIRE(curve_value(c, 0.75) == Catch::Approx(1.0));
}
