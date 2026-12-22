// Level statistics printed after every render: peak, RMS, DC offset, NaN count,
// plus a hash of the exact sample bits for the determinism test. Accumulates
// block by block, so hour-long renders need not stay in memory.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace whalerender {

// Summary of one rendered signal; levels in linear full-scale units.
struct SignalStatistics {
    double peak = 0.0;
    double rms = 0.0;
    double dc = 0.0;
    std::size_t nan_count = 0;   // NaN and infinity samples, excluded from the levels
    std::uint64_t hash = 0;      // FNV-1a over the sample bits
};

// Collects statistics over successive blocks.
class StatisticsAccumulator {
public:
    void add(std::span<const float> samples);
    [[nodiscard]] SignalStatistics result() const;

private:
    SignalStatistics statistics_{};
    double sum_ = 0.0;
    double square_sum_ = 0.0;
    std::size_t counted_ = 0;
    std::uint64_t hash_ = 0xcbf29ce484222325ULL;   // FNV-1a 64-bit offset basis
};

// Computes the statistics of `samples` in one go.
SignalStatistics measure(std::span<const float> samples);

// True when the statistics are within the render limits: no NaN, peak ≤ 1, |DC| < 0.01.
bool is_within_limits(const SignalStatistics& statistics);

}  // namespace whalerender
