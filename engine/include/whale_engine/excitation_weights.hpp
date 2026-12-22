// Per-call source weights of a unit (plan T3, schema group `excitation`): the mean weights of one
// call are the fit weights blended towards the equal weights, and a Dirichlet draw around them
// gives the call's own mix (port of excitation_mix.draw_weights). All functions are
// allocation-free and deterministic for a given Random state.
#pragma once

#include <whale_engine/excitation_settings.hpp>
#include <whale_engine/random.hpp>

#include <array>

namespace whale_engine {

// Standard deviation of one weight (at mean 1/3) at which the draw reaches its widest spread: the
// concentration floor of 0.5 (excitation_mix.MIN_CONCENTRATION) caps the spread there.
inline constexpr double MAX_WEIGHT_SPREAD = 0.5;

// `weights` divided by their sum; equal thirds when the sum is not above 0.
std::array<double, 3> normalised_weights(const std::array<double, 3>& weights);

// fit x (1 - blend) + equal x blend, per weight (blend 0 = fit weights, 1 = equal weights).
std::array<double, 3> blended_weights(const std::array<double, 3>& fit, const std::array<double, 3>& equal,
                                      double blend);

// Dirichlet concentration k that gives a weight of mean 1/3 the standard deviation
// `standard_deviation` (variance m (1 - m) / (k + 1)), floored at 0.5; 0 gives infinity.
double weight_concentration(double standard_deviation);

// Weights of one call: a Dirichlet draw with mean `mean` (10 % of it spread evenly, so a weight of 0
// can still move) and the concentration of `standard_deviation`. Returns `mean` unchanged when
// `standard_deviation` is 0 and draws nothing from `random` then.
std::array<double, 3> draw_weights(const std::array<double, 3>& mean, double standard_deviation, Random& random);

}  // namespace whale_engine
