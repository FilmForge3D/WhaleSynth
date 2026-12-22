// Guard rail from the H2 glide finding (engine plan E27): a vibrato whose peak slope
// (2 pi rate depth) exceeds the glide speed stalls the glide on every wave and makes audible
// quasi-steps that the references do not have. Every test unit and every unit of every
// shipped profile is checked; deliberate exceptions are listed with their reason.
//
// The check covers the profile's variation ranges, not only the
// unit as written: the song grammar draws every repetition from them, so the weakest glide that
// can occur (glide percent at its minimum, duration at its maximum, the inner contour points
// moved to widen the steepest segment) must still outrun the strongest vibrato that can occur
// (vibrato percent at its maximum).

#include <whale_profiles/profile_loader.hpp>

#include <whale_engine/test_units.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using whale_engine::ContourSettings;
using whale_engine::UnitVariation;

// The grammar's smallest gap between contour points (song_grammar.cpp MIN_POINT_GAP) and
// smallest percent factor (MIN_VARIATION_FACTOR).
constexpr double MIN_POINT_GAP = 0.01;
constexpr double MIN_VARIATION_FACTOR = 0.01;

// Below this mean speed (st/s) a segment counts as held, not as a glide; the analysis uses
// the same limit (similarity.MIN_GLIDE_SPEED).
constexpr double MIN_GLIDE_SPEED = 1.0;

// Test units are never varied by the grammar.
UnitVariation no_variation() {
    UnitVariation variation;
    variation.duration_percent = 0.0;
    variation.pitch_semitones = 0.0;
    variation.formant_percent = 0.0;
    return variation;
}

struct Exception {
    std::string_view unit;
    std::string_view reason;
};

// Units allowed to keep a vibrato steeper than their glide.
constexpr Exception EXCEPTIONS[] = {
    {"squeak_rise",
     "no hand excerpt; the squeak type events that glide wobble at ratios 1.5-8, so no "
     "deviation from the reference is measured (H2b listening decides)"},
    {"whistle_long",
     "N8b narwhal: the Uummannaq whistles waver about 0.5 st at 1-2 Hz over an almost flat "
     "contour, so the wobble is the call itself, not a stalled glide (N8b listening approved)"},
    {"leopard_low_first",
     "N13b leopard seal: the low double trill is one flat tone pulsed and wobbled 22 times a second "
     "in the clip; its only glide is the small step in the middle"},
};

// Mean speed (st/s) of the steepest segment, as written (zero variation).
struct GlideSpeeds {
    double base = 0.0;   // the unit as written
    double worst = 0.0;  // slowest the steepest segment can become under the variation ranges
    double best = 0.0;   // fastest it can become
};

// Bounds of the steepest segment's speed. For every segment the lowest speed over all draws is
// its semitone span at the smallest glide factor over its longest duration; the steepest
// segment is at least as fast as each of them, so the largest of those bounds is a valid
// lower bound for every draw. The turning point widens only the segments that touch an end
// point (the inner points move together). `best` mirrors this upwards.
GlideSpeeds glide_speeds(const ContourSettings& contour, const UnitVariation& variation) {
    const double slowest_factor = std::max(1.0 - variation.glide_percent / 100.0, MIN_VARIATION_FACTOR);
    const double fastest_factor = 1.0 + variation.glide_percent / 100.0;
    const double longest = contour.duration_s * (1.0 + variation.duration_percent / 100.0);
    const double shortest = contour.duration_s * std::max(1.0 - variation.duration_percent / 100.0,
                                                          MIN_VARIATION_FACTOR);
    const std::size_t last = contour.point_count - 1;
    GlideSpeeds speeds;
    for (std::size_t index = 1; index <= last; ++index) {
        const auto& from = contour.points[index - 1];
        const auto& to = contour.points[index];
        const double width = to.time - from.time;
        if (width <= 0.0) {
            continue;
        }
        const bool is_movable = contour.point_count > 2 && (index == 1 || index == last);
        const double shift = is_movable ? variation.turning_point : 0.0;
        const double widest = std::min(width + shift, 1.0 - MIN_POINT_GAP);
        const double narrowest = is_movable ? std::max(width - shift, MIN_POINT_GAP) : width;
        const double span = std::abs(to.semitones - from.semitones);
        speeds.base = std::max(speeds.base, span / (width * contour.duration_s));
        speeds.worst = std::max(speeds.worst, span * slowest_factor / (widest * longest));
        speeds.best = std::max(speeds.best, span * fastest_factor / (narrowest * shortest));
    }
    return speeds;
}

// Peak slope (st/s) of the vibrato at its deepest draw (vibrato percent at its maximum).
double vibrato_peak_slope(const ContourSettings& contour, const UnitVariation& variation) {
    return 2.0 * std::numbers::pi * contour.vibrato_rate_hz * contour.vibrato_depth_semitones *
           (1.0 + variation.vibrato_percent / 100.0);
}

bool is_exception(std::string_view unit) {
    for (const auto& exception : EXCEPTIONS) {
        if (exception.unit == unit) {
            return true;
        }
    }
    return false;
}

struct NamedContour {
    std::string name;
    ContourSettings contour;
    UnitVariation variation;
};

std::vector<NamedContour> all_contours() {
    std::vector<NamedContour> found;
    for (const auto& unit : whale_engine::test_units()) {
        found.push_back({"test/" + std::string(unit.name), unit.contour, no_variation()});
    }
    for (const auto& id : whale_profiles::embedded_profile_ids()) {
        const auto result = whale_profiles::load_embedded_profile(id);
        REQUIRE(result.profile.has_value());
        for (std::size_t index = 0; index < result.profile->units.size(); ++index) {
            const auto unit = result.profile->unit(index);
            found.push_back({std::string(id) + "/" + std::string(unit.name), unit.contour,
                             result.profile->units[index].variation});
        }
    }
    return found;
}

std::string_view unit_name(std::string_view qualified) {
    return qualified.substr(qualified.find('/') + 1);
}

}  // namespace

TEST_CASE("vibrato never stalls a glide", "[glide]") {
    std::vector<std::string> stalled;
    for (const auto& [name, contour, variation] : all_contours()) {
        const GlideSpeeds speeds = glide_speeds(contour, variation);
        // A unit that is held as written but can become a glide under its variation counts too.
        if (speeds.best < MIN_GLIDE_SPEED || is_exception(unit_name(name))) {
            continue;
        }
        const double slope = vibrato_peak_slope(contour, variation);
        if (slope >= speeds.worst) {
            stalled.push_back(name + " (vibrato up to " + std::to_string(slope) +
                              " st/s, glide down to " + std::to_string(speeds.worst) + " st/s)");
        }
    }
    for (const auto& entry : stalled) {
        UNSCOPED_INFO(entry);
    }
    CHECK(stalled.empty());
}

TEST_CASE("the worst-case glide speed brackets the unit as written", "[glide]") {
    ContourSettings contour;
    contour.duration_s = 2.0;
    contour.point_count = 3;
    contour.points[0] = {0.0, 0.0, whale_engine::CurveShape::exponential};
    contour.points[1] = {0.25, 4.0, whale_engine::CurveShape::exponential};
    contour.points[2] = {1.0, 2.0, whale_engine::CurveShape::exponential};
    const auto neutral = glide_speeds(contour, no_variation());
    CHECK(neutral.base == neutral.worst);
    CHECK(neutral.base == neutral.best);
    CHECK(neutral.base == Catch::Approx(8.0));  // 4 st in 0.25 * 2 s

    UnitVariation varied = no_variation();
    varied.duration_percent = 20.0;
    varied.glide_percent = 25.0;
    varied.turning_point = 0.25;
    const auto speeds = glide_speeds(contour, varied);
    CHECK(speeds.worst < speeds.base);
    CHECK(speeds.best > speeds.base);
    // Worst: 4 st * 0.75 over (0.25 + 0.25) * 2 s * 1.2; best: 4 st * 1.25 over 0.01 * 2 s * 0.8.
    CHECK(speeds.worst == Catch::Approx(3.0 / (0.5 * 2.0 * 1.2)));
    CHECK(speeds.best == Catch::Approx(5.0 / (0.01 * 2.0 * 0.8)));
}

TEST_CASE("every glide exception names an existing unit", "[glide]") {
    const auto contours = all_contours();
    for (const auto& exception : EXCEPTIONS) {
        INFO(exception.unit);
        bool is_found = false;
        for (const auto& entry : contours) {
            is_found = is_found || unit_name(entry.name) == exception.unit;
        }
        CHECK(is_found);
        CHECK_FALSE(exception.reason.empty());
    }
}
