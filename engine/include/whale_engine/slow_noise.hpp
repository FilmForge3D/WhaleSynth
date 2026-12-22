// Slow Gaussian fluctuation (plan T3, port of excitation.slow_noise): white noise through a
// 2nd-order Butterworth low-pass that runs once per control tick, scaled so that its stationary
// standard deviation is the stated one. The state starts in its stationary distribution.
// Drives the slow FM (cents) and AM (dB) of source (c) and the common-phase mixer.
#pragma once

#include <whale_engine/random.hpp>

namespace whale_engine {

class SlowNoise {
public:
    // Sets corner (clamped to 0.45 of the tick rate) and standard deviation; keeps the state.
    void configure(double corner_hz, double tick_rate_hz, double deviation);

    // Draws the state from the stationary distribution of the configured filter.
    void start(Random& random);

    // One value per control tick.
    double next(Random& random);

private:
    double b0_ = 0.0;
    double b1_ = 0.0;
    double b2_ = 0.0;
    double a1_ = 0.0;
    double a2_ = 0.0;
    double scale_ = 0.0;      // deviation / sqrt(variance gain of the filter for unit white noise)
    double state_one_ = 0.0;
    double state_two_ = 0.0;
};

}  // namespace whale_engine
