// Helium formants and altitude: resonances move by the factor, the pitch stays, transposing
// can leave them behind, altitude thins and darkens the sound without clicks.
#include "test_signals.hpp"

#include <whale_engine/formant_bank.hpp>
#include <whale_engine/medium.hpp>
#include <whale_engine/propagation.hpp>
#include <whale_engine/vocal_tract.hpp>
#include <whale_engine/voice_renderer.hpp>
#include <whale_engine/whale_voice.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>
#include <vector>

namespace {

using namespace whale_engine;

// A 200 Hz tone whose harmonics 1..12 fall like the source, with a resonance on harmonic 4.
Unit _unit() {
    Unit unit;
    unit.contour.base_hz = 200.0;
    unit.contour.duration_s = 1.0;
    unit.envelope.attack_s = 0.05;
    unit.envelope.release_s = 0.1;
    unit.spectrum.drift_depth = 0.0;
    unit.spectrum.harmonic_level_count = 12;
    for (int index = 0; index < 12; ++index) {
        unit.spectrum.harmonic_levels_db[static_cast<std::size_t>(index)] = -6.0 * std::log2(index + 1.0) + (index == 3 ? 20.0 : 0.0);
    }
    unit.formants.count = 2;
    unit.formants.start_hz = unit.formants.end_hz = {500.0, 1400.0, 0.0, 0.0};
    unit.formants.quality = 8.0;
    return unit;
}

// Peak of one formant band's response near `around_hz`.
double _formant_centre(const Unit& unit, std::size_t band, double around_hz) {
    FormantSettings settings = unit.formants;
    settings.gain = {};
    settings.gain[band] = 1.0;
    settings.amount = 1.0;
    FormantBank bank;
    bank.prepare(test::SAMPLE_RATE);
    bank.set_progress(settings, 0.5);
    std::vector<float> response(9600);
    response[0] = 1.0F;
    bank.process(response.data(), static_cast<int>(response.size()));
    return test::strongest_frequency(response, 0.7 * around_hz, 1.4 * around_hz, 0.002 * around_hz);
}

std::vector<float> _render(const Unit& unit, double octaves) {
    VoiceRenderer voice;
    voice.prepare(test::SAMPLE_RATE, 5);
    voice.start(unit, octaves);
    std::vector<float> output(48000);
    voice.render(output.data(), 48000);
    return output;
}

Profile _profile(Medium medium) {
    Profile profile;
    profile.id = "test";
    profile.species.pitch_range_hz = {20.0, 5000.0};
    ProfileUnit unit;
    unit.id = "tone";
    unit.unit = _unit();
    unit.unit.contour.duration_s = 0.4;
    profile.units.push_back(unit);
    profile.phrases = {{"p", {0, 0}, {0.1, 0.2}}};
    profile.themes = {{"A", 0, 1, 2}};
    profile.song.order = {0};
    profile.song.pause_s = {0.2, 0.3};
    profile.environment.medium = medium;
    return profile;
}

std::vector<float> _sing(const Profile& profile, const VoiceSettings& settings, int block) {
    WhaleVoice voice;
    voice.prepare(test::SAMPLE_RATE, 42);
    voice.set(settings);
    voice.set_profile(&profile);
    constexpr int SAMPLES = 48000 * 4;
    std::vector<float> left(SAMPLES);
    std::vector<float> right(left.size());
    std::vector<float> send(left.size());
    const long long before = test::allocation_count.load();
    for (int done = 0; done < SAMPLES; done += block) {
        voice.render(left.data() + done, right.data() + done, send.data() + done, std::min(block, SAMPLES - done));
    }
    CHECK(test::allocation_count.load() == before);
    return left;
}

}  // namespace

TEST_CASE("formant factor: 1 in air, 3 in helium, altitude lifts a part filling", "[vocal_tract]") {
    CHECK(formant_factor(0.0, 0.0) == 1.0);
    CHECK(formant_factor(0.5, 0.0) == 2.0);
    CHECK(formant_factor(1.0, 0.0) == 3.0);
    CHECK(formant_factor(0.0, MAX_ALTITUDE_M) == 1.0);
    CHECK(formant_factor(1.0, MAX_ALTITUDE_M) == 3.0);
    CHECK(formant_factor(0.5, 5000.0) > 2.1);
    CHECK(formant_factor(0.5, 10000.0) > formant_factor(0.5, 5000.0));
    CHECK(formant_factor(1.5, 0.0) == 4.0);   // N15b overfill
    CHECK(formant_factor(2.0, 1e6) == 5.0);
    CHECK(formant_factor(9.0, 0.0) == 5.0);
}

TEST_CASE("formant centres move by the factor", "[vocal_tract]") {
    for (const double factor : {0.5, 1.5, 2.0, 3.0}) {
        Unit unit = _unit();
        shift_formants(unit, factor);
        for (const std::size_t band : {std::size_t{0}, std::size_t{1}}) {
            const double expected = _unit().formants.start_hz[band] * factor;
            const double centre = _formant_centre(unit, band, expected);
            INFO("factor " << factor << ": " << centre << " Hz, expected " << expected);
            CHECK(std::abs(centre - expected) < 0.02 * expected);
        }
    }
}

TEST_CASE("a resonance in the harmonic levels moves, the source stays", "[vocal_tract]") {
    Unit unit = _unit();
    shift_formants(unit, 2.0);
    REQUIRE(unit.spectrum.harmonic_level_count == 24);
    CHECK(unit.contour.base_hz == 200.0);
    const auto& levels = unit.spectrum.harmonic_levels_db;
    CHECK(std::abs(levels[7] - (-18.0 + 20.0)) < 1e-9);   // harmonic 8 now carries the bump
    CHECK(std::abs(levels[3] - -12.0) < 1e-9);            // harmonic 4 is back on the source's slope
    CHECK(levels[0] == 0.0);
    // A tilt-only spectrum becomes an explicit list on the same rule.
    Unit tilted = _unit();
    tilted.spectrum.harmonic_level_count = 0;
    tilted.spectrum.partial_count = 8;
    tilted.spectrum.tilt_db_per_octave = -12.0;
    shift_formants(tilted, 2.0);
    CHECK(tilted.spectrum.harmonic_level_count == 16);
    CHECK(std::abs(tilted.spectrum.harmonic_levels_db[1] - -6.0) < 1e-9);
    CHECK(std::abs(tilted.spectrum.harmonic_levels_db[7] - (-18.0 - 12.0)) < 1e-9);
}

TEST_CASE("helium keeps the pitch", "[vocal_tract]") {
    const auto plain = _render(_unit(), 0.0);
    Unit filled = _unit();
    shift_formants(filled, 3.0);
    const auto helium = _render(filled, 0.0);
    const auto middle = [](const std::vector<float>& signal) { return std::span(signal).subspan(12000, 24000); };
    for (const auto& signal : {plain, helium}) {
        CHECK(std::abs(test::strongest_frequency(middle(signal), 150.0, 250.0, 0.25) - 200.0) < 1.0);
    }
    // More energy up high relative to the fundamental.
    const auto brightness = [&](const std::vector<float>& signal) {
        double high = 0.0;
        for (int harmonic = 8; harmonic <= 20; ++harmonic) high += test::goertzel_power(middle(signal), 200.0 * harmonic);
        return high / test::goertzel_power(middle(signal), 200.0);
    };
    CHECK(brightness(helium) > 4.0 * brightness(plain));
}

TEST_CASE("transposing leaves the formants behind when the profile asks", "[vocal_tract][whale_voice]") {
    Profile profile = _profile(Medium::water);
    VoiceSettings settings;
    settings.transpose_octaves = 2.0;
    const auto following = _sing(profile, settings, 512);
    profile.species.is_formant_following = false;
    const auto staying = _sing(profile, settings, 512);
    // The resonance on harmonic 4 of 200 Hz sits at 800 Hz, the transposed fundamental; followed
    // along it lies at 3200 Hz.
    const auto ratio = [](const std::vector<float>& signal) {
        const auto part = std::span(signal).subspan(4800, 9600);
        double near = 0.0;
        double far = 0.0;
        for (double hz = 700.0; hz <= 900.0; hz += 5.0) near = std::max(near, test::goertzel_power(part, hz));
        for (double hz = 2800.0; hz <= 3600.0; hz += 5.0) far = std::max(far, test::goertzel_power(part, hz));
        return far / near;
    };
    CHECK(ratio(following) > 20.0 * ratio(staying));
}

TEST_CASE("fill and altitude in a voice: defaults, profile values, block sizes", "[vocal_tract][whale_voice]") {
    Profile air = _profile(Medium::air);
    const auto plain = _sing(air, {}, 512);
    VoiceSettings zero;
    zero.fill = 0.0;
    zero.altitude_m = 0.0;
    CHECK(_sing(air, zero, 512) == plain);
    VoiceSettings high;
    high.fill = 0.7;
    high.altitude_m = 8000.0;
    const auto floating = _sing(air, high, 512);
    CHECK(floating != plain);
    for (const int block : {1, 32, 1013}) CHECK(_sing(air, high, block) == floating);
    air.environment.fill = 0.7;
    air.environment.altitude_m = 8000.0;
    CHECK(_sing(air, {}, 512) == floating);
    // Water ignores the altitude.
    const Profile water = _profile(Medium::water);
    VoiceSettings only_altitude;
    only_altitude.altitude_m = 8000.0;
    CHECK(_sing(water, only_altitude, 512) == _sing(water, {}, 512));
}

TEST_CASE("altitude lowers level and treble, a change glides", "[vocal_tract][medium]") {
    const auto level_db = [](double frequency_hz, double altitude_m) {
        Propagation air;
        air.prepare(test::SAMPLE_RATE, Medium::air, 0.8);
        air.set_altitude(altitude_m);
        air.enter();
        std::vector<float> output;
        for (int index = 0; index < 48000 * 3; ++index) {
            const auto input = static_cast<float>(0.5 * std::sin(2.0 * std::numbers::pi * frequency_hz * index / test::SAMPLE_RATE));
            output.push_back(air.process(input).direct);
        }
        return 20.0 * std::log10(test::rms(std::span(output).subspan(96000)));
    };
    const double path_m = distance_parameters(0.8, Medium::air).path_m;
    for (const double altitude_m : {3000.0, 8000.0}) {
        const AirConditions air = air_at_altitude(altitude_m);
        for (const double frequency_hz : {125.0, 2000.0}) {
            const double absorbed = path_m * (air_absorption_db_per_m(frequency_hz, air) -
                                              air_absorption_db_per_m(frequency_hz, AirConditions{}));
            const double change = level_db(frequency_hz, altitude_m) - level_db(frequency_hz, 0.0);
            INFO(altitude_m << " m, " << frequency_hz << " Hz: " << change);
            CHECK(std::abs(change - (thin_air_level_db(air) - absorbed)) < 1.0);
        }
    }
    Propagation air;
    air.prepare(test::SAMPLE_RATE, Medium::air, 0.0);
    float previous = 0.0F;
    double largest = 0.0;
    for (int index = 0; index < 48000 * 2; ++index) {
        if (index == 48000) air.set_altitude(11000.0);
        const float sample = air.process(0.5F).direct;
        if (index > 24000) largest = std::max(largest, static_cast<double>(std::abs(sample - previous)));
        previous = sample;
    }
    CHECK(largest < 0.001);
    CHECK(std::abs(previous - 0.5 * std::pow(10.0, thin_air_level_db(air_at_altitude(11000.0)) / 20.0)) < 0.01);
}
