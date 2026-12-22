// Medium air: absorption against the ISO 9613 table, standard atmosphere, echo pattern,
// Doppler shift, jumps without clicks, and whole voices that change medium.
#include "test_signals.hpp"

#include <whale_engine/distance_model.hpp>
#include <whale_engine/doppler.hpp>
#include <whale_engine/medium.hpp>
#include <whale_engine/multipath_echo.hpp>
#include <whale_engine/propagation.hpp>
#include <whale_engine/whale_voice.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <span>
#include <vector>

namespace {

using namespace whale_engine;

constexpr std::array<double, 8> OCTAVES_HZ = {62.5, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0};

// ISO 9613-2:1996, table 2: atmospheric attenuation in dB/km per octave band.
struct TableRow {
    AirConditions air;
    std::array<double, 8> db_per_km;
};
const std::array<TableRow, 4> ISO_TABLE = {{
    {{10.0, 70.0, 101.325}, {0.1, 0.4, 1.0, 1.9, 3.7, 9.7, 32.8, 117.0}},
    {{20.0, 70.0, 101.325}, {0.1, 0.3, 1.1, 2.8, 5.0, 9.0, 22.9, 76.6}},
    {{15.0, 50.0, 101.325}, {0.1, 0.5, 1.2, 2.2, 4.2, 10.8, 36.2, 129.0}},
    {{15.0, 80.0, 101.325}, {0.1, 0.3, 1.1, 2.4, 4.1, 8.3, 23.7, 82.8}},
}};

double _sine(double frequency_hz, int index) {
    return 0.5 * std::sin(2.0 * std::numbers::pi * frequency_hz * index / test::SAMPLE_RATE);
}

// Gain of a sine through the air distance model without its level part, in dB (second half of 0.4 s).
double _air_gain_db(double frequency_hz, double distance, const AirConditions& air) {
    DistanceModel model;
    model.set_medium(Medium::air);
    model.prepare(test::SAMPLE_RATE);
    model.set_air(air);
    model.reset(distance);
    std::vector<float> input(19200);
    std::vector<float> output(input.size());
    for (std::size_t index = 0; index < input.size(); ++index) {
        input[index] = static_cast<float>(_sine(frequency_hz, static_cast<int>(index)));
        output[index] = model.process(input[index]);
    }
    const double power = test::goertzel_power(std::span(output).subspan(9600), frequency_hz) /
                         test::goertzel_power(std::span(input).subspan(9600), frequency_hz);
    return 10.0 * std::log10(power) - 20.0 * std::log10(distance_parameters(distance, Medium::air).gain) -
           thin_air_level_db(air);
}

// 6 s of a steady tone moved at `speed` m/s from `start_m`; returns the second half.
std::vector<float> _moved_tone(double frequency_hz, double start_m, double speed, double sound_speed) {
    Doppler doppler;
    doppler.set_sound_speed(sound_speed);
    doppler.set_path(start_m);
    doppler.set_on(true);
    doppler.prepare(test::SAMPLE_RATE, 2000.0, 295.0);
    std::vector<float> output;
    for (int index = 0; index < 48000 * 6; ++index) {
        if (index % 512 == 0) doppler.set_path(start_m + speed * index / test::SAMPLE_RATE);   // host blocks
        const float sample = doppler.process(static_cast<float>(_sine(frequency_hz, index)));
        if (index >= 48000 * 3) output.push_back(sample);
    }
    return output;
}

double _largest_step(std::span<const float> signal) {
    double largest = 0.0;
    for (std::size_t index = 1; index < signal.size(); ++index) {
        largest = std::max(largest, static_cast<double>(std::abs(signal[index] - signal[index - 1])));
    }
    return largest;
}

Profile _profile(Medium medium) {
    Profile profile;
    profile.id = "test";
    profile.species.pitch_range_hz = {20.0, 5000.0};
    ProfileUnit unit;
    unit.id = "tone";
    unit.unit.contour.base_hz = 300.0;
    unit.unit.contour.duration_s = 0.4;
    unit.unit.envelope.attack_s = 0.05;
    unit.unit.envelope.release_s = 0.1;
    profile.units.push_back(unit);
    profile.phrases = {{"p", {0, 0}, {0.1, 0.2}}};
    profile.themes = {{"A", 0, 1, 2}};
    profile.song.order = {0};
    profile.song.pause_s = {0.2, 0.3};
    profile.environment.medium = medium;
    return profile;
}

}  // namespace

TEST_CASE("absorption formula meets the ISO 9613 table", "[medium]") {
    for (const TableRow& row : ISO_TABLE) {
        for (std::size_t band = 0; band < OCTAVES_HZ.size(); ++band) {
            // The table uses exact mid-band frequencies (powers of ten) and one decimal.
            const double exact_hz = 1000.0 * std::pow(10.0, 0.3 * (static_cast<double>(band) - 4.0));
            const double computed = 1000.0 * air_absorption_db_per_m(exact_hz, row.air);
            INFO(row.air.temperature_c << " degC, " << row.air.humidity_percent << " %, " << exact_hz << " Hz: " << computed);
            CHECK(std::abs(computed - row.db_per_km[band]) < 0.06 + 0.01 * row.db_per_km[band]);
        }
    }
}

TEST_CASE("air distance filter follows the norm within 1 dB", "[medium]") {
    for (const TableRow& row : ISO_TABLE) {
        for (const double distance : {0.0, 0.4, 0.7, 0.85, 1.0}) {
            const double path_m = distance_parameters(distance, Medium::air).path_m;
            for (std::size_t band = 0; band < OCTAVES_HZ.size(); ++band) {
                const double loss_db = row.db_per_km[band] * path_m / 1000.0;
                if (loss_db > 50.0) continue;   // inaudible beside the rest
                const double measured = -_air_gain_db(OCTAVES_HZ[band], distance, row.air);
                INFO(path_m << " m, " << OCTAVES_HZ[band] << " Hz: " << measured << " dB, table " << loss_db);
                // Table rounding (0.05 dB/km) and the exact mid-band frequency add to the 1 dB.
                CHECK(std::abs(measured - loss_db) < 1.0 + 0.01 * loss_db);
            }
        }
    }
}

TEST_CASE("standard atmosphere: thinner, colder, quieter, slower", "[medium]") {
    const AirConditions high = air_at_altitude(5000.0);
    CHECK(std::abs(high.temperature_c + 17.5) < 0.01);    // ISO 2533 table
    CHECK(std::abs(high.pressure_kpa - 54.02) < 0.05);
    CHECK(std::abs(air_sound_speed(high) - 320.5) < 0.5);
    CHECK(std::abs(air_sound_speed(AirConditions{}) - 340.3) < 0.2);
    CHECK(thin_air_level_db(AirConditions{}) == 0.0);
    CHECK(std::abs(thin_air_level_db(high) + 4.99) < 0.05);   // pressure -5.46 dB, temperature +0.47 dB
    CHECK(thin_air_level_db(air_at_altitude(10000.0)) < thin_air_level_db(high));
}

TEST_CASE("air pattern: two late positive echoes at any distance", "[medium]") {
    for (const double distance : {0.0, 0.5, 1.0}) {
        const MultipathSettings settings = multipath_for_distance(distance, Medium::air);
        REQUIRE(settings.echo_count == 2);
        CHECK(settings.echoes[0].delay_s > 0.5);
        CHECK(settings.echoes[1].delay_s > 2.0 * settings.echoes[0].delay_s);
        CHECK(settings.echoes[0].gain > settings.echoes[1].gain);
        CHECK(settings.echoes[1].gain > 0.0);
        CHECK(distance_parameters(distance, Medium::air).reverb_send < 0.5 * distance_parameters(distance).reverb_send);
    }
}

TEST_CASE("echoes of a whole air path arrive at their delays", "[medium]") {
    Propagation air;
    air.prepare(test::SAMPLE_RATE, Medium::air, 0.0);
    air.set_air_space(1.0, 1.0);
    air.enter();
    std::vector<float> response(48000 * 2);
    for (std::size_t index = 0; index < response.size(); ++index) response[index] = air.process(index == 0 ? 1.0F : 0.0F).direct;
    const auto peak_in = [&](double from_s, double to_s) {
        const auto first = response.begin() + static_cast<std::ptrdiff_t>(from_s * test::SAMPLE_RATE);
        const auto last = response.begin() + static_cast<std::ptrdiff_t>(to_s * test::SAMPLE_RATE);
        return static_cast<double>(std::max_element(first, last) - response.begin()) / test::SAMPLE_RATE;
    };
    const double direct = peak_in(0.0, 0.5);
    const MultipathSettings settings = multipath_for_distance(0.0, Medium::air);
    CHECK(std::abs(peak_in(0.5, 1.2) - direct - settings.echoes[0].delay_s) < 1e-4);
    CHECK(std::abs(peak_in(1.2, 2.0) - direct - settings.echoes[1].delay_s) < 1e-4);
    CHECK(air.is_ringing());
}

TEST_CASE("air space: no echo unless asked for, reverb send scales", "[medium]") {
    const auto render = [](double echo, double reverb) {
        Propagation air;
        air.prepare(test::SAMPLE_RATE, Medium::air, 0.0);
        air.set_air_space(echo, reverb);
        air.enter();
        std::array<double, 2> energy{};   // sound after 0.5 s, reverb send
        for (int index = 0; index < 48000 * 2; ++index) {
            const PropagatedSample sample = air.process(index == 0 ? 1.0F : 0.0F);
            if (index > 24000) energy[0] += std::abs(sample.direct);
            energy[1] += std::abs(sample.send);
        }
        return energy;
    };
    const auto plain = render(0.0, 1.0);
    const auto wide = render(0.5, 2.0);
    CHECK(plain[0] == 0.0);
    CHECK(wide[0] > 0.05);
    CHECK(std::abs(wide[1] / plain[1] - 2.0) < 1e-3);
}

TEST_CASE("doppler shift equals speed over sound speed", "[medium]") {
    constexpr double TONE_HZ = 1000.0;
    for (const double sound_speed : {343.2, WATER_SOUND_SPEED}) {
        for (const double speed : {-30.0, -10.0, 10.0, 30.0}) {
            const auto output = _moved_tone(TONE_HZ, speed < 0.0 ? 400.0 : 50.0, speed, sound_speed);
            const double expected = -speed / sound_speed * TONE_HZ;
            const double measured = test::strongest_frequency(output, TONE_HZ - 120.0, TONE_HZ + 120.0, 0.05) - TONE_HZ;
            INFO(speed << " m/s: " << measured << " Hz, expected " << expected);
            CHECK(std::abs(measured - expected) < 0.02 * std::abs(expected) + 0.05);
        }
    }
}

TEST_CASE("doppler: off is the identity, jumps and switching do not click", "[medium]") {
    Doppler doppler;
    doppler.prepare(test::SAMPLE_RATE, 2000.0, 295.0);
    doppler.set_path(100.0);
    std::vector<float> output;
    bool is_identical = true;
    for (int index = 0; index < 48000 * 6; ++index) {
        if (index == 48000) doppler.set_on(true);
        if (index == 48000 * 3) doppler.set_path(1500.0);
        if (index == 48000 * 5) doppler.set_on(false);
        const auto input = static_cast<float>(_sine(200.0, index));
        output.push_back(doppler.process(input));
        if (index < 48000) is_identical = is_identical && output.back() == input;
    }
    CHECK(is_identical);
    // Until the sound from before the jump has run out the line is full, so only the fades matter:
    // a 50 ms fade adds at most 1 / 2400 per sample to the sine's own step of 0.0131.
    CHECK(_largest_step(output) < 0.0131 + 1.0 / 2400.0 + 0.0002);
}

TEST_CASE("air voice: block sizes, medium change without allocation or click", "[medium][whale_voice]") {
    const Profile water = _profile(Medium::water);
    Profile air = _profile(Medium::air);
    air.environment.air_echo = 1.0;
    std::vector<std::vector<float>> outputs;
    long long allocations = 0;
    for (const int block : {1, 32, 512, 1013}) {
        WhaleVoice voice;
        voice.prepare(test::SAMPLE_RATE, 42);
        constexpr int SAMPLES = 48000 * 12;
        std::vector<float> left(SAMPLES);
        std::vector<float> right(left.size());
        std::vector<float> send(left.size());
        const long long before = test::allocation_count.load();
        for (int third = 0; third < 3; ++third) {
            voice.set_profile(third == 1 ? &water : &air);
            const int end = SAMPLES / 3 * (third + 1);
            for (int done = SAMPLES / 3 * third; done < end; done += block) {
                voice.render(left.data() + done, right.data() + done, send.data() + done, std::min(block, end - done));
            }
        }
        allocations += test::allocation_count.load() - before;
        outputs.push_back(left);
    }
    CHECK(allocations == 0);
    CHECK(outputs[0] == outputs[1]);
    CHECK(outputs[0] == outputs[2]);
    CHECK(outputs[0] == outputs[3]);
    CHECK(test::rms(outputs[0]) > 0.001);
    CHECK(test::is_finite(outputs[0]));
    // Against the same song that stays in one medium.
    double reference = 0.0;
    for (const Profile* profile : std::array<const Profile*, 2>{&water, &air}) {
        WhaleVoice voice;
        voice.prepare(test::SAMPLE_RATE, 42);
        voice.set_profile(profile);
        std::vector<float> left(48000 * 12);
        std::vector<float> right(left.size());
        std::vector<float> send(left.size());
        voice.render(left.data(), right.data(), send.data(), static_cast<int>(left.size()));
        reference = std::max(reference, _largest_step(left));
    }
    CHECK(_largest_step(outputs[0]) < 1.5 * reference);   // the two tails may overlap
}
