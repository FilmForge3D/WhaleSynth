// Waves: levels, octave bands and the spray's threshold against the prototype
// waves.py, block sizes, determinism, off = untouched buffers, ramps without clicks, no allocation.
#include "test_signals.hpp"

#include <whale_engine/waves.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <span>
#include <vector>

namespace {

using namespace whale_engine;

using Stereo = std::array<std::vector<float>, 2>;

struct Sea {
    Stereo rush, surf, rumble;
    bool operator==(const Sea&) const = default;
};

Sea _silence(double seconds) {
    const std::vector<float> empty(static_cast<std::size_t>(seconds * test::SAMPLE_RATE));
    const Stereo pair{empty, empty};
    return {pair, pair, pair};
}

void _render(Waves& waves, Sea& sea, int block) {
    const int samples = static_cast<int>(sea.rush[0].size());
    const auto at = [](Stereo& signal, int start) { return WaveOutput{signal[0].data() + start, signal[1].data() + start}; };
    for (int done = 0; done < samples; done += block) {
        waves.process(at(sea.rush, done), at(sea.surf, done), at(sea.rumble, done), std::min(block, samples - done));
    }
}

Sea _waves(const WaveSettings& settings, double seconds, int block, std::uint64_t seed = 1) {
    Waves waves;
    waves.prepare(test::SAMPLE_RATE, seed);
    waves.set(settings);
    Sea sea = _silence(seconds);
    _render(waves, sea, block);
    return sea;
}

double _power(const Stereo& signal) {
    const double left = test::rms(signal[0]);
    const double right = test::rms(signal[1]);
    return 0.5 * (left * left + right * right);
}

// Share of the power in the octave around `centre_hz`, in dB: mean Goertzel power over many short frames.
double _octave_db(const Stereo& signal, double centre_hz) {
    constexpr int FRAME = 4800;   // 10 Hz lines
    constexpr int STRIDE = 8;     // every eighth frame: 0.8 s apart, short against the swell
    const double step_hz = 10.0 * std::max(1.0, std::round(centre_hz / 400.0));
    double band = 0.0;
    for (const auto& side : signal) {
        for (std::size_t start = 0; start + FRAME <= side.size(); start += STRIDE * FRAME) {
            const std::span<const float> frame(side.data() + start, FRAME);
            // Wide octaves need only some of the 10 Hz lines: the noise is smooth.
            for (double hz = centre_hz / std::numbers::sqrt2; hz < centre_hz * std::numbers::sqrt2; hz += step_hz) {
                band += step_hz / 10.0 * test::goertzel_power(frame, hz);
            }
        }
    }
    // Parseval: a line holds power 2 |X|^2 / N^2 of the frame's mean square.
    const double frames = std::ceil(std::floor(static_cast<double>(signal[0].size()) / FRAME) / STRIDE);
    const double mean_square = 2.0 * band / (static_cast<double>(FRAME) * FRAME) / (2.0 * frames);
    return 10.0 * std::log10(mean_square / _power(signal));
}

struct Expected {
    Stereo Sea::*part;
    double level_db;   // against the rush's level
    std::vector<std::array<double, 2>> octaves;
};

// waves.components(120, storm), mean of 4 seeds; surf includes the spray.
void _check_against_prototype(double storm, const std::vector<Expected>& expected) {
    constexpr double SEEDS = 4.0;
    std::vector<Sea> seas;
    for (std::uint64_t seed = 1; seed <= 4; ++seed) seas.push_back(_waves({-30.0, storm}, 120.0, 512, seed));
    for (const Expected& row : expected) {
        INFO("row " << &row - expected.data());
        double power = 0.0;
        for (const Sea& sea : seas) power += _power(sea.*row.part) / SEEDS;
        CHECK(10.0 * std::log10(power) == Catch::Approx(-30.0 + row.level_db).margin(1.0));
        for (const auto& [centre, level] : row.octaves) {
            INFO(centre);
            // The swell moves the upper octaves, so one seed is not enough.
            double measured = 0.0;
            for (const Sea& sea : seas) measured += _octave_db(sea.*row.part, centre) / SEEDS;
            CHECK(measured == Catch::Approx(level).margin(1.5));
        }
    }
}

}  // namespace

TEST_CASE("Calm waves have the prototype's levels and octave bands", "[waves]") {
    _check_against_prototype(0.0, {
        {&Sea::rush, -1.1, {{125.0, -5.7}, {250.0, -4.5}, {500.0, -6.8}, {1000.0, -13.1}}},
        {&Sea::rumble, 1.8, {{63.0, -5.4}, {125.0, -6.7}, {250.0, -12.1}}},
    });
}

TEST_CASE("Half a storm has the prototype's levels and octave bands", "[waves]") {
    _check_against_prototype(0.5, {
        {&Sea::rush, -0.8, {{125.0, -7.5}, {250.0, -5.1}, {500.0, -5.2}, {1000.0, -9.2}}},
        {&Sea::surf, -0.1, {{125.0, -11.2}, {500.0, -6.9}, {1000.0, -6.3}, {2000.0, -7.1}, {4000.0, -10.1}, {8000.0, -16.9}}},
        {&Sea::rumble, 4.9, {{63.0, -5.2}, {125.0, -7.0}, {250.0, -13.0}}},
    });
}

TEST_CASE("A full storm has the prototype's levels and octave bands", "[waves]") {
    _check_against_prototype(1.0, {
        {&Sea::rush, -0.6, {{125.0, -9.3}, {250.0, -6.5}, {500.0, -4.9}, {1000.0, -6.5}}},
        {&Sea::surf, 2.7, {{125.0, -11.3}, {500.0, -7.1}, {1000.0, -6.7}, {2000.0, -7.6}, {4000.0, -9.7}, {8000.0, -12.7}}},
        {&Sea::rumble, 6.5, {{63.0, -5.2}, {125.0, -7.1}, {250.0, -13.2}}},
    });
}

TEST_CASE("Breakers and spray begin at their thresholds", "[waves]") {
    CHECK(_power(_waves({-30.0, 0.1}, 30.0, 512).surf) == 0.0);
    CHECK(_power(_waves({-30.0, 0.3}, 30.0, 512).surf) > 0.0);
    CHECK(spray_share(0.0) == 0.0);
    CHECK(spray_share(0.45) == 0.0);
    CHECK(spray_share(0.6) > 0.0);
    CHECK(spray_share(1.0) == 1.0);
}

TEST_CASE("Waves are block-size independent and deterministic", "[waves]") {
    const WaveSettings settings{-30.0, 1.0};
    const Sea reference = _waves(settings, 6.0, 1);
    CHECK(_power(reference.surf) > 0.0);
    for (const int block : {32, 512, 1013}) CHECK(_waves(settings, 6.0, block) == reference);
    CHECK(_waves(settings, 6.0, 512, 2) != reference);
    CHECK(reference.rush[0] != reference.rush[1]);
}

TEST_CASE("Waves switch on and off without a click and then leave the buffers alone", "[waves]") {
    Waves waves;
    waves.prepare(test::SAMPLE_RATE, 1);
    Sea sea = _silence(1.0);
    _render(waves, sea, 512);
    CHECK(sea == _silence(1.0));
    waves.set({-20.0, 1.0});
    _render(waves, sea, 512);
    CHECK(test::rms(std::span(sea.rush[0]).first(32)) < 0.003);   // fades in
    waves.set({WAVES_SILENT_DB, 1.0});
    sea = _silence(2.0);
    _render(waves, sea, 512);
    for (const Stereo* part : {&sea.rush, &sea.rumble}) {
        CHECK(test::rms(std::span((*part)[0]).first(480)) > 0.0);
        CHECK(test::rms(std::span((*part)[0]).subspan(48000)) == 0.0);
    }
    CHECK(test::rms(std::span(sea.surf[0]).subspan(48000)) == 0.0);
}

TEST_CASE("Waves allocate nothing after prepare", "[waves]") {
    Waves waves;
    waves.prepare(test::SAMPLE_RATE, 1);
    Sea sea = _silence(8.0);
    const auto before = test::allocation_count.load();
    waves.set({-30.0, 1.0});
    _render(waves, sea, 512);
    CHECK(test::allocation_count.load() == before);
}
