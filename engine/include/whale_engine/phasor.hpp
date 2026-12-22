// Unit phasor e^(j phase) advanced by a fixed rotation per sample: one complex multiplication per
// sample instead of a sine call. The frequency is set once per control block and the phasor is
// re-normalised at the block start, so rounding does not drift the amplitude (plan T3: keeps
// the source mixture within the 20x real-time budget).
#pragma once

#include <cmath>
#include <numbers>

namespace whale_engine {

struct Phasor {
    double cosine = 1.0;   // real part
    double sine = 0.0;     // imaginary part
    double step_cosine = 1.0;
    double step_sine = 0.0;

    // Puts the phase at `cycles` (any real number of cycles).
    void set_phase(double cycles) {
        cosine = std::cos(2.0 * std::numbers::pi * cycles);
        sine = std::sin(2.0 * std::numbers::pi * cycles);
    }

    // Sets the rotation per sample, in cycles per sample.
    void set_step(double cycles_per_sample) {
        step_cosine = std::cos(2.0 * std::numbers::pi * cycles_per_sample);
        step_sine = std::sin(2.0 * std::numbers::pi * cycles_per_sample);
    }

    // Pulls the length back to 1 (one Newton step; the error per block is ~1e-14).
    void normalise() {
        const double gain = 1.5 - 0.5 * (cosine * cosine + sine * sine);
        cosine *= gain;
        sine *= gain;
    }

    // Rotates by one step.
    void advance() {
        const double next = cosine * step_cosine - sine * step_sine;
        sine = cosine * step_sine + sine * step_cosine;
        cosine = next;
    }
};

}  // namespace whale_engine
