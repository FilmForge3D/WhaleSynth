// Regression guards on frozen copies of the shipped profiles as they were before T3
// (tests/data/pre_t3_*.json; the shipped profiles themselves change on purpose):
//  - T4: with every texture-variation field at 0 they render bit-identically to the engine
//    before the texture fields existed (T5 changed those fields and the call-length ranges,
//    so the test zeroes them on a copy and restores the pre-T5 call-length range);
//  - T3: as they are (no excitation group, so amount 0) they render bit-identically to the
//    engine before the excitation sources existed.
#include <whale_profiles/profile_loader.hpp>

#include "song_hash.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace {

struct Baseline {
    const char* id;
    std::uint64_t hash;
};

// Recorded by running this very test body against the pre-T4 engine (commit 6643e26, MSVC
// release, shipped profiles of that commit): seed 1, 20 s, 48 kHz, block 512, default song
// settings and the profile's own distance, interleaved left/right. The whalerender song hashes
// of the same code (seed 1, 2 min: humpback c12b89c9f52e8a04, blue 451508e780712cc7) were
// unchanged by the T4 change, too.
constexpr Baseline BASELINES[] = {
    {"humpback", 0x14de2ba9c1d051b1ULL},
    {"blue", 0xbd63984f821c712aULL},
};

// durationPercent the shipped profiles had when the baselines were recorded (moans 13, all
// others 15); T5 widened it to match the reference spread.
double _pre_t5_duration_percent(const std::string& unit_id) {
    return unit_id.starts_with("moan_") ? 13.0 : 15.0;
}

std::uint64_t _song_hash(const whale_engine::Profile& profile) {
    whale_engine::SongEngineSettings settings;
    settings.voice.distance = profile.environment.distance;
    settings.ambience.level_db = whale_engine::AMBIENCE_SILENT_DB;   // the baselines predate the ambience
    return test::song_hash(profile, settings);
}

// The shipped profiles as of commit 07f4e38 (before T3), as the engine hashed them with this
// test body at that commit (MSVC release): the profile exactly as shipped then.
constexpr Baseline PRE_T3_BASELINES[] = {
    {"humpback", 0x102e608e03a67a4eULL},
    {"blue", 0x863a675968849ee0ULL},
};

whale_engine::Profile _load_pre_t3(const char* id) {
    const std::string name = std::string("pre_t3_") + id + ".json";
    std::ifstream file(std::filesystem::path(WHALE_PROFILE_TEST_DATA) / name);
    std::stringstream text;
    text << file.rdbuf();
    auto loaded = whale_profiles::load_profile(text.str(), name);
    REQUIRE(loaded.profile.has_value());
    return std::move(*loaded.profile);
}

}  // namespace

TEST_CASE("profiles without an excitation group render as before T3", "[excitation][regression]") {
    for (const Baseline& baseline : PRE_T3_BASELINES) {
        const whale_engine::Profile profile = _load_pre_t3(baseline.id);
        INFO(baseline.id << " hash " << std::hex << _song_hash(profile));
        CHECK(_song_hash(profile) == baseline.hash);
    }
}

TEST_CASE("pre-T3 profiles without texture variation render as before T4", "[texture][regression]") {
    for (const Baseline& baseline : BASELINES) {
        whale_engine::Profile profile = _load_pre_t3(baseline.id);
        for (whale_engine::ProfileUnit& unit : profile.units) {
            whale_engine::UnitVariation& variation = unit.variation;
            variation.duration_percent = _pre_t5_duration_percent(unit.id);
            variation.harmonic_tilt_db = variation.noise_percent = variation.vibrato_percent = 0.0;
            variation.glide_percent = variation.turning_point = variation.pulse_rate_percent = 0.0;
            variation.pulse_depth = variation.attack_percent = variation.release_percent = 0.0;
        }
        INFO(baseline.id);
        CHECK(_song_hash(profile) == baseline.hash);
    }
}
