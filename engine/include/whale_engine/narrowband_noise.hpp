// Unit-power complex noise with the baseband shape of a resonator cascade (plan T3, port of
// mixing_phase.narrowband_noise): complex white noise through `order` identical complex
// one-poles with bandwidth f / quality, one step per control tick. Used as the Rician noise part
// of source (a) and as the narrow noise bands of source (b) in common-phase mixing, where the
// noise rides on the shared carrier of each harmonic.
#pragma once

#include <whale_engine/random.hpp>

namespace whale_engine {

// A complex sample (baseband envelope value).
struct ComplexValue {
    double real = 0.0;
    double imaginary = 0.0;
};

class NarrowbandNoise {
public:
    // Sets the band: centre `centre_hz`, total quality `quality` of `order` (1 or 2) sections,
    // control tick length `tick_seconds`. Keeps the state; call once per tick as the centre moves.
    void set_band(double centre_hz, double quality, int order, double tick_seconds);

    // Draws the state from the stationary distribution of the current band.
    void start(Random& random);

    // One value per tick, unit mean power.
    ComplexValue next(Random& random);

private:
    double pole_ = 0.0;       // alpha: share of the step taken per tick
    double drive_ = 1.0;      // 1 / sqrt(power gain): makes the output power 1
    int order_ = 2;
    ComplexValue first_{};
    ComplexValue second_{};
};

// Q of each of `order` identical sections whose cascade has the -3 dB width f / quality.
double section_quality(double quality, int order);

}  // namespace whale_engine
