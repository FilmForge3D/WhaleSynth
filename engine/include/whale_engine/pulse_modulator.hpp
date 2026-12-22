// Pulsing amplitude modulation (synthesis §2.3): 2–30 Hz gives audible single pulses
// (grunts, blue-whale A call), 30–150 Hz fuses into a creaky timbre. The pulse shape runs
// from a sine to a narrow pulse; the rate glides linearly across each control block.
#pragma once

#include <whale_engine/random.hpp>

#include <cstdint>

namespace whale_engine {

// Highest shape: at 22 Hz a stroke is about 2 ms wide (power), as measured in the humpback growl.
inline constexpr double MAX_PULSE_SHAPE = 8.0;

// Pulsing of a unit; changes take effect at the next control tick.
struct PulseSettings {
    double rate_hz = 0.0;     // 0 = no pulsing; plan E5: 2–150 Hz
    double shape = 0.0;       // 0 = sine, 1 = narrow pulse, above = ever shorter strokes
    double depth = 1.0;       // 0 = no modulation, 1 = full (silent between pulses)
};

// Gain signal 0..1 that multiplies the tone.
class PulseModulator {
public:
    // Sets the sample rate and restarts the pulse cycle at its quiet point.
    void prepare(double sample_rate);

    // Starts a control block of `samples` samples; the rate ramps to `settings.rate_hz`.
    void set_block(const PulseSettings& settings, int samples);

    // Multiplies `samples` samples of `signal` in place by the pulse gain.
    void apply(float* signal, int samples);

    // Sets the ramp start rate (use when a unit starts).
    void reset_rate(double rate_hz);

    // Takes over the cycle position of `other`, so both pulse in step, while `other` is pulsing.
    void align_to(const PulseModulator& other);

    // Draws every following pulse up to `spread_db` quieter; 0 = all equal, nothing drawn.
    void set_spread(double spread_db);

    // Restarts the random stream of the spread and draws the first pulse's level on the next cycle.
    void seed_spread(std::uint64_t seed);

private:
    double sample_rate_ = 48000.0;
    double phase_ = 0.0;          // cycles, double for long runs
    double start_rate_hz_ = 0.0;
    double end_rate_hz_ = 0.0;
    double exponent_ = 1.0;
    double depth_ = 0.0;
    Random spread_random_{0};
    double spread_db_ = 0.0;
    double pulse_level_ = 1.0;    // drawn level of the current pulse
    int block_samples_ = 1;
    int block_position_ = 0;
};

// Pulse gain at `phase` (cycles) for `shape` 0..MAX_PULSE_SHAPE, in 0..1: raised cosine sharpened by a power.
double pulse_shape(double phase, double shape);

}  // namespace whale_engine
