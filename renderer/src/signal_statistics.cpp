// SignalStatistics implementation.
#include "signal_statistics.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

namespace whalerender {

namespace {

// 1 % of full scale: well above any intended content's DC, below audible thumps.
constexpr double DC_LIMIT = 0.01;
constexpr std::uint64_t FNV_PRIME = 0x100000001b3ULL;

}  // namespace

void StatisticsAccumulator::add(std::span<const float> samples) {
    for (const float sample : samples) {
        auto bits = std::bit_cast<std::uint32_t>(sample);
        for (int byte = 0; byte < 4; ++byte, bits >>= 8) hash_ = (hash_ ^ (bits & 0xFFU)) * FNV_PRIME;
        if (!std::isfinite(sample)) {
            ++statistics_.nan_count;
            continue;
        }
        statistics_.peak = std::max(statistics_.peak, static_cast<double>(std::abs(sample)));
        sum_ += sample;
        square_sum_ += static_cast<double>(sample) * sample;
        ++counted_;
    }
}

SignalStatistics StatisticsAccumulator::result() const {
    SignalStatistics statistics = statistics_;
    statistics.hash = hash_;
    if (counted_ > 0) {
        statistics.dc = sum_ / static_cast<double>(counted_);
        statistics.rms = std::sqrt(square_sum_ / static_cast<double>(counted_));
    }
    return statistics;
}

SignalStatistics measure(std::span<const float> samples) {
    StatisticsAccumulator accumulator;
    accumulator.add(samples);
    return accumulator.result();
}

bool is_within_limits(const SignalStatistics& statistics) {
    return statistics.nan_count == 0 && statistics.peak <= 1.0 && std::abs(statistics.dc) < DC_LIMIT;
}

}  // namespace whalerender
