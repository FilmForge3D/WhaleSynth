// Wind (species plan N18): level and octave bands against the prototype wind.py, gusts, block
// sizes, determinism, off = untouched buffers, ramps without clicks, air only, no allocation.
#include "test_signals.hpp"

#include <whale_engine/song_engine.hpp>
#include <whale_engine/wind.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <span>
#include <vector>

namespace {

using namespace whale_engine;

using Stereo = std::array<std::vector<float>, 2>;

Stereo _wind(const WindSettings& settings, double seconds, int block, std::uint64_t seed = 1) {
    Wind wind;
    wind.prepare(test::SAMPLE_RATE, seed);
    wind.set(settings);
    const int samples = static_cast<int>(seconds * test::SAMPLE_RATE);
    Stereo output{std::vector<float>(static_cast<std::size_t>(samples)), std::vector<float>(static_cast<std::size_t>(samples))};
    for (int done = 0; done < samples; done += block) {
        wind.process(output[0].data() + done, output[1].data() + done, std::min(block, samples - done));
    }
    return output;
}

double _power(const Stereo& signal) {
    const double left = test::rms(signal[0]);
    const double right = test::rms(signal[1]);
    return 0.5 * (left * left + right * right);
}

// Share of the power in the octave around `centre_hz`, in dB: mean Goertzel power over many short frames.
double _octave_db(const Stereo& signal, double centre_hz) {
    constexpr int FRAME = 4800;   // 10 Hz lines
    double band = 0.0;
    for (const auto& side : signal) {
        for (std::size_t start = 0; start + FRAME <= side.size(); start += FRAME) {
            const std::span<const float> frame(side.data() + start, FRAME);
            // Every 10 Hz line: the whistles are narrower than a coarser grid.
            for (double hz = centre_hz / std::numbers::sqrt2; hz < centre_hz * std::numbers::sqrt2; hz += 10.0) {
                band += test::goertzel_power(frame, hz);
            }
        }
    }
    // Parseval: a line holds power 2 |X|^2 / N^2 of the frame's mean square.
    const double frames = std::floor(static_cast<double>(signal[0].size()) / FRAME);
    const double mean_square = 2.0 * band / (static_cast<double>(FRAME) * FRAME) / (2.0 * frames);
    return 10.0 * std::log10(mean_square / _power(signal));
}

}  // namespace

TEST_CASE("Wind holds its level at any gust setting", "[wind]") {
    for (const double gust : {0.0, 0.5, 1.0}) {
        double power = 0.0;
        for (std::uint64_t seed = 1; seed <= 4; ++seed) power += _power(_wind({-30.0, gust}, 120.0, 512, seed)) / 4.0;
        CHECK(10.0 * std::log10(power) == Catch::Approx(-30.0).margin(1.0));
    }
}

TEST_CASE("Wind has the prototype's octave bands", "[wind]") {
    // wind.octave_levels of generate(120, -30, 0), mean of 6 seeds.
    const std::array<std::array<double, 2>, 6> bands = {{{63.0, -13.4}, {125.0, -11.8}, {250.0, -13.7}, {500.0, -1.6}, {1000.0, -9.1}, {2000.0, -21.1}}};
    // N18d: one whistle per upper band comes and goes on its own, so the bands are a mean of 3 seeds.
    std::array<Stereo, 3> winds;
    for (std::uint64_t seed = 1; seed <= winds.size(); ++seed) winds[seed - 1] = _wind({-30.0, 0.0}, 60.0, 512, seed);
    for (const auto& [centre, expected] : bands) {
        INFO(centre);
        double level = 0.0;
        for (const Stereo& wind : winds) level += _octave_db(wind, centre) / static_cast<double>(winds.size());
        CHECK(level == Catch::Approx(expected).margin(1.5));
    }
}

TEST_CASE("Gusts move the wind's level, calm wind stays even", "[wind]") {
    const auto spread_db = [](double gust) {
        // N18d: the whistles come and go on their own and now carry the level, so the gusts
        // are measured on the rush alone (three one-pole low-passes at 120 Hz, below every whistle).
        Stereo wind = _wind({-30.0, gust}, 60.0, 512);
        const double coefficient = std::exp(-2.0 * std::numbers::pi * 120.0 / test::SAMPLE_RATE);
        std::array<double, 3> states{};
        for (float& sample : wind[0]) {
            double value = sample;
            for (double& state : states) value = state = (1.0 - coefficient) * value + coefficient * state;
            sample = static_cast<float>(value);
        }
        double sum = 0.0;
        double squares = 0.0;
        for (std::size_t index = 0; index < 120; ++index) {
            const double level = 20.0 * std::log10(test::rms(std::span(wind[0]).subspan(index * 24000, 24000)) + 1e-9);
            sum += level / 120.0;
            squares += level * level / 120.0;
        }
        return std::sqrt(squares - sum * sum);
    };
    CHECK(spread_db(0.0) < 1.5);   // includes the fade-in
    CHECK(spread_db(1.0) > 1.6);   // N18b: gentler gusts
}

TEST_CASE("Wind is block-size independent and deterministic", "[wind]") {
    const WindSettings settings{-30.0, 0.7};
    const Stereo reference = _wind(settings, 2.0, 1);
    for (const int block : {32, 512, 1013}) CHECK(_wind(settings, 2.0, block) == reference);
    CHECK(_wind(settings, 2.0, 512, 2) != reference);
    CHECK(reference[0] != reference[1]);
}

TEST_CASE("Wind switches on and off without a click and then leaves the buffers alone", "[wind]") {
    Wind wind;
    wind.prepare(test::SAMPLE_RATE, 1);
    std::vector<float> left(48000, 0.25f);
    std::vector<float> right(48000, 0.25f);
    wind.process(left.data(), right.data(), 48000);
    CHECK(std::ranges::all_of(left, [](float sample) { return sample == 0.25f; }));
    std::ranges::fill(left, 0.0f);
    wind.set({-20.0, 0.5});
    wind.process(left.data(), right.data(), 32);
    CHECK(test::rms(std::span(left).first(32)) < 0.003);   // fades in
    wind.process(left.data(), right.data(), 48000);
    wind.set({WIND_SILENT_DB, 0.5});
    std::ranges::fill(left, 0.0f);
    wind.process(left.data(), right.data(), 48000);
    CHECK(test::rms(std::span(left).first(480)) > 0.0);
    CHECK(test::rms(std::span(left).subspan(24000)) == 0.0);
}

TEST_CASE("Wind blows only for profiles in the air and replaces the sea there", "[wind]") {
    const auto render = [](Medium medium, double wind_db, float sea_db) {
        // One inaudible click unit: only the atmosphere sounds.
        Profile profile;
        ProfileUnit unit;
        unit.id = "silent";
        unit.unit.clicks.is_active = true;
        unit.unit.clicks.level_db = -200.0;
        profile.units.push_back(unit);
        profile.phrases.push_back({.id = "one", .units = {0}});
        profile.themes.push_back({.id = "only", .phrase = 0});
        profile.song.order = {0};
        profile.environment.medium = medium;
        profile.environment.wind_db = wind_db;
        SongEngine engine;
        engine.prepare(test::SAMPLE_RATE, 1, 512);
        SongEngineSettings settings;
        settings.ambience.level_db = sea_db;
        engine.set(settings);
        engine.set_profile(&profile);
        std::vector<float> left(96000);
        std::vector<float> right(96000);
        engine.render(left.data(), right.data(), 96000);
        return test::rms(std::span(left).subspan(48000));
    };
    const double silence = render(Medium::air, WIND_SILENT_DB, AMBIENCE_SILENT_DB);
    CHECK(silence < 1e-6);
    CHECK(render(Medium::water, -30.0, AMBIENCE_SILENT_DB) < 1e-6);
    CHECK(render(Medium::air, -30.0, AMBIENCE_SILENT_DB) > 0.005);
    CHECK(render(Medium::air, -30.0, -10.0F) < 0.1);   // the sea at -10 dBFS is off
}

TEST_CASE("Wind allocates nothing after prepare", "[wind]") {
    Wind wind;
    wind.prepare(test::SAMPLE_RATE, 1);
    std::vector<float> left(4800);
    std::vector<float> right(4800);
    const auto before = test::allocation_count.load();
    wind.set({-30.0, 1.0});
    wind.process(left.data(), right.data(), 4800);
    CHECK(test::allocation_count.load() == before);
}
