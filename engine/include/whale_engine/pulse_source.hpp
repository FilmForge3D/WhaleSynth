// Excitation source (b), waveform version (plan T3, port of excitation.synth_source_filter): an
// irregular pulse train (raised-cosine pulses with jitter in the period and shimmer in the
// amplitude, both with memory from cycle to cycle) plus noise confined to narrow bands on the
// first harmonics, through a pitch-following 4th-order Butterworth low-pass. The pulse power and
// the low-pass ratio are fitted once per unit so that harmonics 2-4 match the unit's spectrum.
// Output has the power of the plain additive tone. Used by the `sum` mixing mode.
#pragma once

#include <whale_engine/excitation_tuning.hpp>
#include <whale_engine/partial_table.hpp>
#include <whale_engine/random.hpp>
#include <whale_engine/state_variable_filter.hpp>

#include <array>
#include <cstdint>

namespace whale_engine {

// Parameters of the pulse source found by fit_source_filter().
struct SourceFit {
    double power = 1.0;           // exponent of the raised-cosine pulse (0.5 - 0.5 cos)^power
    double lowpass_ratio = 1.0;   // cut-off of the 4th-order low-pass, multiple of the fundamental
};

// Magnitude of Fourier coefficient `harmonic` (0 = the mean) of one cycle of (0.5 - 0.5 cos)^power.
double pulse_harmonic_magnitude(double power, int harmonic);

// Pulse power and low-pass ratio whose harmonics 2-4 (dB re harmonic 1) come closest to
// `target_db` (three values), searched on a grid within the prototype's bounds (power 1-16,
// ratio 0.5-40) and refined three times around the best point.
SourceFit fit_source_filter(const std::array<double, 3>& target_db);

class PulseSource {
public:
    // Sets the sample rate, clears all state and seeds the jitter and shimmer draws.
    void prepare(double sample_rate, std::uint64_t seed);

    // Starts a control block of `block_samples`; refits when the unit's harmonics 2-4 changed.
    void set_block(const PartialTable& table, const PulseTuning& tuning, double mean_hz, int block_samples);

    // N12d: level of everything above the cycle's first harmonic from the next block on (1 = as fitted).
    void set_overtone_gain(double gain);

    // Writes `samples` samples of the current block to `output` (overwrites), noise bands driven
    // by the unit-variance white noise `white`.
    void render(const float* white, float* output, int samples);

private:
    static constexpr int SHAPE_POINTS = 1024;
    static constexpr int MAX_NOISE_BANDS = 4;
    static constexpr int HARMONIC_SUM_COUNT = 64;

    struct Band {
        std::array<StateVariableFilter, 2> filters{};
        double gain = 0.0;
    };

    // Refits the pulse shape and the analytic power of its filtered harmonics.
    void _refit(const PartialTable& table);
    // Draws the next cycle's jitter and shimmer.
    void _next_cycle(double hz);
    // Amplitude of the current cycle at `phase` in 0..1: shimmer interpolated between cycle centres.
    double _gain_at(double phase) const;

    double sample_rate_ = 48000.0;
    Random random_{0};
    std::array<double, SHAPE_POINTS + 1> shape_{};
    SourceFit fit_{};
    std::array<double, 3> fitted_target_{};
    bool is_fitted_ = false;
    bool is_started_ = false;
    double train_scale_ = 0.0;           // brings the pulse train to rms sqrt(2)/2
    double train_lowpass_share_ = 1.0;   // power fraction of the train left after the low-pass
    double output_scale_ = 0.0;
    double first_harmonic_ = 0.0;        // cosine amplitude of the cycle's fundamental in shape_
    double overtone_gain_ = 1.0;         // N12d, at the current sample
    double overtone_target_ = 1.0;
    double overtone_step_ = 0.0;
    std::array<StateVariableFilter, 2> lowpass_{};
    std::array<Band, MAX_NOISE_BANDS> bands_{};
    int band_count_ = 0;
    // Cycle state.
    double phase_ = 0.0;
    double phase_step_ = 0.0;            // cycles per sample at the unit period, before jitter
    double factor_ = 1.0;                // 1 + jitter of the current cycle
    double jitter_ = 0.0;
    double shimmer_db_ = 0.0;
    double gain_previous_ = 1.0;
    double gain_current_ = 1.0;
    double gain_next_ = 1.0;
    double jitter_sd_ = 0.0;
    double shimmer_sd_db_ = 0.0;
    double correlation_s_ = 1.0;
    double mean_hz_ = 0.0;
};

}  // namespace whale_engine
