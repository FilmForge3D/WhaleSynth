// PitchContour: endpoints, monotonic segments for every curve shape, jitter bounds, jumps.
#include <whale_engine/pitch_contour.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <cmath>

using namespace whale_engine;

namespace {

constexpr double TICK_S = 32.0 / 48000.0;

ContourSettings _plain_settings(CurveShape shape) {
    ContourSettings settings;
    settings.points[0] = {0.0, 0.0, shape};
    settings.points[1] = {0.6, 14.0, shape};
    settings.points[2] = {1.0, 10.0, shape};
    settings.point_count = 3;
    settings.base_hz = 300.0;
    settings.duration_s = 1.2;
    settings.vibrato_depth_semitones = 0.0;
    settings.jitter_fraction = 0.0;
    return settings;
}

}  // namespace

TEST_CASE("Curve hits its breakpoints and is monotonic per segment") {
    for (const CurveShape shape : {CurveShape::linear, CurveShape::exponential, CurveShape::bezier}) {
        CAPTURE(static_cast<int>(shape));
        const ContourSettings settings = _plain_settings(shape);
        const std::span<const Breakpoint> points(settings.points.data(), settings.point_count);
        CHECK_THAT(curve_semitones(points, 0.0), Catch::Matchers::WithinAbs(0.0, 1e-9));
        CHECK_THAT(curve_semitones(points, 0.6), Catch::Matchers::WithinAbs(14.0, 1e-9));
        CHECK_THAT(curve_semitones(points, 1.0), Catch::Matchers::WithinAbs(10.0, 1e-9));
        double previous = curve_semitones(points, 0.0);
        for (int step = 1; step <= 1000; ++step) {
            const double value = curve_semitones(points, step / 1000.0);
            if (step <= 600) {
                REQUIRE(value >= previous - 1e-9);
            } else {
                REQUIRE(value <= previous + 1e-9);
            }
            previous = value;
        }
    }
}

TEST_CASE("Contour without modulation follows the curve in Hz") {
    PitchContour contour;
    contour.start(_plain_settings(CurveShape::exponential), 1);
    double frequency = 0.0;
    while (contour.elapsed_s() < 1.2) {
        frequency = contour.advance(TICK_S);
    }
    CHECK_THAT(frequency, Catch::Matchers::WithinRel(semitones_to_hz(300.0, 10.0), 1e-6));
}

TEST_CASE("Jitter stays within its fraction") {
    ContourSettings settings = _plain_settings(CurveShape::exponential);
    settings.jitter_fraction = 0.01;
    PitchContour contour;
    contour.start(settings, 9);
    double largest = 0.0;
    while (contour.elapsed_s() < 1.2) {
        const double frequency = contour.advance(TICK_S);
        largest = std::max(largest, std::abs(frequency / contour.curve_hz() - 1.0));
    }
    CHECK(largest <= 0.01 + 1e-12);
    CHECK(largest > 0.002);
}

TEST_CASE("Vibrato fades in and out, register jumps reach the jump interval") {
    ContourSettings settings = _plain_settings(CurveShape::exponential);
    settings.vibrato_depth_semitones = 1.0;
    settings.jump_rate_per_s = 4.0;
    settings.jump_semitones = 12.0;
    PitchContour contour;
    contour.start(settings, 4);
    const double first = contour.advance(TICK_S);
    CHECK_THAT(first / contour.curve_hz(), Catch::Matchers::WithinAbs(1.0, 0.01));
    double highest_ratio = 0.0;
    while (contour.elapsed_s() < 1.2) {
        const double frequency = contour.advance(TICK_S);  // sequenced: advance moves curve_hz
        highest_ratio = std::max(highest_ratio, frequency / contour.curve_hz());
    }
    CHECK(highest_ratio > 1.9);       // an octave jump happened
    CHECK(highest_ratio < 2.0 * std::exp2(1.0 / 12.0) + 1e-9);
}

TEST_CASE("Same seed repeats the contour exactly") {
    ContourSettings settings = _plain_settings(CurveShape::bezier);
    settings.jitter_fraction = 0.005;
    settings.jump_rate_per_s = 2.0;
    PitchContour first;
    PitchContour second;
    first.start(settings, 77);
    second.start(settings, 77);
    for (int tick = 0; tick < 1000; ++tick) {
        REQUIRE(first.advance(TICK_S) == second.advance(TICK_S));
    }
}

TEST_CASE("N4: a 16-point curve hits every breakpoint", "[whistle]") {
    ContourSettings settings;
    settings.point_count = MAX_BREAKPOINTS;
    REQUIRE(MAX_BREAKPOINTS == 16);
    for (std::size_t index = 0; index < MAX_BREAKPOINTS; ++index) {
        const double semitones = (index % 2 == 0 ? 1.0 : -1.0) * static_cast<double>(index);
        settings.points[index] = {static_cast<double>(index) / 15.0, semitones, CurveShape::bezier};
    }
    const std::span<const Breakpoint> points(settings.points.data(), settings.point_count);
    for (const Breakpoint& point : points) {
        CHECK_THAT(curve_semitones(points, point.time), Catch::Matchers::WithinAbs(point.semitones, 1e-9));
    }
    settings.base_hz = 8000.0;
    settings.duration_s = 1.5;
    settings.jitter_fraction = 0.0;
    PitchContour contour;
    contour.start(settings, 3);
    while (contour.elapsed_s() < 1.5 - 1e-9) {
        contour.advance(TICK_S);
    }
    CHECK_THAT(contour.curve_hz(), Catch::Matchers::WithinRel(semitones_to_hz(8000.0, 15.0 * -1.0), 1e-3));
}

TEST_CASE("N4: overshoot passes the target by about 10 percent and lands on it", "[whistle]") {
    const std::array<Breakpoint, 2> points{Breakpoint{0.0, 0.0, CurveShape::overshoot}, Breakpoint{1.0, 12.0}};
    double highest = 0.0;
    double highest_time = 0.0;
    for (int step = 0; step <= 1000; ++step) {
        const double value = curve_semitones(points, step / 1000.0);
        if (value > highest) {
            highest = value;
            highest_time = step / 1000.0;
        }
    }
    CHECK_THAT(highest, Catch::Matchers::WithinAbs(12.0 * 1.1, 0.05));
    CHECK(highest_time > 0.5);
    CHECK(highest_time < 0.8);
    CHECK_THAT(curve_semitones(points, 1.0), Catch::Matchers::WithinAbs(12.0, 1e-9));
    CHECK(curve_semitones(points, 0.1) > 12.0 * 0.1);  // fast start
}

TEST_CASE("N4: a repeated contour runs its loops one after another", "[whistle]") {
    CHECK(loop_time(0.3, 1) == 0.3);
    CHECK_THAT(loop_time(0.3, 3), Catch::Matchers::WithinAbs(0.9, 1e-12));
    CHECK_THAT(loop_time(0.4, 3), Catch::Matchers::WithinAbs(0.2, 1e-12));
    CHECK(loop_time(1.0, 3) == 1.0);
    ContourSettings settings = _plain_settings(CurveShape::exponential);
    settings.repeat_count = 3;
    PitchContour contour;
    contour.start(settings, 1);
    const std::span<const Breakpoint> points(settings.points.data(), settings.point_count);
    int peaks = 0;
    double previous = contour.curve_hz();
    bool is_rising = true;
    while (contour.elapsed_s() < settings.duration_s) {
        contour.advance(TICK_S);
        const double frequency = contour.curve_hz();
        if (is_rising && frequency < previous) {
            ++peaks;
        }
        is_rising = frequency >= previous;
        previous = frequency;
    }
    CHECK(peaks == 3);  // each loop rises to 14 st and falls to 10 st
    CHECK_THAT(previous, Catch::Matchers::WithinRel(semitones_to_hz(300.0, curve_semitones(points, 1.0)), 1e-6));
}
