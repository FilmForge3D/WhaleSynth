// Random: SplitMix64 stream derivation and the hand-written distributions.
#include <whale_engine/random.hpp>

#include <cmath>
#include <limits>
#include <numbers>

namespace whale_engine {

namespace {

// SplitMix64 finaliser (Steele, Lea, Flood 2014): decorrelates neighbouring seeds.
std::uint64_t _split_mix(std::uint64_t value) {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31);
}

}  // namespace

Random::Random(std::uint64_t seed) : engine_(seed) {}

Random Random::for_stream(std::uint64_t seed, std::uint64_t stream) {
    return Random(_split_mix(seed ^ _split_mix(stream)));
}

std::uint64_t Random::next_bits() { return engine_(); }

double Random::uniform() {
    // Top 53 bits fill a double's mantissa exactly: 2^-53 steps in [0, 1).
    return static_cast<double>(next_bits() >> 11) * 0x1.0p-53;
}

double Random::uniform(double low, double high) { return low + (high - low) * uniform(); }

double Random::normal(double mean, double standard_deviation) {
    const double radius_source = 1.0 - uniform();  // (0, 1], keeps log finite
    const double angle = 2.0 * std::numbers::pi * uniform();
    return mean + standard_deviation * std::sqrt(-2.0 * std::log(radius_source)) * std::cos(angle);
}

std::int64_t Random::integer(std::int64_t low, std::int64_t high) {
    if (high <= low) {
        return low;
    }
    const std::uint64_t range = static_cast<std::uint64_t>(high - low) + 1;
    if (range == 0) {  // full 64-bit range
        return static_cast<std::int64_t>(next_bits());
    }
    // Reject the top partial bucket so every value is equally likely.
    const std::uint64_t limit = std::numeric_limits<std::uint64_t>::max() - std::numeric_limits<std::uint64_t>::max() % range;
    std::uint64_t bits = next_bits();
    while (bits >= limit) {
        bits = next_bits();
    }
    return low + static_cast<std::int64_t>(bits % range);
}

std::size_t Random::weighted(std::span<const double> weights) {
    double total = 0.0;
    for (const double weight : weights) {
        total += weight > 0.0 ? weight : 0.0;
    }
    if (total <= 0.0) {
        return 0;
    }
    double remaining = uniform() * total;
    std::size_t last_positive = 0;
    for (std::size_t index = 0; index < weights.size(); ++index) {
        if (weights[index] <= 0.0) {
            continue;
        }
        last_positive = index;
        remaining -= weights[index];
        if (remaining < 0.0) {
            return index;
        }
    }
    return last_positive;  // rounding left a sliver: the last eligible entry takes it
}

}  // namespace whale_engine
