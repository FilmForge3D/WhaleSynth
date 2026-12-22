// Harmonic course (species plan N12d): overtones follow their curve while the fundamental stays,
// in the bank and in every excitation source; a late voice is silent first; flicker moves overtones
// only; block sizes are identical; an inactive course leaves the voice bit-identical.
#include "test_signals.hpp"

#include <whale_engine/harmonic_course.hpp>
#include <whale_engine/voice_renderer.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <vector>

namespace {

using namespace whale_engine;

// Steady 400 Hz tone of 2 s with three harmonics; `amount` picks bank (0) or sources (1).
Unit _tone(double amount, std::array<double, 3> weights = {1.0, 1.0, 1.0}) {
    Unit unit;
    unit.contour.points[0] = {0.0, 0.0, CurveShape::linear};
    unit.contour.points[1] = {1.0, 0.0, CurveShape::linear};
    unit.contour.point_count = 2;
    unit.contour.base_hz = 400.0;
    unit.contour.duration_s = 2.0;
    unit.contour.jitter_fraction = 0.0;
    unit.contour.vibrato_depth_semitones = 0.0;
    unit.contour.jump_rate_per_s = 0.0;
    unit.spectrum.set_harmonic_levels({0.0, -6.0, -12.0});
    unit.spectrum.drift_depth = 0.0;
    unit.pulse.depth = 0.0;
    unit.noise.level = 0.0;
    unit.formants.amount = 0.0;
    unit.envelope.attack_s = 0.02;
    unit.excitation.amount = amount;
    unit.excitation.weights = weights;
    return unit;
}

std::vector<float> _render(const Unit& unit, int block = 512) {
    VoiceRenderer renderer;
    renderer.prepare(test::SAMPLE_RATE, 5);
    renderer.start(unit, 0.0);
    std::vector<float> output(2 * 48000);
    for (int done = 0; done < static_cast<int>(output.size()); done += block) {
        renderer.render(output.data() + done, std::min(block, static_cast<int>(output.size()) - done));
    }
    return output;
}

// Power of a 60 Hz wide band around `hz` between two times, dB; wide enough for the noisy sources.
double _band_db(const std::vector<float>& signal, double hz, double from_s, double to_s) {
    const auto first = signal.begin() + static_cast<std::ptrdiff_t>(from_s * 48000);
    const std::vector<float> part(first, signal.begin() + static_cast<std::ptrdiff_t>(to_s * 48000));
    double power = 0.0;
    for (double offset = -30.0; offset <= 30.0; offset += 5.0) power += test::goertzel_power(part, hz + offset);
    return 10.0 * std::log10(power + 1e-20);
}

}  // namespace

TEST_CASE("N12d: course curve interpolates in dB and holds its ends", "[course]") {
    CourseCurve curve{{{{0.2, -40.0}, {0.6, 0.0}}}, 2};
    CHECK(course_db(CourseCurve{}, 0.5) == 0.0);
    CHECK(course_db(curve, 0.0) == -40.0);
    CHECK(course_db(curve, 0.4) == Catch::Approx(-20.0));
    CHECK(course_db(curve, 1.0) == 0.0);
}

TEST_CASE("N12d: overtones set in late in the bank and in every source", "[course]") {
    const std::array<Unit, 4> units{_tone(0.0), _tone(1.0, {1.0, 0.0, 0.0}), _tone(1.0, {0.0, 1.0, 0.0}), _tone(1.0, {0.0, 0.0, 1.0})};
    for (const Unit& plain : units) {
        Unit shaped = plain;
        shaped.spectrum.course.overtones = {{{{0.0, -30.0}, {0.45, -30.0}, {0.5, 0.0}}}, 3};
        const auto before = _render(plain);
        const auto after = _render(shaped);
        CAPTURE(plain.excitation.amount, plain.excitation.weights[0], plain.excitation.weights[1]);
        CHECK(_band_db(after, 400.0, 0.2, 0.8) == Catch::Approx(_band_db(before, 400.0, 0.2, 0.8)).margin(0.5));
        CHECK(_band_db(before, 800.0, 0.2, 0.8) - _band_db(after, 800.0, 0.2, 0.8) > 24.0);
        CHECK(_band_db(after, 800.0, 1.2, 1.8) == Catch::Approx(_band_db(before, 800.0, 1.2, 1.8)).margin(1.0));
    }
}

TEST_CASE("N12d: higher harmonics follow the curve more strongly with the spread", "[course]") {
    CourseSettings settings;
    settings.overtones = {{{{0.0, -10.0}}}, 1};
    settings.overtone_spread = 1.0;
    HarmonicCourse course;
    course.prepare(48000.0, 1);
    course.advance(settings, 0.0);
    REQUIRE(course.gains() != nullptr);
    CHECK((*course.gains())[0] == 1.0);
    CHECK(20.0 * std::log10((*course.gains())[1]) == Catch::Approx(-10.0));
    CHECK(20.0 * std::log10((*course.gains())[3]) == Catch::Approx(-20.0));
}

TEST_CASE("N12d: a late second voice is silent before its start", "[course]") {
    Unit unit = _tone(0.0);
    unit.second.is_active = true;
    unit.second.contour = unit.contour;
    unit.second.contour.base_hz = 1500.0;
    unit.second.spectrum.set_harmonic_levels({0.0});
    unit.second.spectrum.course.level = {{{{0.0, -90.0}, {0.5, -90.0}, {0.55, 0.0}}}, 3};
    const auto signal = _render(unit);
    CHECK(_band_db(signal, 1500.0, 1.3, 1.8) - _band_db(signal, 1500.0, 0.2, 0.9) > 60.0);
}

TEST_CASE("N12d: flicker spreads the overtones and leaves the fundamental", "[course]") {
    CourseSettings settings;
    settings.flicker_db = 6.0;
    HarmonicCourse course;
    course.prepare(48000.0, 1);
    double sum = 0.0;
    double squares = 0.0;
    constexpr int TICKS = 60000;
    for (int tick = 0; tick < TICKS; ++tick) {
        course.advance(settings, 0.5);
        const double db = 20.0 * std::log10((*course.gains())[2]);
        sum += db;
        squares += db * db;
        REQUIRE((*course.gains())[0] == 1.0);
    }
    const double mean = sum / TICKS;
    const double deviation = std::sqrt(squares / TICKS - mean * mean);
    CHECK(deviation > 3.5);
    CHECK(deviation < 7.0);
}

TEST_CASE("N12d: shaped voices do not depend on the block size; an inactive course changes nothing", "[course]") {
    Unit unit = _tone(1.0);
    unit.spectrum.course.overtones = {{{{0.0, -30.0}, {0.5, 0.0}, {1.0, -20.0}}}, 3};
    unit.spectrum.course.level = {{{{0.0, -20.0}, {0.3, 0.0}}}, 2};
    unit.spectrum.course.flicker_db = 5.0;
    unit.spectrum.course.level_flicker_db = 2.0;
    unit.second.is_active = true;
    unit.second.spectrum.course.flicker_db = 5.0;
    unit.second.excitation_amount = 1.0;
    const auto reference = _render(unit, 512);
    for (const int block : {1, 32, 1013}) CHECK(_render(unit, block) == reference);

    const Unit plain = _tone(1.0);
    Unit inactive = plain;
    inactive.spectrum.course.overtone_spread = 1.0;
    inactive.spectrum.course.flicker_hz = 20.0;
    CHECK(_render(inactive) == _render(plain));
}

TEST_CASE("N12d: a course allocates nothing", "[course]") {
    Unit unit = _tone(1.0);
    unit.spectrum.course.flicker_db = 5.0;
    VoiceRenderer renderer;
    renderer.prepare(test::SAMPLE_RATE, 5);
    std::array<float, 512> block{};
    const auto before = test::allocation_count.load();
    renderer.start(unit, 0.0);
    for (int index = 0; index < 50; ++index) renderer.render(block.data(), 512);
    CHECK(test::allocation_count.load() == before);
}

TEST_CASE("N12d: the source mixture roughens the second voice at the same pitch and level", "[course]") {
    Unit unit = _tone(0.0);
    unit.spectrum.course.level = {{{{0.0, -90.0}}}, 1};
    unit.second.is_active = true;
    unit.second.contour = unit.contour;
    unit.second.contour.base_hz = 1500.0;
    unit.second.spectrum.set_harmonic_levels({0.0});
    unit.second.spectrum.drift_depth = 0.0;
    const auto sine = _render(unit);
    unit.second.excitation_amount = 1.0;
    const auto rough = _render(unit);
    const auto skirt = [](const std::vector<float>& signal) {
        return _band_db(signal, 1570.0, 0.3, 1.8) - _band_db(signal, 1500.0, 0.3, 1.8);
    };
    CHECK(skirt(rough) - skirt(sine) > 6.0);
    // Noise spreads over many lines, so the level is compared broadband (the first voice is silent).
    CHECK(20.0 * std::log10(test::rms(rough) / test::rms(sine)) == Catch::Approx(0.0).margin(1.5));
}
