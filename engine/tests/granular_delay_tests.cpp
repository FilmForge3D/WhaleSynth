// Granular delay (species plan N19): grain length and density, delays, pitch shift, decay at the
// highest feedback, bit-identical when off, block sizes, determinism, no allocation.
#include "test_signals.hpp"

#include <whale_engine/granular_delay.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>
#include <vector>

namespace {

using namespace whale_engine;

GranularSettings _settings() {
    GranularSettings settings;
    settings.mix = 1.0;
    return settings;
}

// `signal` followed by silence up to `seconds`, through the effect.
std::vector<float> _run(const GranularSettings& settings, std::vector<float> signal, double seconds, int block, std::uint64_t seed = 1) {
    GranularDelay delay;
    delay.prepare(test::SAMPLE_RATE, seed);
    delay.set(settings);
    signal.resize(static_cast<std::size_t>(seconds * test::SAMPLE_RATE), 0.0f);
    const int samples = static_cast<int>(signal.size());
    for (int done = 0; done < samples; done += block) delay.process(signal.data() + done, std::min(block, samples - done));
    return signal;
}

std::vector<float> _sine(double hz, double seconds) {
    std::vector<float> signal(static_cast<std::size_t>(seconds * test::SAMPLE_RATE));
    for (std::size_t index = 0; index < signal.size(); ++index) {
        signal[index] = static_cast<float>(0.5 * std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(index) / test::SAMPLE_RATE));
    }
    return signal;
}

}  // namespace

TEST_CASE("Grains have their length and come at their density", "[granular_delay]") {
    GranularSettings settings = _settings();
    settings.length_s = 0.25;
    settings.density_per_s = 1.0;   // at least 0.5 s apart: grains stay separate
    settings.feedback = 0.0;
    settings.delay_s = 0.5;
    settings.spread_s = 0.0;
    GranularDelay delay;
    delay.prepare(test::SAMPLE_RATE, 1);
    delay.set(settings);
    std::vector<float> signal(48000 * 60, 1.0f);   // a constant shows the grains' windows
    delay.process(signal.data(), static_cast<int>(signal.size()));
    CHECK(static_cast<double>(delay.grains_started()) == Catch::Approx(60.0).epsilon(0.1));
    int sounding = 0;
    for (std::size_t index = 48000 * 2; index < signal.size(); ++index) sounding += signal[index] > 1e-7f;
    int grains = 0;
    for (std::size_t index = 48000 * 2; index < signal.size(); ++index) grains += signal[index] > 1e-7f && signal[index - 1] <= 1e-7f;
    CHECK(static_cast<double>(sounding) / grains / test::SAMPLE_RATE == Catch::Approx(0.25).epsilon(0.03));
    CHECK(*std::max_element(signal.begin() + 48000 * 2, signal.end()) == Catch::Approx(1.0f).epsilon(0.01));
}

TEST_CASE("Grains read within their delay range", "[granular_delay]") {
    GranularSettings settings = _settings();
    settings.length_s = 0.05;
    settings.density_per_s = 20.0;
    settings.feedback = 0.0;
    settings.delay_s = 1.0;
    settings.spread_s = 1.0;
    // A burst of 0.1 s comes back between 1 s and 2 s + 0.1 s later and nowhere else.
    const auto output = _run(settings, std::vector<float>(_sine(400.0, 0.1)), 4.0, 512);
    const auto level = [&](double from, double to) {
        return test::rms(std::span(output).subspan(static_cast<std::size_t>(from * 48000), static_cast<std::size_t>((to - from) * 48000)));
    };
    CHECK(level(0.55, 0.99) == 0.0);
    CHECK(level(1.0, 2.1) > 0.005);
    CHECK(level(2.2, 4.0) == 0.0);
}

TEST_CASE("Shifted grains sound at their interval", "[granular_delay]") {
    GranularSettings settings = _settings();
    settings.feedback = 0.0;
    settings.shift_semitones = 12.0;
    settings.shift_share = 1.0;
    const auto output = _run(settings, _sine(300.0, 8.0), 8.0, 512);
    const auto late = std::span(output).subspan(48000 * 6, 48000);
    CHECK(test::strongest_frequency(late, 200.0, 700.0, 5.0) == Catch::Approx(600.0).epsilon(0.02));
}

TEST_CASE("The highest feedback dies away", "[granular_delay]") {
    for (const double spread_s : {0.0, 3.0}) {
        GranularSettings settings = _settings();
        settings.feedback = 0.95;
        settings.density_per_s = 20.0;
        settings.length_s = 2.0;
        settings.delay_s = 0.3;
        settings.spread_s = spread_s;
        const auto output = _run(settings, _sine(220.0, 5.0), 120.0, 512);
        REQUIRE(test::is_finite(output));
        const double early = test::rms(std::span(output).subspan(48000 * 6, 48000 * 5));
        const double late = test::rms(std::span(output).subspan(48000 * 110, 48000 * 5));
        CHECK(*std::ranges::max_element(output) < 2.0f);
        CHECK(late < 0.5 * early);
    }
}

TEST_CASE("Without a mix the granular delay changes nothing", "[granular_delay]") {
    const auto input = _sine(300.0, 1.0);
    GranularSettings settings = _settings();
    settings.mix = 0.0;
    CHECK(_run(settings, input, 1.0, 512) == input);
}

TEST_CASE("The granular delay is block-size independent, deterministic and allocates nothing", "[granular_delay]") {
    GranularSettings settings = _settings();
    settings.mix = 0.6;
    settings.shift_semitones = -5.0;
    settings.shift_share = 0.5;
    const auto reference = _run(settings, _sine(300.0, 3.0), 6.0, 1);
    for (const int block : {32, 512, 1013}) CHECK(_run(settings, _sine(300.0, 3.0), 6.0, block) == reference);
    CHECK(_run(settings, _sine(300.0, 3.0), 6.0, 512, 2) != reference);

    GranularDelay delay;
    delay.prepare(test::SAMPLE_RATE, 1);
    std::vector<float> signal(48000, 0.1f);
    const auto before = test::allocation_count.load();
    delay.set(settings);
    delay.process(signal.data(), 48000);
    CHECK(test::allocation_count.load() == before);
}
