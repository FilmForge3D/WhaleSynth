// Excitation source (a), waveform version (plan T3, port of excitation.synth_resonators): one
// white noise through a pitch-following cascade of band-pass resonators on every partial, plus a
// coherent sine per partial that sets the tone-to-noise ratio (Rician mix). The bandwidth f / Q
// sets the roughness; the gain is chosen so the level does not depend on Q or f. Output has the
// power of the plain additive tone, so sources can be mixed by weights alone. Used by the `sum`
// mixing mode; `common_phase` builds the same statistics as an envelope instead.
#pragma once

#include <whale_engine/excitation_tuning.hpp>
#include <whale_engine/partial_table.hpp>
#include <whale_engine/phasor.hpp>
#include <whale_engine/random.hpp>
#include <whale_engine/state_variable_filter.hpp>

#include <array>
#include <cstdint>

namespace whale_engine {

// Gain that makes unit-variance white noise leave a cascade of `order` band-pass sections of total
// quality `quality` centred at `centre_hz` with rms 1/sqrt(2) (prototype: resonator_gain).
double resonator_noise_gain(double centre_hz, double quality, int order, double sample_rate);

// Share of coherent power for a tone `tone_db` above the noise: 1 / (1 + 10^(-tone_db/10)).
double tone_share(double tone_db);

class ResonatorSource {
public:
    // Sets the sample rate, clears all filters and draws the tone phases from `seed`.
    void prepare(double sample_rate, std::uint64_t seed);

    // Starts a control block of `block_samples`: sets resonator centres, noise gains and tone
    // amplitudes from `table`, for a fundamental that averages `mean_hz` over the block.
    void set_block(const PartialTable& table, const ResonatorTuning& tuning, double mean_hz, int block_samples);

    // Writes `samples` samples of the current block to `output` (overwrites), driven by the
    // unit-variance white noise `white`. Several calls may share one block.
    void render(const float* white, float* output, int samples);

private:
    struct Slot {
        std::array<StateVariableFilter, 2> filters{};
        Phasor tone{};
        double noise_gain = 0.0;
        double tone_from = 0.0;
        double tone_to = 0.0;
    };

    double sample_rate_ = 48000.0;
    int order_ = 2;
    int count_ = 0;
    int block_samples_ = 1;
    int block_position_ = 0;
    std::array<Slot, MAX_PARTIAL_SLOTS> slots_{};
};

}  // namespace whale_engine
