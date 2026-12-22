// Voice environment: level and cutoff fall monotonically with distance, echo polarity
// and delay match the settings, stereo placement gives level and time differences.
#include "test_signals.hpp"

#include <whale_engine/distance_model.hpp>
#include <whale_engine/multipath_echo.hpp>
#include <whale_engine/stereo_placer.hpp>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <vector>

namespace {

using namespace whale_engine;

std::vector<float> _sine(double frequency_hz, int samples) {
    std::vector<float> signal(static_cast<std::size_t>(samples));
    for (int index = 0; index < samples; ++index) {
        signal[static_cast<std::size_t>(index)] =
            static_cast<float>(std::sin(2.0 * std::numbers::pi * frequency_hz * index / test::SAMPLE_RATE));
    }
    return signal;
}

// Power of a sine at `frequency_hz` after the distance model (second half, past settling).
double _power_after_distance(double distance, double frequency_hz) {
    DistanceModel model;
    model.prepare(test::SAMPLE_RATE);
    model.reset(distance);
    auto signal = _sine(frequency_hz, 9600);
    for (float& sample : signal) sample = model.process(sample);
    return test::goertzel_power(std::span(signal).subspan(4800), frequency_hz);
}

}  // namespace

TEST_CASE("level, cutoff and measured treble fall monotonically with distance", "[environment]") {
    DistanceParameters previous = distance_parameters(0.0);
    double previous_treble = _power_after_distance(0.0, 3000.0);
    for (int step = 1; step <= 10; ++step) {
        const double distance = step / 10.0;
        const DistanceParameters current = distance_parameters(distance);
        CHECK(current.gain < previous.gain);
        CHECK(current.cutoff_hz < previous.cutoff_hz);
        CHECK(current.reverb_send > previous.reverb_send);
        const double treble = _power_after_distance(distance, 3000.0);
        CHECK(treble < previous_treble);
        previous = current;
        previous_treble = treble;
    }
    CHECK(std::abs(20.0 * std::log10(distance_parameters(1.0).gain) + 24.0) < 1e-9);
    // Far away the treble drops much more than the bass (low-pass, not only gain).
    const double bass_drop = _power_after_distance(0.0, 100.0) / _power_after_distance(1.0, 100.0);
    const double treble_drop = _power_after_distance(0.0, 3000.0) / _power_after_distance(1.0, 3000.0);
    CHECK(treble_drop > 100.0 * bass_drop);
}

TEST_CASE("distance changes glide without jumps", "[environment]") {
    DistanceModel model;
    model.prepare(test::SAMPLE_RATE);
    model.reset(0.0);
    float previous = 0.0F;
    double largest_step = 0.0;
    for (int index = 0; index < 48000; ++index) {
        if (index == 24000) model.set_distance(1.0);
        const float sample = model.process(0.5F);   // DC: output follows the gain only
        if (index > 100) largest_step = std::max(largest_step, static_cast<double>(std::abs(sample - previous)));
        previous = sample;
    }
    CHECK(largest_step < 0.001);
    CHECK(std::abs(previous - 0.5 * distance_parameters(1.0).gain) < 0.01);
}

TEST_CASE("echoes arrive with the set delay and polarity, surface inverted", "[environment]") {
    MultipathEcho echo;
    echo.prepare(test::SAMPLE_RATE);
    MultipathSettings settings;
    settings.echoes[0] = {0.010, -0.5};
    settings.echoes[1] = {0.025, 0.3};
    settings.echo_count = 2;
    settings.drift_depth_s = 0.0;
    echo.set(settings);
    std::vector<float> response(4800);
    for (std::size_t index = 0; index < response.size(); ++index) response[index] = echo.process(index == 0 ? 1.0F : 0.0F);
    CHECK(response[0] == 1.0F);
    CHECK(std::abs(response[480] + 0.5F) < 1e-6);
    CHECK(std::abs(response[1200] - 0.3F) < 1e-6);
    double rest = 0.0;
    for (std::size_t index = 1; index < response.size(); ++index) {
        if (index != 480 && index != 1200) rest += std::abs(response[index]);
    }
    CHECK(rest < 1e-6);
}

TEST_CASE("distance echo pattern: surface inverted, 2 to 4 echoes, delays shrink", "[environment]") {
    const MultipathSettings near = multipath_for_distance(0.0);
    const MultipathSettings far = multipath_for_distance(1.0);
    CHECK(near.echo_count == 2);
    CHECK(far.echo_count == 4);
    CHECK(near.echoes[0].gain < 0.0);
    CHECK(near.echoes[1].gain > 0.0);
    CHECK(far.echoes[0].delay_s < near.echoes[0].delay_s);
}

TEST_CASE("drift shifts the pitch only slightly", "[environment]") {
    MultipathEcho echo;
    echo.prepare(test::SAMPLE_RATE);
    MultipathSettings settings = multipath_for_distance(0.0);
    settings.echo_count = 0;
    settings.drift_rate_hz = 0.5;   // faster than the default so the test sees a full cycle
    echo.set(settings);
    auto signal = _sine(1000.0, 96000);
    for (float& sample : signal) sample = echo.process(sample);
    CHECK(test::is_finite(signal));
    // Doppler at 0.5 Hz × 2 ms depth: ±0.6 %; the energy stays near 1 kHz.
    const double peak = test::strongest_frequency(signal, 950.0, 1050.0, 1.0);
    CHECK(std::abs(peak - 1000.0) < 10.0);
}

TEST_CASE("pan sets level and interaural delay", "[environment]") {
    StereoPlacer placer;
    placer.prepare(test::SAMPLE_RATE);
    placer.reset(1.0);
    std::vector<float> left(200);
    std::vector<float> right(200);
    for (std::size_t index = 0; index < left.size(); ++index) placer.process(index == 0 ? 1.0F : 0.0F, left[index], right[index]);
    CHECK(right[0] > 0.99F);   // near ear: immediate, full level
    CHECK(std::abs(left[0]) < 1e-6F);
    // Hard right: the left gain is cos(π/2) ≈ 0, so check the delay at a half-right position.
    placer.reset(0.5);
    for (std::size_t index = 0; index < left.size(); ++index) placer.process(index == 0 ? 1.0F : 0.0F, left[index], right[index]);
    const double delay = 0.5 * MAX_INTERAURAL_DELAY_S * test::SAMPLE_RATE;   // 14.4 samples
    const auto first = static_cast<std::size_t>(delay);
    CHECK(right[0] > left[first] + left[first + 1]);
    CHECK(left[first] + left[first + 1] > 0.3F);
    CHECK(std::abs(left[first - 2]) < 1e-6F);
}
