// Deterministic random numbers for the engine. std::mt19937_64 fixes the raw bit sequence
// across standard libraries; the distributions below are our own because the std::
// distributions are not portable between MSVC and libstdc++. Each voice draws from its own
// stream derived from one seed, so adding a voice never shifts another voice's numbers.
#pragma once

#include <cstddef>
#include <cstdint>
#include <random>
#include <span>

namespace whale_engine {

// Portable random source: raw bits from mt19937_64, distributions implemented here.
class Random {
public:
    // Seeds the generator directly with `seed`.
    explicit Random(std::uint64_t seed);

    // Independent stream `stream` derived from `seed` (SplitMix64 mixing of both).
    static Random for_stream(std::uint64_t seed, std::uint64_t stream);

    // Next 64 raw bits of the mt19937_64 sequence.
    std::uint64_t next_bits();

    // Uniform double in [0, 1) with 53 bits of resolution.
    double uniform();

    // Uniform double in [low, high).
    double uniform(double low, double high);

    // Normally distributed double (Box–Muller, one value per call, no cached pair).
    double normal(double mean, double standard_deviation);

    // Uniform integer in [low, high], both inclusive, without modulo bias.
    std::int64_t integer(std::int64_t low, std::int64_t high);

    // Index chosen with probability proportional to its weight; negative weights count as 0.
    // Returns 0 when all weights are 0 or the span is empty.
    std::size_t weighted(std::span<const double> weights);

private:
    std::mt19937_64 engine_;
};

}  // namespace whale_engine
