// OscillatorBank and PulseModulator: frequency accuracy, click-free glides, no NaN,
// Nyquist fade, measured pulse rate.
#include "test_signals.hpp"

#include <whale_engine/control_clock.hpp>
#include <whale_engine/oscillator_bank.hpp>
#include <whale_engine/pulse_modulator.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace whale_engine;
using whale_engine::test::SAMPLE_RATE;

namespace {

// Renders `seconds` with the fundamental supplied per control block by `frequency_at(t)`.
template <typename FrequencyFunction>
std::vector<float> _render(const SpectrumSettings& spectrum, double seconds, FrequencyFunction frequency_at) {
    OscillatorBank bank;
    bank.prepare(SAMPLE_RATE, 11);
    bank.reset_frequency(frequency_at(0.0));
    std::vector<float> output(static_cast<std::size_t>(seconds * SAMPLE_RATE));
    for (std::size_t start = 0; start < output.size(); start += CONTROL_BLOCK_SIZE) {
        const int samples = static_cast<int>(std::min<std::size_t>(CONTROL_BLOCK_SIZE, output.size() - start));
        bank.set_block(spectrum, frequency_at((start + samples) / SAMPLE_RATE), samples);
        bank.render(output.data() + start, samples);
    }
    return output;
}

SpectrumSettings _single_partial() {
    SpectrumSettings spectrum;
    spectrum.partial_count = 1;
    spectrum.drift_depth = 0.0;
    return spectrum;
}

}  // namespace

TEST_CASE("Fundamental frequency is accurate to 0.5 percent") {
    for (const double target_hz : {30.0, 440.0, 2500.0}) {
        CAPTURE(target_hz);
        const auto output = _render(_single_partial(), 1.0, [&](double) { return target_hz; });
        const double measured = test::strongest_frequency(output, target_hz * 0.98, target_hz * 1.02, target_hz * 0.0005);
        CHECK_THAT(measured, Catch::Matchers::WithinRel(target_hz, 0.005));
    }
}

TEST_CASE("Three-octave glide has no jump between samples and no NaN") {
    SpectrumSettings spectrum;
    spectrum.partial_count = 24;
    spectrum.subharmonic_half = 0.3;
    const auto output = _render(spectrum, 2.0, [](double time) { return 55.0 * std::exp2(1.5 * time); });
    REQUIRE(test::is_finite(output));
    // With levels summing to 1 the slope is bounded by 2π·Σ(level·f)/fs; at 440 Hz and 24
    // partials at −6 dB/oct that stays under 0.25 per sample. A click would exceed it.
    double largest_step = 0.0;
    for (std::size_t index = 1; index < output.size(); ++index) {
        largest_step = std::max(largest_step, static_cast<double>(std::abs(output[index] - output[index - 1])));
    }
    CHECK(largest_step < 0.25);
    double peak = 0.0;
    for (const float sample : output) peak = std::max(peak, static_cast<double>(std::abs(sample)));
    CHECK(peak <= 1.0);
}

TEST_CASE("Partials above 0.45 fs are silent") {
    SpectrumSettings spectrum = _single_partial();
    spectrum.partial_count = 2;
    spectrum.tilt_db_per_octave = 0.0;
    // Second harmonic at 22 kHz = 0.458·fs: must be gone, the 11 kHz fundamental stays.
    const auto output = _render(spectrum, 0.5, [](double) { return 11000.0; });
    CHECK(test::goertzel_power(output, 22000.0) < 1e-6 * test::goertzel_power(output, 11000.0));
}

TEST_CASE("Pulse rate measured from the envelope matches the setting") {
    for (const double rate_hz : {5.0, 20.0}) {
        CAPTURE(rate_hz);
        PulseModulator pulse;
        pulse.prepare(SAMPLE_RATE);
        pulse.reset_rate(rate_hz);
        std::vector<float> signal(static_cast<std::size_t>(SAMPLE_RATE), 1.0f);
        const PulseSettings settings{rate_hz, 0.5, 1.0};
        for (std::size_t start = 0; start < signal.size(); start += CONTROL_BLOCK_SIZE) {
            pulse.set_block(settings, CONTROL_BLOCK_SIZE);
            pulse.apply(signal.data() + start, CONTROL_BLOCK_SIZE);
        }
        int rising = 0;
        for (std::size_t index = 1; index < signal.size(); ++index) {
            if (signal[index - 1] < 0.5f && signal[index] >= 0.5f) ++rising;
        }
        CHECK(std::abs(rising - rate_hz) <= 1.0);
    }
}

TEST_CASE("Pulse shape runs from sine to narrow pulse") {
    CHECK_THAT(pulse_shape(0.5, 0.0), Catch::Matchers::WithinAbs(1.0, 1e-12));
    CHECK_THAT(pulse_shape(0.25, 0.0), Catch::Matchers::WithinAbs(0.5, 1e-12));
    CHECK(pulse_shape(0.25, 1.0) < 0.001);
}

namespace {

double _level_db(const std::vector<float>& output, double frequency_hz) {
    return 10.0 * std::log10(test::goertzel_power(output, frequency_hz) + 1e-30);
}

// Frequencies between successive upward zero crossings (sub-sample interpolated).
std::vector<double> _cycle_frequencies(const std::vector<float>& output) {
    std::vector<double> crossings;
    for (std::size_t index = 1; index < output.size(); ++index) {
        if (output[index - 1] < 0.0f && output[index] >= 0.0f) {
            const double fraction = output[index - 1] / (output[index - 1] - output[index]);
            crossings.push_back(static_cast<double>(index - 1) + fraction);
        }
    }
    std::vector<double> frequencies;
    for (std::size_t index = 1; index < crossings.size(); ++index) {
        frequencies.push_back(SAMPLE_RATE / (crossings[index] - crossings[index - 1]));
    }
    return frequencies;
}

}  // namespace

TEST_CASE("Explicit harmonic levels replace tilt and partial count") {
    SpectrumSettings spectrum = _single_partial();
    spectrum.partial_count = 20;
    spectrum.detune_cents = 0.0;  // exact harmonics, so the Goertzel bins hit them
    spectrum.set_harmonic_levels({0.0, -10.0, -25.0});
    const auto output = _render(spectrum, 1.0, [](double) { return 200.0; });
    const double fundamental = _level_db(output, 200.0);
    CHECK_THAT(_level_db(output, 400.0) - fundamental, Catch::Matchers::WithinAbs(-10.0, 0.5));
    CHECK_THAT(_level_db(output, 600.0) - fundamental, Catch::Matchers::WithinAbs(-25.0, 0.5));
    CHECK(_level_db(output, 800.0) - fundamental < -60.0);  // unwindowed Goertzel leaks ~-70 dB
}

TEST_CASE("Low-pass follows the pitch at 12 dB per octave") {
    CHECK_THAT(lowpass_gain(3.0, 0.0), Catch::Matchers::WithinAbs(1.0, 1e-12));
    CHECK_THAT(20.0 * std::log10(lowpass_gain(3.0, 3.0)), Catch::Matchers::WithinAbs(-3.01, 0.01));
    CHECK_THAT(20.0 * std::log10(lowpass_gain(24.0, 3.0)), Catch::Matchers::WithinAbs(-36.1, 0.1));
    SpectrumSettings spectrum = _single_partial();
    spectrum.detune_cents = 0.0;
    spectrum.set_harmonic_levels({0.0, 0.0, 0.0, 0.0, 0.0, 0.0});
    spectrum.lowpass_harmonic = 3.0;
    for (const double fundamental_hz : {100.0, 800.0}) {
        CAPTURE(fundamental_hz);
        const auto output = _render(spectrum, 1.0, [&](double) { return fundamental_hz; });
        const double sixth = _level_db(output, 6.0 * fundamental_hz) - _level_db(output, fundamental_hz);
        const double expected = 20.0 * std::log10(lowpass_gain(6.0, 3.0) / lowpass_gain(1.0, 3.0));
        CHECK_THAT(sixth, Catch::Matchers::WithinAbs(expected, 0.5));
    }
}

TEST_CASE("Micro FM stays within its depth and does move") {
    SpectrumSettings spectrum = _single_partial();
    spectrum.micro_fm_cents = 20.0;
    const auto output = _render(spectrum, 2.0, [](double) { return 1000.0; });
    const auto frequencies = _cycle_frequencies(output);
    const auto [lowest, highest] = std::minmax_element(frequencies.begin() + 10, frequencies.end());
    const double low_cents = 1200.0 * std::log2(*lowest / 1000.0);
    const double high_cents = 1200.0 * std::log2(*highest / 1000.0);
    CHECK(low_cents > -20.5);
    CHECK(high_cents < 20.5);
    CHECK(high_cents - low_cents > 10.0);
}

TEST_CASE("Micro AM stays within its depth and does move") {
    SpectrumSettings spectrum = _single_partial();
    spectrum.micro_am_depth = 0.2;
    const auto output = _render(spectrum, 2.0, [](double) { return 1000.0; });
    // Normalised single partial has level 1; peaks per 48-sample cycle trace the tremolo.
    float lowest = 2.0f;
    float highest = 0.0f;
    for (std::size_t start = 4800; start + 48 <= output.size(); start += 48) {
        float peak = 0.0f;
        for (std::size_t index = start; index < start + 48; ++index) peak = std::max(peak, std::abs(output[index]));
        lowest = std::min(lowest, peak);
        highest = std::max(highest, peak);
    }
    CHECK(lowest > 0.79f);
    CHECK(highest < 1.21f);
    CHECK(highest - lowest > 0.1f);
}
