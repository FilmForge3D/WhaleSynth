// N12c noise that pulses in step with the voice: loud and quiet points at the unit's pulse rate,
// short strokes at high shapes, strokes of different level with the spread, own level and band
// course over the unit, in step with the tone after a join, block-size independent, and steady
// noise (depth 0) untouched by the other fields.
#include "test_signals.hpp"

#include <whale_engine/voice_renderer.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <span>
#include <vector>

using namespace whale_engine;

namespace {

constexpr double RATE_HZ = 20.0;
constexpr double DURATION_S = 2.0;

// A flat 200 Hz sine with noise around 2 kHz, pulsing at RATE_HZ.
Unit _unit(double noise_level) {
    Unit unit;
    unit.contour.base_hz = 200.0;
    unit.contour.duration_s = DURATION_S;
    unit.contour.points[0] = {0.0, 0.0, CurveShape::linear};
    unit.contour.points[1] = {1.0, 0.0, CurveShape::linear};
    unit.contour.point_count = 2;
    unit.contour.jitter_fraction = 0.0;
    unit.spectrum.partial_count = 1;
    unit.spectrum.drift_depth = 0.0;
    unit.pulse = {RATE_HZ, 0.0, 0.0};
    unit.noise.color = NoiseColor::white;
    unit.noise.level = noise_level;
    unit.noise.follows_pitch = false;
    unit.noise.band_hz = 2000.0;
    unit.noise.pulse_depth = 1.0;
    unit.formants.amount = 0.0;
    unit.envelope.attack_s = 0.005;
    unit.envelope.pitch_coupling_db_per_octave = 0.0;
    return unit;
}

std::vector<float> _render(const Unit& unit, int block = 512) {
    VoiceRenderer voice;
    voice.prepare(test::SAMPLE_RATE, 5);
    voice.start(unit, 0.0);
    std::vector<float> output(static_cast<std::size_t>(DURATION_S * test::SAMPLE_RATE));
    for (std::size_t done = 0; done < output.size(); done += static_cast<std::size_t>(block)) {
        voice.render(output.data() + done, static_cast<int>(std::min(static_cast<std::size_t>(block), output.size() - done)));
    }
    return output;
}

// The noise alone: the voice with noise minus the same voice without (the chain is linear).
std::vector<float> _noise_of(const std::function<void(Unit&)>& change) {
    Unit loud = _unit(0.5);
    Unit silent = _unit(0.0);
    change(loud);
    change(silent);
    silent.noise.level = 0.0;
    std::vector<float> noise = _render(loud);
    const std::vector<float> tone = _render(silent);
    for (std::size_t index = 0; index < noise.size(); ++index) noise[index] -= tone[index];
    return noise;
}

// RMS over all cycles of the tenth of a cycle around `phase`.
double _level_at(const std::vector<float>& signal, double phase) {
    const double period = test::SAMPLE_RATE / RATE_HZ;
    const auto width = static_cast<std::size_t>(0.1 * period);
    double sum = 0.0;
    int count = 0;
    for (double start = (2.0 + phase - 0.05) * period; start + period < static_cast<double>(signal.size()); start += period) {
        const double level = test::rms(std::span(signal).subspan(static_cast<std::size_t>(start), width));
        sum += level * level;
        ++count;
    }
    return std::sqrt(sum / count);
}

double _window_rms(const std::vector<float>& signal, double start_s, double length_s) {
    return test::rms(std::span(signal).subspan(static_cast<std::size_t>(start_s * test::SAMPLE_RATE),
                                               static_cast<std::size_t>(length_s * test::SAMPLE_RATE)));
}

}  // namespace

TEST_CASE("N12c: pulsed noise is loud mid-cycle and silent between the strokes", "[voice][noise]") {
    const std::vector<float> noise = _noise_of([](Unit&) {});
    CHECK(_level_at(noise, 0.5) > 20.0 * _level_at(noise, 1.0));
    const std::vector<float> steady = _noise_of([](Unit& unit) { unit.noise.pulse_depth = 0.0; });
    const double ratio = _level_at(steady, 0.5) / _level_at(steady, 1.0);
    CHECK(ratio > 0.8);
    CHECK(ratio < 1.25);
}

TEST_CASE("N12c: higher shapes make shorter strokes", "[voice][noise]") {
    const std::vector<float> narrow = _noise_of([](Unit& unit) { unit.noise.pulse_shape = 1.0; });
    const std::vector<float> stroke = _noise_of([](Unit& unit) { unit.noise.pulse_shape = MAX_PULSE_SHAPE; });
    // A tenth of a cycle beside the peak: (0.905)^16 = 0.2 of the peak at shape 1, below 1e-5 at 8.
    CHECK(_level_at(narrow, 0.6) > 0.1 * _level_at(narrow, 0.5));
    CHECK(_level_at(stroke, 0.6) < 0.1 * _level_at(stroke, 0.5));
}

TEST_CASE("N12c: the spread makes strokes quieter by different amounts", "[voice][noise]") {
    const std::vector<float> even = _noise_of([](Unit&) {});
    const std::vector<float> spread = _noise_of([](Unit& unit) { unit.noise.pulse_spread_db = 20.0; });
    const double period_s = 1.0 / RATE_HZ;
    double quietest = 1.0;
    double loudest = 0.0;
    for (int cycle = 2; cycle < 38; ++cycle) {
        const double ratio = _window_rms(spread, (cycle + 0.25) * period_s, 0.5 * period_s) /
                             _window_rms(even, (cycle + 0.25) * period_s, 0.5 * period_s);
        quietest = std::min(quietest, ratio);
        loudest = std::max(loudest, ratio);
    }
    CHECK(quietest > 0.099);   // -20 dB
    CHECK(quietest < 0.25);
    CHECK(loudest > 0.7);
    CHECK(loudest < 1.001);
}

TEST_CASE("N12c: the noise follows its own level and band course", "[voice][noise]") {
    const std::vector<float> level = _noise_of([](Unit& unit) {
        unit.noise.level_course.points[0] = {0.0, -40.0};
        unit.noise.level_course.points[1] = {1.0, 0.0};
        unit.noise.level_course.count = 2;
    });
    const double rise_db = 20.0 * std::log10(_window_rms(level, 1.4, 0.2) / _window_rms(level, 0.4, 0.2));
    CHECK(rise_db > 18.0);   // 20 dB per second of the 2 s unit
    CHECK(rise_db < 22.0);

    const std::vector<float> band = _noise_of([](Unit& unit) {
        unit.noise.band_quality = 8.0;
        unit.noise.pulse_depth = 0.0;
        unit.noise.band_octaves.points[0] = {0.4, -1.0};
        unit.noise.band_octaves.points[1] = {0.6, 1.0};
        unit.noise.band_octaves.count = 2;
    });
    const auto power = [&](double start_s, double hz) {
        double sum = 0.0;   // a few bins around the centre: one bin of noise is too random
        for (double bin = 0.95 * hz; bin <= 1.05 * hz; bin += 5.0) {
            sum += test::goertzel_power(std::span(band).subspan(static_cast<std::size_t>(start_s * test::SAMPLE_RATE), 24000), bin);
        }
        return sum;
    };
    CHECK(power(0.2, 1000.0) > 10.0 * power(0.2, 4000.0));
    CHECK(power(1.3, 4000.0) > 10.0 * power(1.3, 1000.0));
}

TEST_CASE("N12c: pulsed noise is independent of the block size", "[voice][noise]") {
    Unit unit = _unit(0.5);
    unit.noise.pulse_shape = 5.0;
    unit.noise.pulse_spread_db = 10.0;
    unit.pulse.depth = 0.8;
    unit.pulse_rate_end_hz = 30.0;
    const std::vector<float> reference = _render(unit, 512);
    CHECK(test::is_finite(reference));
    for (const int block : {1, 32, 1013}) {
        CAPTURE(block);
        CHECK(_render(unit, block) == reference);
    }
}

TEST_CASE("N12c: steady noise ignores shape and spread", "[voice][noise]") {
    Unit unit = _unit(0.5);
    unit.pulse.depth = 0.8;
    unit.noise.pulse_depth = 0.0;
    const std::vector<float> reference = _render(unit);
    unit.noise.pulse_shape = 5.0;
    unit.noise.pulse_spread_db = 10.0;
    CHECK(_render(unit) == reference);
}

TEST_CASE("N12c: after a join the strokes stay in step with the tone", "[voice][noise]") {
    // The first call does not pulse its noise, the second does; both pulse the tone.
    const auto render = [](double noise_level, double tone_depth) {
        Unit first = _unit(0.0);
        first.noise.pulse_depth = 0.0;
        first.pulse.depth = 1.0;
        first.contour.duration_s = 0.53;   // ends in mid-cycle
        Unit second = _unit(noise_level);
        second.pulse.depth = tone_depth;
        VoiceRenderer voice;
        voice.prepare(test::SAMPLE_RATE, 5);
        voice.start(first, 0.0);
        voice.connect(second, 0.0, 1.0, 0.0, 0.0);
        std::vector<float> output(static_cast<std::size_t>(2.0 * test::SAMPLE_RATE));
        voice.render(output.data(), static_cast<int>(output.size()));
        return output;
    };
    const std::vector<float> tone = render(0.0, 1.0);
    std::vector<float> noise = render(0.5, 1.0);
    for (std::size_t index = 0; index < noise.size(); ++index) noise[index] -= tone[index];
    CHECK(_level_at(tone, 0.5) > 5.0 * _level_at(tone, 1.0));
    CHECK(_level_at(noise, 0.5) > 5.0 * _level_at(noise, 1.0));
}
