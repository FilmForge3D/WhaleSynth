// Bit-identity guard of the new-species block: every profile shipped before
// the block, as a whole song and unit by unit, must keep rendering exactly as it did when the
// block started. A new engine building block that is inactive, or a new schema field left at its
// default, must not move a single sample. A deliberate change to one of these profiles updates
// the hash here in the same commit, with the reason.
#include <whale_profiles/profile_loader.hpp>

#include <whale_engine/voice_renderer.hpp>

#include "song_hash.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace {

struct SongBaseline {
    const char* id;
    std::uint64_t hash;
};

// Recorded at the start of the block (commit 3c0fccd), MSVC release (= debug) and GCC release:
// the excitation sources use libm functions whose last bits differ between the two runtimes, so
// each compiler has its own baseline. test::song_hash with default SongEngineSettings (ambience
// on) and the profile's distance.
// N12c (deliberate): humpback and blue rebuilt from the clips, so their song and unit hashes were
// re-recorded (old values: commit 029081b). sfx_vast is untouched.
// N21h (deliberate): blue got environment.levelDb 4.1, its song hash was re-recorded (old: commit c0bafdc).
// N24b (deliberate): blue_sfx renamed sfx_vast ("Weite") and lifted by environment.levelDb; song hash re-recorded (old: commit 2f1733c).
constexpr SongBaseline SONG_BASELINES[] = {
#if defined(_MSC_VER)
    {"humpback", 0xb2dac0243b968e35ULL},
    {"blue", 0x533e2eb9fbd6e29cULL},
    {"sfx_vast", 0xe8a57a7627404db6ULL},
#else
    {"humpback", 0x23f24ca54d3fc9e5ULL},
    {"blue", 0x3638f824a6d336bdULL},
    {"sfx_vast", 0x63c5ae72b0691286ULL},
#endif
};

// Hash over every non-bubble unit of the profile, each rendered alone to its end (48 kHz,
// block 512, seed 7) at the profile's audible octaves, in profile order.
std::uint64_t _units_hash(const whale_engine::Profile& profile) {
    std::uint64_t hash = test::FNV_OFFSET;
    std::vector<float> block(512);
    for (std::size_t index = 0; index < profile.units.size(); ++index) {
        const whale_engine::Unit unit = profile.unit(index);
        if (unit.bubbles.is_active) continue;   // bubble units sound only inside the voice (G7); the song covers them
        whale_engine::VoiceRenderer voice;
        voice.prepare(test::SONG_SAMPLE_RATE, 7);
        voice.start(unit, profile.species.audible_octaves);
        for (int guard = 0; voice.is_active() && guard < 48000 * 90 / 512; ++guard) {
            voice.render(block.data(), 512);
            for (const float sample : block) hash = test::add_to_hash(hash, sample);
        }
    }
    return hash;
}

// N5d (deliberate): humpback and blue gained the catalogue call types, so their unit hashes were
// re-recorded; the old values were humpback 0x1b6ec96eaa4c6df3 (both compilers), blue
// 0xf708d844c91858ff (MSVC) / 0xa19de031475d7bc9 (GCC). Song hashes are unchanged: the new themes
// come after the first 20 s. sfx_vast is untouched.
// N5e (deliberate): the blue N5d units moved to coherent real-time values after the clip tempo
// check; blue's N5d values were 0xe156a224e219ebd9 (MSVC) / 0x16f2e5455e1ca156 (GCC).
constexpr SongBaseline UNIT_BASELINES[] = {
#if defined(_MSC_VER)
    {"humpback", 0x70fa61ea02bf27a0ULL},
    {"blue", 0x66d7c6ac59ff1e72ULL},
    {"sfx_vast", 0xb9f640ee0a63eb7aULL},
#else
    {"humpback", 0xa94c9855f7867a9fULL},
    {"blue", 0x932d6ae2670024a6ULL},
    {"sfx_vast", 0x85f5c4fbc419f077ULL},
#endif
};

whale_engine::Profile _load(const char* id) {
    auto loaded = whale_profiles::load_embedded_profile(id);
    INFO(loaded.error);
    REQUIRE(loaded.profile.has_value());
    return std::move(*loaded.profile);
}

}  // namespace

TEST_CASE("shipped profiles sing bit-identically to the start of the species block", "[species][regression]") {
    for (const SongBaseline& baseline : SONG_BASELINES) {
        const whale_engine::Profile profile = _load(baseline.id);
        whale_engine::SongEngineSettings settings;
        settings.voice.distance = profile.environment.distance;
        const std::uint64_t hash = test::song_hash(profile, settings);
        INFO(baseline.id << " song hash 0x" << std::hex << hash);
        CHECK(hash == baseline.hash);
    }
}

TEST_CASE("shipped profile units render bit-identically to the start of the species block", "[species][regression]") {
    for (const SongBaseline& baseline : UNIT_BASELINES) {
        const std::uint64_t hash = _units_hash(_load(baseline.id));
        INFO(baseline.id << " unit hash 0x" << std::hex << hash);
        CHECK(hash == baseline.hash);
    }
}
