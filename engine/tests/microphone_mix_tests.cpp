// Microphone mix: voices reach the bus of their medium, a switched-off microphone is exactly
// silent after its fade, trims move the ambience alone, block sizes do not matter, no allocation.
#include "scene_test_profiles.hpp"
#include "test_signals.hpp"

#include <whale_engine/microphone_mix.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <numbers>
#include <span>

namespace {

using namespace whale_engine;

constexpr int MAX_BLOCK = 1024;

// Feeds a sine into each bus (300 Hz water, 1100 Hz air) in blocks of any size.
struct Player {
    MicrophoneMix mix{};
    double level = 0.1;
    std::int64_t position = 0;

    explicit Player(const AmbienceSettings& ambience = {.level_db = AMBIENCE_SILENT_DB}, const WindSettings& wind = {}, const WaveSettings& waves = {}) {
        mix.set_atmosphere(ambience, wind, waves);
        mix.prepare(test::SAMPLE_RATE, 5, MAX_BLOCK);
        mix.set_reverb(Medium::water, 2.0);
        mix.set_reverb(Medium::air, 1.0);
    }
    void render(float* left, float* right, int samples) {
        mix.begin(samples);
        for (int index = 0; index < samples; ++index, ++position) {
            for (const Medium medium : {Medium::water, Medium::air}) {
                const double hz = medium == Medium::water ? 300.0 : 1100.0;
                const auto value = static_cast<float>(level * std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(position) / test::SAMPLE_RATE));
                const VoiceBus bus = mix.bus(medium);
                bus.left[index] += value;
                bus.right[index] += value;
                bus.send[index] += 0.2F * value;
            }
        }
        mix.finish(left, right, samples);
    }
};

MicrophoneMixSettings _switched(bool is_water_on, bool is_air_on) {
    MicrophoneMixSettings settings;
    settings.microphones[0].is_on = is_water_on;
    settings.microphones[1].is_on = is_air_on;
    settings.fade_s = 0.5;
    return settings;
}

}  // namespace

TEST_CASE("each microphone hears its own medium", "[microphone_mix]") {
    for (const bool is_water : {true, false}) {
        Player player;
        player.mix.set(_switched(is_water, !is_water));
        const auto output = test::render_stereo(player, 3.0, 512);
        const auto late = std::span(output.left).subspan(48000, 48000);
        const double water = test::goertzel_power(late, 300.0);
        const double air = test::goertzel_power(late, 1100.0);
        CHECK((is_water ? water : air) > 1e6 * (is_water ? air : water));
    }
}

TEST_CASE("a switched-off microphone fades to exact silence without a click", "[microphone_mix]") {
    Player player({.level_db = -40.0F}, {.level_db = -40.0});
    const auto before = test::render_stereo(player, 1.0, 512);
    player.mix.set(_switched(false, false));
    const auto after = test::render_stereo(player, 2.0, 512);
    CHECK(test::largest_step(after.left) <= 1.05 * test::largest_step(before.left));
    CHECK(test::rms(std::span(after.left).first(4800)) > 0.02);   // fades, does not cut
    for (std::size_t index = 24001; index < after.left.size(); ++index) {
        if (after.left[index] != 0.0F || after.right[index] != 0.0F) FAIL("sound " << index << " samples after switching off");
    }
    player.mix.set(_switched(true, true));
    const auto back = test::render_stereo(player, 1.5, 512);
    CHECK(test::rms(std::span(back.left).last(24000)) == Catch::Approx(test::rms(std::span(before.left).last(24000))).epsilon(0.05));
}

TEST_CASE("surf and spray need both microphones, the rush only the air and the rumble only the water", "[microphone_mix]") {
    // Mean power above 4 kHz (spray) and in the lowest octave (rumble) of the waves alone.
    const auto listen = [](bool is_water_on, bool is_air_on) {
        Player player({.level_db = AMBIENCE_SILENT_DB}, {}, {.level_db = -30.0, .storm = 1.0});
        player.level = 0.0;
        player.mix.set(_switched(is_water_on, is_air_on));
        const auto output = test::render_stereo(player, 21.0, 512);
        std::array<double, 2> power{};   // spray, rumble
        const auto late = std::span(output.left).subspan(48000);
        for (std::size_t start = 0; start + 4800 <= late.size(); start += 4800) {
            for (const double hz : {4000.0, 5000.0, 6000.0}) power[0] += test::goertzel_power(late.subspan(start, 4800), hz);
            for (const double hz : {50.0, 70.0, 90.0}) power[1] += test::goertzel_power(late.subspan(start, 4800), hz);
        }
        return power;
    };
    const auto both = listen(true, true), water = listen(true, false), air = listen(false, true);
    CHECK(both[0] > 20.0 * air[0]);
    CHECK(both[0] > 100.0 * water[0]);
    CHECK(air[0] > 0.0);
    CHECK(water[1] > 10.0 * air[1]);
}

TEST_CASE("the ambience trim moves the ambience and not the voices", "[microphone_mix]") {
    const auto measure = [](double trim_db, double voice_level) {
        Player player({.level_db = -30.0F, .events_rate_scale = 0.0F});
        player.level = voice_level;
        MicrophoneMixSettings settings = _switched(true, true);
        settings.microphones[0].ambience_db = trim_db;
        player.mix.set(settings);
        const auto output = test::render_stereo(player, 6.0, 512);
        return test::rms(std::span(output.left).last(48000 * 5));
    };
    const double full = measure(0.0, 0.0);
    CHECK(measure(-12.0, 0.0) / full == Catch::Approx(std::pow(10.0, -12.0 / 20.0)).epsilon(0.01));
    CHECK(measure(AMBIENCE_TRIM_OFF_DB, 0.0) == 0.0);
    Player silent_sea;   // voices only
    const auto voices = test::render_stereo(silent_sea, 6.0, 512);
    CHECK(measure(AMBIENCE_TRIM_OFF_DB, 0.1) == Catch::Approx(test::rms(std::span(voices.left).last(48000 * 5))).epsilon(0.001));
}

TEST_CASE("the microphone mix is identical for block sizes 1, 64, 512 and 1013 and does not allocate", "[microphone_mix]") {
    std::vector<test::Stereo> outputs;
    for (const int block : {1, 64, 512, 1013}) {
        Player player({.level_db = -40.0F}, {.level_db = -40.0}, {.level_db = -40.0, .storm = 1.0});
        test::Stereo output{std::vector<float>(96000), std::vector<float>(96000)};
        const long long before = test::allocation_count.load();
        for (int done = 0; done < 96000;) {
            // The switch falls on sample 48000 for every block size.
            if (done == 48000) player.mix.set(_switched(false, true));
            const int count = std::min({block, 96000 - done, done < 48000 ? 48000 - done : block});
            player.render(output.left.data() + done, output.right.data() + done, count);
            done += count;
        }
        CHECK(test::allocation_count.load() == before);
        outputs.push_back(output);
    }
    for (std::size_t index = 1; index < outputs.size(); ++index) CHECK(outputs[index] == outputs[0]);
}
