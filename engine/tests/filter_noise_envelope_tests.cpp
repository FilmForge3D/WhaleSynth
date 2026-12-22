// Filters, noise and envelope: centre frequency, stability under modulation, noise slopes,
// click-free envelope with correct time constants.
#include "test_signals.hpp"

#include <whale_engine/envelope.hpp>
#include <whale_engine/formant_bank.hpp>
#include <whale_engine/noise.hpp>
#include <whale_engine/state_variable_filter.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <numbers>
#include <vector>

using namespace whale_engine;
using whale_engine::test::SAMPLE_RATE;

namespace {

// Steady-state band-pass gain of `filter` for a sine at `frequency_hz`.
double _band_gain(StateVariableFilter& filter, double frequency_hz) {
    filter.reset();
    double peak = 0.0;
    const int samples = static_cast<int>(SAMPLE_RATE / 4);
    for (int index = 0; index < samples; ++index) {
        const float input = static_cast<float>(std::sin(2.0 * std::numbers::pi * frequency_hz * index / SAMPLE_RATE));
        const float output = filter.process(input).band;
        if (index > samples / 2) peak = std::max(peak, static_cast<double>(std::abs(output)));
    }
    return peak;
}

// Band power of `signal` through a constant-Q band-pass at `centre_hz`, in dB.
double _band_power_db(const std::vector<float>& signal, double centre_hz) {
    StateVariableFilter filter;
    filter.prepare(SAMPLE_RATE);
    filter.set(centre_hz, 2.0);
    double sum = 0.0;
    for (const float sample : signal) {
        const double band = filter.process(sample).band;
        sum += band * band;
    }
    return 10.0 * std::log10(sum / static_cast<double>(signal.size()));
}

// Least-squares slope of band power per octave between 200 Hz and 6.4 kHz, in dB.
double _band_slope_db_per_octave(NoiseColor color) {
    NoiseSource source;
    source.prepare(SAMPLE_RATE, 5);
    std::vector<float> signal(static_cast<std::size_t>(20 * SAMPLE_RATE));
    for (float& sample : signal) sample = source.next_raw(color);
    double sum_octave = 0.0, sum_db = 0.0, sum_octave_db = 0.0, sum_octave_square = 0.0;
    constexpr int BAND_COUNT = 6;
    for (int octave = 0; octave < BAND_COUNT; ++octave) {
        const double db = _band_power_db(signal, 200.0 * std::exp2(octave));
        sum_octave += octave;
        sum_db += db;
        sum_octave_db += octave * db;
        sum_octave_square += octave * octave;
    }
    return (BAND_COUNT * sum_octave_db - sum_octave * sum_db) / (BAND_COUNT * sum_octave_square - sum_octave * sum_octave);
}

}  // namespace

TEST_CASE("Band-pass peaks at its centre frequency within 2 percent") {
    StateVariableFilter filter;
    filter.prepare(SAMPLE_RATE);
    for (const double centre_hz : {150.0, 1000.0, 6000.0}) {
        CAPTURE(centre_hz);
        filter.set(centre_hz, 6.0);
        double best_hz = 0.0;
        double best_gain = 0.0;
        for (double ratio = 0.9; ratio <= 1.1; ratio += 0.0025) {
            const double gain = _band_gain(filter, centre_hz * ratio);
            if (gain > best_gain) {
                best_gain = gain;
                best_hz = centre_hz * ratio;
            }
        }
        CHECK_THAT(best_hz, Catch::Matchers::WithinRel(centre_hz, 0.02));
        CHECK_THAT(best_gain, Catch::Matchers::WithinAbs(1.0, 0.02));
    }
}

TEST_CASE("Filter stays stable under audio-rate cutoff modulation") {
    StateVariableFilter filter;
    filter.prepare(SAMPLE_RATE);
    NoiseSource source;
    source.prepare(SAMPLE_RATE, 1);
    double peak = 0.0;
    for (int index = 0; index < static_cast<int>(SAMPLE_RATE); ++index) {
        // Cutoff jumps between 50 Hz and 20 kHz at 1 kHz, resonance 20.
        const double cutoff = (index / 24) % 2 == 0 ? 50.0 : 20000.0;
        filter.set(cutoff, 20.0);
        const auto outputs = filter.process(source.next_raw(NoiseColor::white));
        REQUIRE(std::isfinite(outputs.low));
        REQUIRE(std::isfinite(outputs.band));
        peak = std::max(peak, static_cast<double>(std::abs(outputs.band)));
    }
    CHECK(peak < 50.0);
}

TEST_CASE("Formant bank with amount 0 passes the signal, with bands it filters") {
    FormantBank bank;
    bank.prepare(SAMPLE_RATE);
    FormantSettings settings;
    settings.count = 2;
    settings.start_hz = {600.0, 1800.0};
    settings.end_hz = {1200.0, 2400.0};
    settings.amount = 0.0;
    bank.set_progress(settings, 0.5);
    std::vector<float> signal{0.25f, -0.5f, 1.0f};
    const std::vector<float> original = signal;
    bank.process(signal.data(), 3);
    CHECK(signal == original);
}

TEST_CASE("Noise colours have the expected spectral slopes") {
    // Constant-Q bands widen by one octave per octave (+3 dB), so band power slope = density
    // slope + 3 dB: white +3, pink 0 (density −3 dB/oct), brown −3 (density −6 dB/oct).
    CHECK_THAT(_band_slope_db_per_octave(NoiseColor::white), Catch::Matchers::WithinAbs(3.0, 1.0));
    CHECK_THAT(_band_slope_db_per_octave(NoiseColor::pink), Catch::Matchers::WithinAbs(0.0, 1.0));
    CHECK_THAT(_band_slope_db_per_octave(NoiseColor::brown), Catch::Matchers::WithinAbs(-3.0, 1.0));
}

TEST_CASE("N12g: a second band-pass steepens the skirts of the noise by 6 dB per octave") {
    const auto skirt_db = [](int order) {
        whale_engine::NoiseSettings settings;
        settings.level = 1.0;
        settings.follows_pitch = false;
        settings.band_hz = 500.0;
        settings.band_order = order;
        NoiseSource source;
        source.prepare(SAMPLE_RATE, 5);
        std::vector<float> signal(static_cast<std::size_t>(10 * SAMPLE_RATE));
        for (std::size_t start = 0; start < signal.size(); start += 32) {
            source.set_block(settings, 100.0);
            source.add_to(signal.data() + start, 32);
        }
        // Two octaves of the skirt, through a high-pass steep enough not to see the band itself.
        std::vector<float> high(signal);
        for (int pass = 0; pass < 2; ++pass) {
            StateVariableFilter filter;
            filter.prepare(SAMPLE_RATE);
            filter.set(4000.0, 0.7);
            for (float& sample : high) sample = filter.process(sample).high;
        }
        return _band_power_db(high, 8000.0) - _band_power_db(signal, 500.0);
    };
    // Four octaves above the centre: 24 dB more per extra pass, less the band's own narrowing.
    CHECK(skirt_db(2) < skirt_db(1) - 18.0);
    CHECK(skirt_db(3) < skirt_db(2) - 15.0);
}

TEST_CASE("Raw noise stays roughly in unit range for every colour") {
    for (const NoiseColor color : {NoiseColor::white, NoiseColor::pink, NoiseColor::brown}) {
        CAPTURE(static_cast<int>(color));
        NoiseSource source;
        source.prepare(SAMPLE_RATE, 8);
        std::vector<float> signal(static_cast<std::size_t>(10 * SAMPLE_RATE));
        for (float& sample : signal) sample = source.next_raw(color);
        const double level = test::rms(signal);
        CHECK(level > 0.1);
        CHECK(level < 0.7);
    }
}

TEST_CASE("Envelope attack is click-free and reaches 1 after the attack time") {
    Envelope envelope;
    envelope.prepare(SAMPLE_RATE);
    const EnvelopeSettings settings{0.02, 0.5, 0.0};
    envelope.start(settings);
    const int attack_samples = static_cast<int>(0.02 * SAMPLE_RATE);
    float previous = 0.0f;
    double largest_step = 0.0;
    for (int index = 0; index < attack_samples; ++index) {
        const float value = envelope.next();
        largest_step = std::max(largest_step, static_cast<double>(value - previous));
        previous = value;
    }
    CHECK_THAT(previous, Catch::Matchers::WithinAbs(1.0, 1e-6));
    // Sine-squared attack: steepest step = π / (2·N) = 0.0016 for N = 960 samples.
    CHECK(largest_step < 0.002);
}

TEST_CASE("Envelope release falls by 60 dB after the release time and finishes") {
    Envelope envelope;
    envelope.prepare(SAMPLE_RATE);
    envelope.start({0.02, 0.5, 0.0});
    for (int index = 0; index < 2000; ++index) envelope.next();
    envelope.release();
    float value = 1.0f;
    for (int index = 0; index < static_cast<int>(0.5 * SAMPLE_RATE); ++index) value = envelope.next();
    CHECK_THAT(20.0 * std::log10(value), Catch::Matchers::WithinAbs(-60.0, 0.1));
    for (int index = 0; index < static_cast<int>(SAMPLE_RATE); ++index) envelope.next();
    CHECK(envelope.is_finished());
}

TEST_CASE("Pitch coupling adds the given dB per octave") {
    CHECK_THAT(20.0 * std::log10(pitch_coupling_gain(400.0, 200.0, 1.5)), Catch::Matchers::WithinAbs(1.5, 1e-9));
    CHECK(pitch_coupling_gain(200.0, 200.0, 3.0) == 1.0);
}
