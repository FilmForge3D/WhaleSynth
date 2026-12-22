// Repetition with drift (species plan N13a): pitch step and rate per loop within 1 %, the gate
// between figures, block sizes, and no drift = the N4 loops bit for bit.
#include "test_signals.hpp"

#include <whale_engine/pitch_contour.hpp>
#include <whale_engine/test_units.hpp>
#include <whale_engine/voice_renderer.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

using namespace whale_engine;

ContourSettings _cascade() {
    ContourSettings settings;
    settings.points[0] = {0.0, 0.0, CurveShape::exponential};
    settings.points[1] = {1.0, -5.0, CurveShape::exponential};
    settings.point_count = 2;
    settings.base_hz = 2000.0;
    settings.duration_s = 4.0;
    settings.jitter_fraction = 0.0;
    settings.repeat_count = 20;
    settings.repeat_step_semitones = -1.5;
    settings.repeat_tempo = 1.04;
    settings.repeat_gap = 0.4;
    return settings;
}

std::vector<float> _render(const Unit& unit, int block) {
    VoiceRenderer renderer;
    renderer.prepare(test::SAMPLE_RATE, 5);
    renderer.start(unit, 0.0);
    std::vector<float> output(4 * 48000);
    for (int done = 0; done < static_cast<int>(output.size()); done += block) {
        renderer.render(output.data() + done, std::min(block, static_cast<int>(output.size()) - done));
    }
    return output;
}

}  // namespace

TEST_CASE("N13a: every loop is shifted by the step and faster by the tempo", "[whistle][drift]") {
    const ContourSettings settings = _cascade();
    std::vector<double> starts;   // normalised time where each loop begins
    int previous = -1;
    constexpr int STEPS = 400000;
    for (int step = 0; step < STEPS; ++step) {
        const double time = static_cast<double>(step) / STEPS;
        const LoopPosition loop = loop_position(time, settings.repeat_count, settings.repeat_tempo);
        if (loop.index == previous) continue;
        REQUIRE(loop.index == previous + 1);
        previous = loop.index;
        starts.push_back(time);
        CHECK(contour_semitones(settings, time) == Catch::Approx(-1.5 * loop.index).margin(0.015));
    }
    REQUIRE(starts.size() == 20);
    for (std::size_t loop = 2; loop < starts.size(); ++loop) {
        const double ratio = (starts[loop - 1] - starts[loop - 2]) / (starts[loop] - starts[loop - 1]);
        CHECK(ratio == Catch::Approx(1.04).epsilon(0.01));
    }
    CHECK(contour_semitones(settings, 1.0) == Catch::Approx(-5.0 - 1.5 * 19));
}

TEST_CASE("N13a: a slowing series works the same way", "[whistle][drift]") {
    const LoopPosition first = loop_position(0.0, 8, 0.8);
    const LoopPosition last = loop_position(1.0, 8, 0.8);
    CHECK(first.index == 0);
    CHECK(last.index == 7);
    CHECK(last.phase == Catch::Approx(1.0));
    CHECK(last.length / first.length == Catch::Approx(std::pow(1.0 / 0.8, 7)));
}

TEST_CASE("N13a: the gate opens each figure and closes its gap", "[whistle][drift]") {
    ContourSettings settings = _cascade();
    settings.repeat_tempo = 1.0;
    settings.repeat_count = 10;   // loops of 0.4 s, 0.24 s sounding
    CHECK(repeat_gate(settings, 0.0) == 1.0);
    for (const double loop : {0.0, 3.0, 9.0}) {
        CAPTURE(loop);
        CHECK(repeat_gate(settings, (loop + 0.3) / 10.0) == 1.0);
        CHECK(repeat_gate(settings, (loop + 0.8) / 10.0) == 0.0);
    }
    settings.repeat_gap = 0.0;
    CHECK(repeat_gate(settings, 0.08) == 1.0);
}

TEST_CASE("N13a: the voice falls silent between figures, block sizes agree", "[whistle][drift]") {
    Unit unit = *find_test_unit("squeak");
    unit.contour = _cascade();
    unit.contour.repeat_tempo = 1.0;
    unit.contour.repeat_count = 10;
    const auto reference = _render(unit, 512);
    const auto level = [&reference](double from_s, double to_s) {
        const auto from = static_cast<std::size_t>(from_s * 48000.0);
        return test::rms(std::span<const float>(reference.data() + from, static_cast<std::size_t>((to_s - from_s) * 48000.0)));
    };
    for (const double loop : {1.0, 4.0, 8.0}) {
        CAPTURE(loop);
        CHECK(level(loop * 0.4 + 0.27, loop * 0.4 + 0.38) < 1e-3 * level(loop * 0.4 + 0.05, loop * 0.4 + 0.2));
    }
    for (const int block : {1, 32, 1013}) {
        CAPTURE(block);
        CHECK(_render(unit, block) == reference);
    }
}

TEST_CASE("N13a: without drift the loops are the N4 loops bit for bit", "[whistle][drift]") {
    ContourSettings settings = _cascade();
    settings.repeat_step_semitones = 0.0;
    settings.repeat_tempo = 1.0;
    settings.repeat_gap = 0.0;
    settings.repeat_count = 3;
    const std::span<const Breakpoint> points(settings.points.data(), settings.point_count);
    for (int step = 0; step <= 1000; ++step) {
        const double time = step / 1000.0;
        REQUIRE(contour_semitones(settings, time) == curve_semitones(points, loop_time(time, 3)));
    }
}
