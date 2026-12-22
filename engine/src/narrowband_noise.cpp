// NarrowbandNoise implementation.
#include <whale_engine/narrowband_noise.hpp>

#include <whale_engine/stationary_state.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace whale_engine {

namespace {

constexpr double MIN_POLE = 1e-9;
constexpr double MIN_CENTRE_HZ = 1e-3;

// Power gain of `order` identical complex one-poles for unit-power white noise.
double _power_gain(double pole, int order) {
    const double decay = 1.0 - pole;
    const double one_minus_square = pole * (2.0 - pole);
    if (order == 1) return pole * pole / one_minus_square;
    return std::pow(pole, 4) * (1.0 + decay * decay) / (one_minus_square * one_minus_square * one_minus_square);
}

}  // namespace

double section_quality(double quality, int order) {
    return quality * std::sqrt(std::exp2(1.0 / order) - 1.0);
}

void NarrowbandNoise::set_band(double centre_hz, double quality, int order, double tick_seconds) {
    order_ = order;
    const double rate = std::numbers::pi * std::max(centre_hz, MIN_CENTRE_HZ) / section_quality(quality, order);
    pole_ = std::max(1.0 - std::exp(-rate * tick_seconds), MIN_POLE);
    drive_ = 1.0 / std::sqrt(_power_gain(pole_, order));
}

void NarrowbandNoise::start(Random& random) {
    const double decay = 1.0 - pole_;
    // x' = A x + b w with state (first, second); a one-section band leaves `second` unused.
    const std::array<double, 4> a = order_ == 2 ? std::array<double, 4>{decay, 0.0, pole_ * decay, decay}
                                                : std::array<double, 4>{decay, 0.0, 0.0, 0.0};
    const std::array<double, 2> b = order_ == 2 ? std::array<double, 2>{pole_, pole_ * pole_}
                                                : std::array<double, 2>{pole_, 0.0};
    const StateCovariance covariance = stationary_covariance(a, b);
    // Real and imaginary parts are independent, each driven with half the unit power.
    const double scale = std::numbers::sqrt2 / 2.0 * drive_;
    const StatePair real = draw_state(covariance, scale, random);
    const StatePair imaginary = draw_state(covariance, scale, random);
    first_ = {real.first, imaginary.first};
    second_ = order_ == 2 ? ComplexValue{real.second, imaginary.second} : first_;
}

ComplexValue NarrowbandNoise::next(Random& random) {
    const double scale = std::numbers::sqrt2 / 2.0 * drive_;
    const double drive_real = scale * random.normal(0.0, 1.0);
    const double drive_imaginary = scale * random.normal(0.0, 1.0);
    first_.real += pole_ * (drive_real - first_.real);
    first_.imaginary += pole_ * (drive_imaginary - first_.imaginary);
    if (order_ != 2) return first_;
    second_.real += pole_ * (first_.real - second_.real);
    second_.imaginary += pole_ * (first_.imaginary - second_.imaginary);
    return second_;
}

}  // namespace whale_engine
