// SlowNoise implementation.
#include <whale_engine/slow_noise.hpp>

#include <whale_engine/stationary_state.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

// scipy.signal.butter(2, corner) is the bilinear Butterworth; the RBJ low-pass at Q = 1/sqrt(2)
// is the same filter.
constexpr double BUTTERWORTH_Q = std::numbers::sqrt2 / 2.0;
// The prototype clips the corner below this fraction of the tick rate.
constexpr double MAX_CORNER_FRACTION = 0.45;

}  // namespace

void SlowNoise::configure(double corner_hz, double tick_rate_hz, double deviation) {
    const double corner = std::min(corner_hz, MAX_CORNER_FRACTION * tick_rate_hz);
    const double omega = 2.0 * std::numbers::pi * corner / tick_rate_hz;
    const double alpha = std::sin(omega) / (2.0 * BUTTERWORTH_Q);
    const double a0 = 1.0 + alpha;
    b0_ = (1.0 - std::cos(omega)) / 2.0 / a0;
    b1_ = (1.0 - std::cos(omega)) / a0;
    b2_ = b0_;
    a1_ = -2.0 * std::cos(omega) / a0;
    a2_ = (1.0 - alpha) / a0;
    // Direct form II transposed as a state-space system: x' = A x + B w, y = b0 w + x1.
    const std::array<double, 4> a{-a1_, 1.0, -a2_, 0.0};
    const std::array<double, 2> b{b1_ - a1_ * b0_, b2_ - a2_ * b0_};
    const StateCovariance covariance = stationary_covariance(a, b);
    scale_ = deviation / std::sqrt(b0_ * b0_ + covariance.first_first);
}

void SlowNoise::start(Random& random) {
    const std::array<double, 4> a{-a1_, 1.0, -a2_, 0.0};
    const std::array<double, 2> b{b1_ - a1_ * b0_, b2_ - a2_ * b0_};
    const StatePair state = draw_state(stationary_covariance(a, b), 1.0, random);
    state_one_ = state.first;
    state_two_ = state.second;
}

double SlowNoise::next(Random& random) {
    const double input = random.normal(0.0, 1.0);
    const double output = b0_ * input + state_one_;
    state_one_ = b1_ * input - a1_ * output + state_two_;
    state_two_ = b2_ * input - a2_ * output;
    return output * scale_;
}

}  // namespace whale_engine
