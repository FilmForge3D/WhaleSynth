// Additive oscillator bank (synthesis §2.2): up to 32 harmonic partials with continuous
// phase, levels from an explicit per-harmonic list (or a spectral tilt as fallback), a
// low-pass that follows the pitch, a fixed small detune, a slow amplitude drift and a
// micro vibrato/tremolo per partial, and optional subharmonics at f/2 and f/3. Partials
// near Nyquist fade out softly instead of aliasing. Controls change once per control
// tick; frequency and levels ramp linearly across the control block so a glide never
// steps between samples.
#pragma once

#include <whale_engine/harmonic_course.hpp>
#include <whale_engine/random.hpp>

#include <array>
#include <cstdint>
#include <initializer_list>

namespace whale_engine {

// Upper bound from the engine plan's real-time rules; fixes the per-voice memory.
inline constexpr int MAX_PARTIALS = 32;
static_assert(MAX_PARTIALS == MAX_COURSE_HARMONICS);

// Spectrum of a unit; changes take effect at the next control tick.
struct SpectrumSettings {
    int partial_count = 16;
    double tilt_db_per_octave = -6.0;    // negative = darker
    double detune_cents = 3.0;           // maximum fixed detune per partial (random ±)
    double drift_depth = 0.15;           // amplitude drift, fraction of each partial's level
    double subharmonic_half = 0.0;       // level of f/2 relative to the fundamental
    double subharmonic_third = 0.0;      // level of f/3 relative to the fundamental
    // Explicit levels of harmonics 1..n in dB re the fundamental (E4b, measured from the
    // references). n > 0 replaces partial_count and tilt; n = 0 keeps the tilt.
    std::array<double, MAX_PARTIALS> harmonic_levels_db{};
    int harmonic_level_count = 0;
    double lowpass_harmonic = 0.0;       // 12 dB/oct cutoff as multiple of f0; 0 = off
    double micro_fm_cents = 0.0;         // per-partial vibrato depth (each partial 50-100 %)
    double micro_am_depth = 0.0;         // per-partial tremolo depth, fraction of level
    CourseSettings course{};             // N12d: level and overtones over the unit; default off

    // Sets the explicit harmonic levels from `levels_db` (at most MAX_PARTIALS are used).
    void set_harmonic_levels(std::initializer_list<double> levels_db);
};

// Gain of the pitch-following low-pass for a partial at `ratio` × f0 (1 when off).
double lowpass_gain(double ratio, double lowpass_harmonic);

// Sine partial bank rendering one mono signal.
class OscillatorBank {
public:
    // Sets the sample rate and per-partial random phases/detune/drift from `seed`.
    void prepare(double sample_rate, std::uint64_t seed);

    // Starts a control block of `samples` samples: applies `spectrum` and ramps the
    // frequency from the previous block's end value to `fundamental_hz`. `gains` scales each
    // harmonic after normalisation (N12d; null = unity).
    void set_block(const SpectrumSettings& spectrum, double fundamental_hz, int samples,
                   const HarmonicGains* gains = nullptr);

    // Writes the next `samples` samples of the current control block to `output`
    // (overwrites). Several calls may share one control block.
    void render(float* output, int samples);

    // Sets the ramp start to `fundamental_hz` (use when a unit starts, avoids a sweep in).
    void reset_frequency(double fundamental_hz);

private:
    // One sine: phase in cycles, double so a one-hour run does not drift.
    struct Partial {
        double phase = 0.0;
        double ratio = 1.0;          // frequency relative to the fundamental
        double level = 0.0;          // level at the end of this block
        double drift = 0.0;          // current drift offset, fraction
        double drift_target = 0.0;
        double wobble_phase = 0.0;   // micro FM/AM oscillator, cycles
        double wobble_rate_hz = 0.0;
        double wobble_scale = 0.0;   // this partial's share of the depth, 0.5-1
        double fm_from = 1.0;        // frequency factor at the start / end of this block
        double fm_to = 1.0;
    };

    // Recomputes each partial's level from profile or tilt, low-pass, drift, tremolo and
    // the Nyquist fade; advances the micro FM/AM oscillators by one block.
    void _update_levels(const SpectrumSettings& spectrum, double fundamental_hz);

    // Level of slot `index` before drift, tremolo and normalisation.
    double _base_level(const SpectrumSettings& spectrum, int index) const;

    double sample_rate_ = 48000.0;
    Random random_{0};
    std::array<Partial, MAX_PARTIALS + 2> partials_{};  // + f/2 and f/3
    std::array<double, MAX_PARTIALS + 2> previous_levels_{};
    int active_count_ = 0;
    double start_hz_ = 0.0;
    double end_hz_ = 0.0;
    int block_samples_ = 1;
    int block_position_ = 0;
};

}  // namespace whale_engine
