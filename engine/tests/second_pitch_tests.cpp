// N5 second pitch: two independent banks give two non-harmonic peaks, each contour follows its
// breakpoints, the output is block-size independent and an inactive group changes nothing.
// N7b: the second pitch pulses and burst-pulses on its own, leaving the first untouched.
#include "test_signals.hpp"

#include <whale_engine/test_units.hpp>
#include <whale_engine/voice_renderer.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>
#include <vector>

using namespace whale_engine;

namespace {

// One sine partial without noise, pulsing, formants or drift.
void _plain(ContourSettings& contour, SpectrumSettings& spectrum, double base_hz, double end_semitones) {
    contour.base_hz = base_hz;
    contour.duration_s = 2.0;
    contour.points[0] = {0.0, 0.0, CurveShape::exponential};
    contour.points[1] = {1.0, end_semitones, CurveShape::exponential};
    contour.point_count = 2;
    contour.jitter_fraction = 0.0;
    spectrum.partial_count = 1;
    spectrum.detune_cents = 0.0;
    spectrum.drift_depth = 0.0;
}

Unit _biphonic(double second_end_semitones, double first_end_semitones) {
    Unit unit;
    _plain(unit.contour, unit.spectrum, 300.0, first_end_semitones);
    unit.pulse.depth = 0.0;
    unit.formants.amount = 0.0;
    unit.envelope.attack_s = 0.01;
    unit.envelope.release_s = 0.05;
    unit.second.is_active = true;
    _plain(unit.second.contour, unit.second.spectrum, 300.0 * std::exp2(5.5 / 12.0), second_end_semitones);
    unit.second.level_db = -6.0;
    return unit;
}

std::vector<float> _render(const Unit& unit, int block) {
    VoiceRenderer voice;
    voice.prepare(test::SAMPLE_RATE, 5);
    voice.start(unit, 0.0);
    std::vector<float> output(static_cast<std::size_t>(2.2 * test::SAMPLE_RATE));
    for (std::size_t done = 0; done < output.size(); done += static_cast<std::size_t>(block)) {
        const auto count = std::min(static_cast<std::size_t>(block), output.size() - done);
        voice.render(output.data() + done, static_cast<int>(count));
    }
    return output;
}

}  // namespace

TEST_CASE("N5: two banks give two peaks in a non-harmonic ratio", "[second]") {
    const auto output = _render(_biphonic(0.0, 0.0), 512);
    const std::span<const float> middle(output.data() + 9600, 48000);
    const double second_hz = 300.0 * std::exp2(5.5 / 12.0);
    CHECK(test::strongest_frequency(middle, 250.0, 350.0, 0.5) == Catch::Approx(300.0).epsilon(0.002));
    CHECK(test::strongest_frequency(middle, 380.0, 480.0, 0.5) == Catch::Approx(second_hz).epsilon(0.002));
    const double ratio = second_hz / 300.0;
    CHECK(std::abs(ratio - std::round(ratio)) > 0.3);
    // The second peak sits 6 dB under the first; between them there is nothing.
    const double first_power = test::goertzel_power(middle, 300.0);
    const double second_power = test::goertzel_power(middle, second_hz);
    CHECK(10.0 * std::log10(first_power / second_power) == Catch::Approx(6.0).margin(0.5));
    CHECK(test::goertzel_power(middle, 0.5 * (300.0 + second_hz)) < 1e-4 * second_power);
}

TEST_CASE("N5: each contour follows its own breakpoints", "[second]") {
    const auto output = _render(_biphonic(-7.0, 12.0), 512);
    const std::span<const float> early(output.data() + 480, 2400);   // 10-60 ms
    const std::span<const float> late(output.data() + 93600, 2400);  // 1.95-2.0 s
    const double second_hz = 300.0 * std::exp2(5.5 / 12.0);
    CHECK(test::strongest_frequency(early, 280.0, 320.0, 1.0) == Catch::Approx(300.0).epsilon(0.02));
    CHECK(test::strongest_frequency(early, second_hz - 20.0, second_hz + 20.0, 1.0) ==
          Catch::Approx(second_hz).epsilon(0.02));
    CHECK(test::strongest_frequency(late, 560.0, 640.0, 1.0) == Catch::Approx(600.0).epsilon(0.02));
    const double second_end = second_hz * std::exp2(-7.0 / 12.0);
    CHECK(test::strongest_frequency(late, second_end - 20.0, second_end + 20.0, 1.0) ==
          Catch::Approx(second_end).epsilon(0.02));
}

TEST_CASE("N5: a second pitch is block-size independent and silent groups change nothing", "[second]") {
    const Unit unit = _biphonic(-3.0, 4.0);
    const auto reference = _render(unit, 512);
    for (const int block : {1, 32, 1013}) {
        CAPTURE(block);
        CHECK(_render(unit, block) == reference);
    }
    Unit plain = unit;
    plain.second.is_active = false;
    Unit untouched = plain;
    untouched.second = SecondPitchSettings{};
    CHECK(_render(plain, 512) == _render(untouched, 512));
    CHECK(_render(plain, 512) != reference);
}

namespace {

// Power of the amplitude envelope of `signal` at `rate_hz`, after a narrow band-pass around `centre_hz`
// (demodulated as |x| low-passed by one Goertzel bin): the pulsing of one voice only.
double _band_envelope_power(std::span<const float> signal, double centre_hz, double rate_hz) {
    std::vector<float> envelope(signal.size());
    // Heterodyne to 0 Hz and smooth over 2 ms: the magnitude of the component near centre_hz.
    double real = 0.0;
    double imaginary = 0.0;
    constexpr double SMOOTHING = 0.01;   // one-pole, ~2 ms at 48 kHz: passes pulse rates up to ~80 Hz
    for (std::size_t index = 0; index < signal.size(); ++index) {
        const double phase = 2.0 * std::numbers::pi * centre_hz * static_cast<double>(index) / test::SAMPLE_RATE;
        real += SMOOTHING * (signal[index] * std::cos(phase) - real);
        imaginary += SMOOTHING * (signal[index] * std::sin(phase) - imaginary);
        envelope[index] = static_cast<float>(std::hypot(real, imaginary));
    }
    return test::goertzel_power(envelope, rate_hz);
}

}  // namespace

TEST_CASE("N7b: the second pitch pulses at its own rate, the first stays steady", "[second]") {
    Unit unit = _biphonic(0.0, 0.0);
    // 820 Hz: far enough from 300 Hz that the demodulator of one voice does not hear the other.
    const double second_hz = 820.0;
    unit.second.contour.base_hz = second_hz;
    unit.second.pulse = PulseSettings{.rate_hz = 13.0, .shape = 0.3, .depth = 1.0};
    const auto output = _render(unit, 512);
    const std::span<const float> middle(output.data() + 9600, 48000);
    const double second_at_rate = _band_envelope_power(middle, second_hz, 13.0);
    const double first_at_rate = _band_envelope_power(middle, 300.0, 13.0);
    CHECK(second_at_rate > 100.0 * first_at_rate);
    CHECK(second_at_rate > 30.0 * _band_envelope_power(middle, second_hz, 9.0));
    // The first voice's level at its pitch is unchanged by the second voice's pulsing.
    Unit first_only = unit;
    first_only.second.is_active = false;
    const auto steady = _render(first_only, 512);
    const std::span<const float> steady_middle(steady.data() + 9600, 48000);
    CHECK(test::goertzel_power(middle, 300.0) == Catch::Approx(test::goertzel_power(steady_middle, 300.0)).epsilon(0.01));
}

TEST_CASE("N7b: burst pulses on the second contour peak at its pitch, block sizes identical", "[second]") {
    Unit unit = _biphonic(0.0, 0.0);
    unit.second.contour.base_hz = 700.0;
    unit.second.clicks.is_active = true;
    unit.second.clicks.is_rate_from_pitch = true;
    unit.second.clicks.centre_hz = 3000.0;
    unit.second.clicks.length_s = 0.0008;
    unit.second.clicks.tone_level = 0.0;
    const auto reference = _render(unit, 512);
    const std::span<const float> middle(reference.data() + 9600, 48000);
    CHECK(test::strongest_frequency(middle, 600.0, 800.0, 0.5) == Catch::Approx(700.0).epsilon(0.005));
    CHECK(test::strongest_frequency(middle, 250.0, 350.0, 0.5) == Catch::Approx(300.0).epsilon(0.002));
    unit.second.pulse = PulseSettings{.rate_hz = 8.0, .shape = 0.0, .depth = 0.5};
    const auto pulsed = _render(unit, 512);
    for (const int block : {1, 32, 1013}) {
        CAPTURE(block);
        CHECK(_render(unit, block) == pulsed);
    }
}

TEST_CASE("N7b: inactive second pulse and clicks leave the N5 output bit-identical", "[second]") {
    const Unit unit = _biphonic(-3.0, 4.0);
    Unit explicit_off = unit;
    explicit_off.second.pulse = PulseSettings{.rate_hz = 5.0, .shape = 0.5, .depth = 0.0};
    explicit_off.second.clicks = ClickSettings{};
    CHECK(_render(explicit_off, 512) == _render(unit, 512));
}

TEST_CASE("N22d: the second voice falls silent in its repetition gaps", "[second]") {
    Unit unit = _biphonic(0.0, 0.0);
    unit.second.contour.repeat_count = 4;   // loops of 0.5 s: 0.25 s sounding, 0.25 s gap
    unit.second.contour.repeat_gap = 0.5;
    const auto output = _render(unit, 512);
    const double second_hz = 300.0 * std::exp2(5.5 / 12.0);
    const std::span<const float> sounding(output.data() + 26400, 7200);   // 0.55-0.70 s
    const std::span<const float> gap(output.data() + 37200, 7200);        // 0.775-0.925 s
    CHECK(test::goertzel_power(gap, second_hz) < 1e-3 * test::goertzel_power(sounding, second_hz));
    CHECK(test::goertzel_power(gap, 300.0) == Catch::Approx(test::goertzel_power(sounding, 300.0)).epsilon(0.05));
    CHECK(test::fnv_hash(_render(unit, 64)) == test::fnv_hash(_render(unit, 1013)));
}
