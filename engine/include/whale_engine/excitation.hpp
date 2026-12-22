// Source mixture of a unit: the alternative to the additive oscillator bank. Three
// sources share one partial layout and one fundamental: (a) noise through pitch-following
// resonators with a coherent tone, (b) an irregular pulse train with narrow-band noise, (c) the
// partials with slow random FM and AM. They are mixed by weights in one of two modes:
//  - sum: the waveforms are added (each scaled to the power of the plain tone), so the sources
//    interfere like in the T2c prototype; humpback character.
//  - common_phase: every harmonic has one carrier phase (contour plus the slow FM wander), the
//    sources only deliver complex envelopes around it, and the envelopes are mixed; nothing
//    cancels (T2e prototype, docs/mischung-phase.md); blue character.
// Controls change once per 32-sample tick, the output does not depend on the host block size,
// nothing is allocated after prepare(), and all random numbers come from this object's own
// streams, so units that do not use it are unaffected. Weights below 0.1 % switch a source off.
#pragma once

#include <whale_engine/excitation_settings.hpp>
#include <whale_engine/excitation_tuning.hpp>
#include <whale_engine/narrowband_noise.hpp>
#include <whale_engine/oscillator_bank.hpp>
#include <whale_engine/partial_table.hpp>
#include <whale_engine/phasor.hpp>
#include <whale_engine/pulse_source.hpp>
#include <whale_engine/random.hpp>
#include <whale_engine/resonator_source.hpp>
#include <whale_engine/slow_noise.hpp>

#include <array>
#include <cstdint>

namespace whale_engine {

// Longest control block render() may be asked to continue (the engine's CONTROL_BLOCK_SIZE).
inline constexpr int EXCITATION_BLOCK_SAMPLES = 32;

class Excitation {
public:
    // Sets the sample rate, clears all state and derives the random streams from `seed`.
    void prepare(double sample_rate, std::uint64_t seed);

    // Sets the ramp start to `fundamental_hz` (use when a unit starts, avoids a sweep in).
    void reset_frequency(double fundamental_hz);

    // Starts a control block of `samples` (at most EXCITATION_BLOCK_SAMPLES) samples: applies the
    // spectrum and the excitation settings and moves the fundamental to `fundamental_hz`.
    void set_block(const SpectrumSettings& spectrum, const ExcitationSettings& excitation, double fundamental_hz,
                   int samples, const HarmonicGains* gains = nullptr);

    // Writes the next `samples` samples of the current block to `output` (overwrites).
    void render(float* output, int samples);

private:
    // Everything one partial slot keeps between ticks.
    struct Slot {
        Phasor carrier{};                    // shared carrier (common phase) or the partial's own phase (sum)
        NarrowbandNoise noise_a{};           // Rician noise of (a), common phase only
        NarrowbandNoise noise_b{};           // narrow noise band of (b), common phase only
        SlowNoise slow_fm{};                 // own slow FM, cents
        SlowNoise slow_am{};                 // own slow AM, dB
        ComplexValue envelope_from{};        // mixed envelope at the start / end of this block
        ComplexValue envelope_to{};
        double level_from = 0.0;             // level at the start / end of this block (common phase and sum (c))
        double level_to = 0.0;
        double fm_from = 0.0;                // slow FM in cents at the start / end of this block
        double fm_to = 0.0;
    };

    // Share of each source, with sources under MIN_ACTIVE_WEIGHT dropped; equal thirds if all are 0.
    void _set_weights(const ExcitationSettings& excitation);
    // Draws the slow FM/AM states on the first tick that needs them.
    void _start_fluctuation(const FluctuationTuning& tuning);
    // Moves slow FM (cents) and AM (dB) of every slot one tick on; `am_db` receives the new AM.
    void _advance_fluctuation(const FluctuationTuning& tuning);
    // Moves the shared jitter and shimmer of (b) one tick on.
    void _advance_pulse_train(const PulseTuning& tuning);
    // Mixed complex envelope of slot `index` for the new tick (common phase).
    ComplexValue _mixed_envelope(std::size_t index, double centre_hz, const ExcitationTuning& tuning);

    void _set_block_sum(const ExcitationTuning& tuning, double mean_hz);
    void _set_block_common_phase(const ExcitationTuning& tuning, double mean_hz);
    void _render_sum(float* output, int samples);
    void _render_common_phase(float* output, int samples);
    // Source (c) alone, waveform version: sine partials with slow FM and AM (overwrites).
    void _render_fluctuation(float* output, int samples);

    double sample_rate_ = 48000.0;
    double tick_seconds_ = 32.0 / 48000.0;
    Random random_{0};         // detune, noise draws, start phases
    Random white_random_{0};   // the white noise of (a) and (b) in sum mode
    PartialTable table_{};
    std::array<double, 3> weights_{};   // normalised shares of (a), (b), (c)
    double weight_norm_ = 1.0;          // 1 / sqrt(sum of squares), sum mode
    MixingMode mixing_ = MixingMode::sum;
    double start_hz_ = 0.0;
    double end_hz_ = 0.0;
    int block_samples_ = 1;
    int block_position_ = 0;
    std::array<Slot, MAX_PARTIAL_SLOTS> slots_{};
    ResonatorSource resonators_{};
    PulseSource pulses_{};
    SlowNoise shared_fm_{};
    SlowNoise shared_am_{};
    double shared_fm_cents_ = 0.0;
    double shared_am_db_ = 0.0;
    std::array<double, MAX_PARTIAL_SLOTS> am_db_{};
    bool is_fluctuation_started_ = false;
    // Shared jitter (fraction of the period) and shimmer (dB) of (b), AR(1) per tick.
    double jitter_ = 0.0;
    double shimmer_db_ = 0.0;
    bool is_pulse_train_started_ = false;
    bool is_noise_a_started_ = false;
    bool is_noise_b_started_ = false;
    std::array<float, EXCITATION_BLOCK_SAMPLES> white_a_{};
    std::array<float, EXCITATION_BLOCK_SAMPLES> white_b_{};
    std::array<float, EXCITATION_BLOCK_SAMPLES> source_a_{};
    std::array<float, EXCITATION_BLOCK_SAMPLES> source_b_{};
    std::array<float, EXCITATION_BLOCK_SAMPLES> source_c_{};
};

}  // namespace whale_engine
