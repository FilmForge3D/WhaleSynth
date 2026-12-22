// Excitation weights: blend and Dirichlet draw.
#include <whale_engine/excitation_weights.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace whale_engine {

namespace {

// excitation_mix.py: concentration floor, and the share of the Dirichlet mean spread evenly.
constexpr double MIN_CONCENTRATION = 0.5;
constexpr double UNIFORM_SHARE = 0.1;
constexpr double EQUAL_SHARE = 1.0 / 3.0;

// Gamma(shape, 1) draw: Marsaglia and Tsang (2000) for shape >= 1, and shape + 1 with the
// u^(1/shape) boost below that (the draw may underflow to 0 for a tiny shape, which is correct).
double _gamma(double shape, Random& random) {
    if (shape < 1.0) {
        const double boosted = _gamma(shape + 1.0, random);
        return boosted * std::pow(random.uniform(), 1.0 / shape);
    }
    const double d = shape - 1.0 / 3.0;
    const double c = 1.0 / std::sqrt(9.0 * d);
    for (;;) {
        const double x = random.normal(0.0, 1.0);
        const double v = std::pow(1.0 + c * x, 3.0);
        if (v <= 0.0) continue;
        const double u = random.uniform();
        if (std::log(std::max(u, std::numeric_limits<double>::min())) < 0.5 * x * x + d - d * v + d * std::log(v)) {
            return d * v;
        }
    }
}

}  // namespace

std::array<double, 3> normalised_weights(const std::array<double, 3>& weights) {
    const double sum = weights[0] + weights[1] + weights[2];
    if (!(sum > 0.0)) return {EQUAL_SHARE, EQUAL_SHARE, EQUAL_SHARE};
    return {weights[0] / sum, weights[1] / sum, weights[2] / sum};
}

std::array<double, 3> blended_weights(const std::array<double, 3>& fit, const std::array<double, 3>& equal,
                                      double blend) {
    return {fit[0] * (1.0 - blend) + equal[0] * blend, fit[1] * (1.0 - blend) + equal[1] * blend,
            fit[2] * (1.0 - blend) + equal[2] * blend};
}

double weight_concentration(double standard_deviation) {
    if (!(standard_deviation > 0.0)) return std::numeric_limits<double>::infinity();
    return std::max(2.0 / (9.0 * standard_deviation * standard_deviation) - 1.0, MIN_CONCENTRATION);
}

std::array<double, 3> draw_weights(const std::array<double, 3>& mean, double standard_deviation, Random& random) {
    if (!(standard_deviation > 0.0)) return mean;
    const double concentration = weight_concentration(standard_deviation);
    std::array<double, 3> drawn{};
    double sum = 0.0;
    for (std::size_t source = 0; source < 3; ++source) {
        const double shape = concentration * (mean[source] * (1.0 - UNIFORM_SHARE) + UNIFORM_SHARE * EQUAL_SHARE);
        drawn[source] = _gamma(shape, random);
        sum += drawn[source];
    }
    if (!(sum > 0.0)) return mean;
    return {drawn[0] / sum, drawn[1] / sum, drawn[2] / sum};
}

}  // namespace whale_engine
