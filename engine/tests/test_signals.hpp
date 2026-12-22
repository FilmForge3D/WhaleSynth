// Signal-measurement helpers shared by the engine tests: Goertzel power, RMS, peak search.
#pragma once

#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <span>

namespace whale_engine::test {

inline constexpr double SAMPLE_RATE = 48000.0;

// Allocations counted by the replaced global operator new in whale_voice_tests.cpp.
extern std::atomic<long long> allocation_count;

// Power of `signal` at `frequency_hz` (Goertzel algorithm, arbitrary non-bin frequency).
inline double goertzel_power(std::span<const float> signal, double frequency_hz, double sample_rate = SAMPLE_RATE) {
    const double coefficient = 2.0 * std::cos(2.0 * std::numbers::pi * frequency_hz / sample_rate);
    double previous = 0.0;
    double before_previous = 0.0;
    for (const float sample : signal) {
        const double current = sample + coefficient * previous - before_previous;
        before_previous = previous;
        previous = current;
    }
    return previous * previous + before_previous * before_previous - coefficient * previous * before_previous;
}

// Frequency with the highest Goertzel power between `low_hz` and `high_hz` in `step_hz` steps.
inline double strongest_frequency(std::span<const float> signal, double low_hz, double high_hz, double step_hz) {
    double best_hz = low_hz;
    double best_power = -1.0;
    for (double hz = low_hz; hz <= high_hz; hz += step_hz) {
        const double power = goertzel_power(signal, hz);
        if (power > best_power) {
            best_power = power;
            best_hz = hz;
        }
    }
    return best_hz;
}

// Root mean square of `signal`.
inline double rms(std::span<const float> signal) {
    double sum = 0.0;
    for (const float sample : signal) {
        sum += static_cast<double>(sample) * sample;
    }
    return signal.empty() ? 0.0 : std::sqrt(sum / static_cast<double>(signal.size()));
}

// 64-bit FNV-1a over the little-endian bytes of the samples; the hash the renderer prints
// (renderer/src/signal_statistics.cpp) and the bit-identity guards compare.
inline std::uint64_t fnv_hash(std::span<const float> signal) {
    constexpr std::uint64_t OFFSET = 14695981039346656037ULL;
    constexpr std::uint64_t PRIME = 1099511628211ULL;
    std::uint64_t hash = OFFSET;
    for (const float sample : signal) {
        auto bits = std::bit_cast<std::uint32_t>(sample);
        for (int byte = 0; byte < 4; ++byte, bits >>= 8) hash = (hash ^ (bits & 0xFFU)) * PRIME;
    }
    return hash;
}

// True when every sample is a finite number.
inline bool is_finite(std::span<const float> signal) {
    for (const float sample : signal) {
        if (!std::isfinite(sample)) {
            return false;
        }
    }
    return true;
}

}  // namespace whale_engine::test
