// VoiceRenderer with the test units: every unit renders finite audio below 0 dBFS, ends,
// and is identical for every host block size.
#include "test_signals.hpp"

#include <whale_engine/test_units.hpp>
#include <whale_engine/voice_renderer.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

using namespace whale_engine;
using whale_engine::test::SAMPLE_RATE;

namespace {

// Renders `unit` until it ends (at most 30 s) in host blocks of `block_size`.
std::vector<float> _render_unit(const Unit& unit, int block_size, double transpose_octaves = 0.0) {
    VoiceRenderer voice;
    voice.prepare(SAMPLE_RATE, 42);
    voice.start(unit, transpose_octaves);
    std::vector<float> output;
    std::vector<float> block(static_cast<std::size_t>(block_size));
    const auto limit = static_cast<std::size_t>(30 * SAMPLE_RATE);
    while (voice.is_active() && output.size() < limit) {
        voice.render(block.data(), block_size);
        output.insert(output.end(), block.begin(), block.end());
    }
    return output;
}

}  // namespace

TEST_CASE("Every test unit renders finite audio below full scale and ends") {
    for (const Unit& unit : test_units()) {
        // Catch2's string_view printer is not built into the library here; copy to a string.
        const std::string name(unit.name);
        CAPTURE(name);
        const auto output = _render_unit(unit, 512);
        REQUIRE(test::is_finite(output));
        double peak = 0.0;
        for (const float sample : output) peak = std::max(peak, static_cast<double>(std::abs(sample)));
        CHECK(peak < 1.0);
        CHECK(peak > 0.01);
        CHECK(output.size() < static_cast<std::size_t>(30 * SAMPLE_RATE));
        CHECK(output.size() >= static_cast<std::size_t>(unit.contour.duration_s * SAMPLE_RATE));
    }
}

TEST_CASE("Voice output is identical for host block sizes 1, 64, 512 and 1013") {
    const Unit& unit = *find_test_unit("creak");
    const auto reference = _render_unit(unit, 64);
    for (const int block_size : {1, 512, 1013}) {
        CAPTURE(block_size);
        auto output = _render_unit(unit, block_size);
        output.resize(reference.size(), 0.0f);
        CHECK(std::equal(reference.begin(), reference.end(), output.begin()));
    }
}

TEST_CASE("Transposition by 3 octaves moves the blue-whale call up by a factor of 8") {
    const Unit& unit = *find_test_unit("call_b");
    const auto plain = _render_unit(unit, 512);
    const auto audible = _render_unit(unit, 512, 3.0);
    // First 2 s: the sweep starts at 17 Hz.
    const std::vector<float> plain_start(plain.begin(), plain.begin() + static_cast<long>(2 * SAMPLE_RATE));
    const std::vector<float> audible_start(audible.begin(), audible.begin() + static_cast<long>(2 * SAMPLE_RATE));
    const double plain_peak = test::strongest_frequency(plain_start, 14.0, 20.0, 0.05);
    const double audible_peak = test::strongest_frequency(audible_start, 112.0, 160.0, 0.4);
    CHECK(std::abs(audible_peak / plain_peak - 8.0) < 0.2);
}

TEST_CASE("Updating with unchanged values does not change the output; new values are heard") {
    const Unit& unit = *find_test_unit("whoop_up");
    const auto reference = _render_unit(unit, 512);
    VoiceRenderer voice;
    voice.prepare(SAMPLE_RATE, 42);
    voice.start(unit, 0.0);
    std::vector<float> output;
    std::vector<float> block(512);
    while (voice.is_active()) {
        voice.update(unit, 0.0);
        voice.render(block.data(), 512);
        output.insert(output.end(), block.begin(), block.end());
    }
    CHECK(output == reference);

    Unit higher = unit;
    higher.contour.base_hz *= 2.0;
    voice.start(unit, 0.0);
    voice.render(block.data(), 512);
    voice.update(higher, 0.0);
    std::vector<float> after(static_cast<std::size_t>(SAMPLE_RATE / 4));
    voice.render(after.data(), static_cast<int>(after.size()));
    const std::vector<float> unchanged(reference.begin() + 512, reference.begin() + 512 + static_cast<long>(after.size()));
    CHECK(test::rms(after) > 0.0);
    CHECK(after != unchanged);
}

namespace {

struct UnitHash {
    const char* name;
    std::uint64_t hash;
};

// Recorded with this test body on the engine before the excitation sources (commit 07f4e38,
// MSVC release): seed 42, host block 512, no transposition, rendered to the end of the unit.
constexpr UnitHash UNIT_HASHES[] = {
    {"whoop_up", 0x9e7ab803430185dfULL},
    {"moan_down", 0x4fd7234570bad316ULL},
    {"grunt", 0xcb49d5e129fa0100ULL},
    {"creak", 0xd7b9ec82351bfbebULL},
    {"squeak", 0xc72ec6d2054c4fcdULL},
    {"call_a", 0xe49e6b0cd50bfacbULL},
    {"call_b", 0xb7a28822ba8d13f7ULL},
};

}  // namespace

TEST_CASE("Every test unit renders bit-identically to the engine before T3", "[regression]") {
    for (const UnitHash& expected : UNIT_HASHES) {
        const Unit& unit = *find_test_unit(expected.name);
        const auto output = _render_unit(unit, 512);
        INFO(expected.name << " hash " << std::hex << test::fnv_hash(output));
        CHECK(test::fnv_hash(output) == expected.hash);
    }
}

TEST_CASE("Unknown unit names are not found") {
    CHECK(find_test_unit("whoop_up") != nullptr);
    CHECK(find_test_unit("nonexistent") == nullptr);
}
