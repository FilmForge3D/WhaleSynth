// CPU benchmark: one voice plus environment and output safety at 48 kHz must
// render at least 20 times faster than real time (< 5 % of one core, phase plan target).
// Lives here because it needs the shipped humpback profile. Optimised builds only check
// the target; Debug builds report the factor without failing.
#include <whale_profiles/profile_loader.hpp>

#include <whale_engine/song_engine.hpp>

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <vector>

namespace {

constexpr double SAMPLE_RATE = 48000.0;
constexpr int BLOCK = 512;
constexpr double AUDIO_SECONDS = 60.0;
constexpr double REQUIRED_REAL_TIME_FACTOR = 20.0;

}  // namespace

TEST_CASE("voice plus environment renders at least 20x real time", "[benchmark]") {
    for (const char* id : {"humpback", "blue", "sfx_vast", "dolphin", "sperm", "orca", "beluga", "pilot", "narwhal", "beaked",
                          "bowhead", "minke", "fin", "right", "gray", "brydes", "seal_water", "seal_air",
                          "helium", "crystal", "metal", "star", "sfx_abyss", "sfx_drift", "sfx_nightmare"}) {
        const auto loaded = whale_profiles::load_embedded_profile(id);
        REQUIRE(loaded.profile.has_value());
        whale_engine::SongEngine engine;
        engine.prepare(SAMPLE_RATE, 1, BLOCK);
        whale_engine::SongEngineSettings settings;
        settings.voice.distance = loaded.profile->environment.distance;
        settings.voice.grammar.activity = 1.0;   // densest song = worst case
        engine.set(settings);
        engine.set_profile(&*loaded.profile);
        std::vector<float> left(BLOCK);
        std::vector<float> right(BLOCK);
        const int blocks = static_cast<int>(AUDIO_SECONDS * SAMPLE_RATE / BLOCK);
        const auto started = std::chrono::steady_clock::now();
        for (int block = 0; block < blocks; ++block) engine.render(left.data(), right.data(), BLOCK);
        const double wall_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        const double factor = AUDIO_SECONDS / wall_s;
        WARN(id << ": real-time factor " << factor);
#ifdef NDEBUG
        CHECK(factor >= REQUIRED_REAL_TIME_FACTOR);
#endif
    }
}
