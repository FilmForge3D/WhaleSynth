// Noise sources (synthesis §2.4): white, pink and brown noise, optionally through a
// band-pass whose centre follows the pitch. Used for breathy parts, blow sounds and the
// onset of some units; usually 5–20 % of the mix.
#pragma once

#include <whale_engine/harmonic_course.hpp>
#include <whale_engine/random.hpp>
#include <whale_engine/state_variable_filter.hpp>

#include <array>
#include <cstdint>

namespace whale_engine {

// Most band-passes in series: 18 dB/octave puts the hiss five octaves above the band at -90 dB.
inline constexpr int MAX_NOISE_BAND_ORDER = 3;

// Spectral colour of the raw noise.
enum class NoiseColor : std::uint8_t {
    white,  // flat
    pink,   // −3 dB/octave
    brown,  // −6 dB/octave
};

// Noise of a unit; changes take effect at the next control tick.
struct NoiseSettings {
    NoiseColor color = NoiseColor::pink;
    double level = 0.0;              // synthesis §2.4: typically 0.05–0.2
    bool is_band_limited = true;
    bool follows_pitch = true;       // band centre = pitch × band_ratio, else band_hz
    double band_ratio = 2.0;
    double band_hz = 1000.0;
    double band_quality = 1.5;
    int band_order = 1;              // N12g: band-passes in series, 6 dB/octave of both skirts each
    double pulse_depth = 0.0;        // N12c: pulses in step with the unit's pulse rate; 0 = steady noise
    double pulse_shape = 0.0;        // as PulseSettings::shape, up to MAX_PULSE_SHAPE for short strokes
    double pulse_spread_db = 0.0;    // each pulse drawn down to this much quieter
    CourseCurve level_course{};      // the noise's own level over the unit, on top of the voice's
    CourseCurve band_octaves{};      // shift of the band centre over the unit; the points' values are octaves, not dB
};

// Coloured, optionally band-passed noise generator.
class NoiseSource {
public:
    // Sets the sample rate and seeds the generator; clears filter states.
    void prepare(double sample_rate, std::uint64_t seed);

    // Applies `settings` for the coming control block at pitch `pitch_hz`.
    void set_block(const NoiseSettings& settings, double pitch_hz);

    // Next raw sample of `color`, roughly in −1..1, before band-pass and level.
    float next_raw(NoiseColor color);

    // Adds `samples` samples of noise (band-passed and scaled by the level) to `output`.
    void add_to(float* output, int samples);

private:
    Random random_{0};
    std::array<StateVariableFilter, MAX_NOISE_BAND_ORDER> bands_{};
    NoiseSettings settings_{};
    double pink_[7] = {};    // Paul Kellet's refined pink filter states
    double brown_ = 0.0;
};

}  // namespace whale_engine
