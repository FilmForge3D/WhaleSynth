// StateVariableFilter implementation (Simper, "Linear Trapezoidal Integrated SVF", 2013).
#include <whale_engine/state_variable_filter.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

// Keep the cutoff below 0.49·fs: tan() explodes at Nyquist.
constexpr double MAX_FREQUENCY_FRACTION = 0.49;
constexpr double MIN_FREQUENCY_HZ = 1.0;
constexpr double MIN_QUALITY = 0.05;

}  // namespace

void StateVariableFilter::prepare(double sample_rate) {
    sample_rate_ = sample_rate;
    reset();
    set(1000.0, 0.707);
}

void StateVariableFilter::reset() {
    state_one_ = 0.0;
    state_two_ = 0.0;
}

void StateVariableFilter::set(double frequency_hz, double quality) {
    const double frequency = std::clamp(frequency_hz, MIN_FREQUENCY_HZ, MAX_FREQUENCY_FRACTION * sample_rate_);
    gain_ = std::tan(std::numbers::pi * frequency / sample_rate_);
    damping_ = 1.0 / std::max(quality, MIN_QUALITY);
    coefficient_ = 1.0 / (1.0 + gain_ * (gain_ + damping_));
}

}  // namespace whale_engine
