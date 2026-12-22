// OutputSafety: DC disappears, the ceiling holds at +20 dB overdrive, low cut works,
// no NaN or denormals come out, quiet material passes unchanged.
#include "test_signals.hpp"

#include <whale_engine/output_safety.hpp>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

namespace {

using namespace whale_engine;

// Runs a sine (plus `dc`) of `amplitude` through the stage; returns the left channel.
std::vector<float> _run(OutputSafety& safety, double frequency_hz, double amplitude, double dc, int samples) {
    std::vector<float> output(static_cast<std::size_t>(samples));
    for (int index = 0; index < samples; ++index) {
        const double value = dc + amplitude * std::sin(2.0 * std::numbers::pi * frequency_hz * index / test::SAMPLE_RATE);
        float left = static_cast<float>(value);
        float right = static_cast<float>(value);
        safety.process(left, right);
        output[static_cast<std::size_t>(index)] = left;
    }
    return output;
}

double _mean(std::span<const float> signal) {
    double sum = 0.0;
    for (const float sample : signal) sum += sample;
    return sum / static_cast<double>(signal.size());
}

}  // namespace

TEST_CASE("DC disappears", "[safety]") {
    OutputSafety safety;
    safety.prepare(test::SAMPLE_RATE);
    const auto output = _run(safety, 200.0, 0.1, 0.3, 96000);
    CHECK(std::abs(_mean(std::span(output).subspan(48000))) < 1e-3);
}

TEST_CASE("ceiling holds at +20 dB overdrive", "[safety]") {
    OutputSafety safety;
    safety.prepare(test::SAMPLE_RATE);
    const double ceiling = std::pow(10.0, CEILING_DBFS / 20.0);
    const auto output = _run(safety, 100.0, 10.0, 0.0, 48000);   // +20 dBFS
    double peak = 0.0;
    for (const float sample : output) peak = std::max(peak, static_cast<double>(std::abs(sample)));
    CHECK(peak <= ceiling);
    CHECK(peak > 0.5);
}

TEST_CASE("quiet material passes unchanged", "[safety]") {
    OutputSafety safety;
    safety.prepare(test::SAMPLE_RATE);
    const auto output = _run(safety, 440.0, 0.25, 0.0, 48000);
    const double level = test::rms(std::span(output).subspan(24000));
    CHECK(std::abs(level / (0.25 / std::sqrt(2.0)) - 1.0) < 0.01);
}

TEST_CASE("low cut removes infrasound, keeps the audible band", "[safety]") {
    OutputSafety safety;
    safety.prepare(test::SAMPLE_RATE);
    safety.set_low_cut(LowCut::hz30);
    const auto infra = _run(safety, 8.0, 0.4, 0.0, 96000);
    safety.reset();
    const auto audible = _run(safety, 200.0, 0.4, 0.0, 48000);
    CHECK(test::rms(std::span(infra).subspan(48000)) < 0.1 * test::rms(std::span(audible).subspan(24000)));
}

TEST_CASE("no NaN, no denormals", "[safety]") {
    OutputSafety safety;
    safety.prepare(test::SAMPLE_RATE);
    safety.set_low_cut(LowCut::hz20);
    float left = std::numeric_limits<float>::quiet_NaN();
    float right = 0.5F;
    safety.process(left, right);
    CHECK(left == 0.0F);
    CHECK(right == 0.0F);
    _run(safety, 100.0, 0.5, 0.0, 4800);
    bool has_denormal = false;
    for (int index = 0; index < 480000; ++index) {   // 10 s of silence after signal
        left = right = 0.0F;
        safety.process(left, right);
        has_denormal |= left != 0.0F && std::fpclassify(left) == FP_SUBNORMAL;
    }
    CHECK_FALSE(has_denormal);
}
