// Stationary start states for noise-driven filters. A second-order filter driven by
// white noise has a Gaussian state distribution in the long run; drawing the start state from it
// means a noise source starts at its steady level instead of needing seconds to settle (the
// Python prototypes ran a lead-in of up to 200000 ticks, far too long for an audio thread).
#pragma once

#include <whale_engine/random.hpp>

#include <array>

namespace whale_engine {

// Covariance of a two-element state vector.
struct StateCovariance {
    double first_first = 0.0;
    double first_second = 0.0;
    double second_second = 0.0;
};

// Two state values.
struct StatePair {
    double first = 0.0;
    double second = 0.0;
};

// Stationary covariance of x' = A x + b w with unit-variance white w. `a` is row-major
// {a11, a12, a21, a22}; the filter must be stable (poles inside the unit circle).
StateCovariance stationary_covariance(const std::array<double, 4>& a, const std::array<double, 2>& b);

// One Gaussian draw with covariance `covariance`, scaled by `scale`.
StatePair draw_state(const StateCovariance& covariance, double scale, Random& random);

}  // namespace whale_engine
