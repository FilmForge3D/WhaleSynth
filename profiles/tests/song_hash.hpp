// Test helper: hashes a whole song render so regression guards can compare engines bit for bit.
// The hash is 64-bit FNV-1a over the little-endian bytes of the interleaved float samples, the
// same hash the renderer prints (renderer/src/signal_statistics.cpp).
#pragma once

#include <whale_engine/song_engine.hpp>

#include <bit>
#include <cstdint>
#include <vector>

namespace test {

constexpr double SONG_SAMPLE_RATE = 48000.0;
constexpr int SONG_BLOCK = 512;
constexpr double SONG_SECONDS = 20.0;

constexpr std::uint64_t FNV_OFFSET = 14695981039346656037ULL;
constexpr std::uint64_t FNV_PRIME = 1099511628211ULL;

// Folds one float sample into an FNV-1a hash.
inline std::uint64_t add_to_hash(std::uint64_t hash, float sample) {
    auto bits = std::bit_cast<std::uint32_t>(sample);
    for (int byte = 0; byte < 4; ++byte, bits >>= 8) hash = (hash ^ (bits & 0xFFU)) * FNV_PRIME;
    return hash;
}

// Hash of a 20 s song at 48 kHz, block 512, seed 1, with the given profile and settings.
inline std::uint64_t song_hash(const whale_engine::Profile& profile, const whale_engine::SongEngineSettings& settings) {
    whale_engine::SongEngine engine;
    engine.prepare(SONG_SAMPLE_RATE, 1, SONG_BLOCK);
    engine.set(settings);
    engine.set_profile(&profile);
    std::vector<float> left(SONG_BLOCK);
    std::vector<float> right(SONG_BLOCK);
    std::uint64_t hash = FNV_OFFSET;
    const int blocks = static_cast<int>(SONG_SECONDS * SONG_SAMPLE_RATE / SONG_BLOCK);
    for (int block = 0; block < blocks; ++block) {
        engine.render(left.data(), right.data(), SONG_BLOCK);
        for (int index = 0; index < SONG_BLOCK; ++index) {
            hash = add_to_hash(hash, left[static_cast<std::size_t>(index)]);
            hash = add_to_hash(hash, right[static_cast<std::size_t>(index)]);
        }
    }
    return hash;
}

}  // namespace test
