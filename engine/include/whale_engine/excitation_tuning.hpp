// Fixed settings of the three excitation sources, the `*_best` settings of the
// Python prototypes (tools/analysis/whale_analysis/excitation.py, variants_for) that the T2c
// and T2e listening sessions judged. They are tuning constants of the engine, not profile
// fields: the profile chooses amount, weights and mixing mode only. The mixing mode picks the
// set (sum = humpback set, common_phase = blue set), because the two modes are the two
// species' choices in the shipped profiles.
#pragma once

#include <whale_engine/excitation_settings.hpp>

namespace whale_engine {

// (a) noise through `order` cascaded resonators of total quality `quality` on every harmonic
// (bandwidth f / quality), plus a coherent sine of `tone_db` power relative to the noise.
struct ResonatorTuning {
    double quality = 20.0;
    int order = 2;
    double tone_db = 6.0;
};

// (b) irregular pulse train (jitter: period sd as a fraction, shimmer: amplitude sd in dB,
// memory `correlation_s` from period to period) plus noise `noise_db` below the train, confined
// to narrow bands of quality `noise_quality` on the first `noise_harmonics` harmonics.
struct PulseTuning {
    double jitter = 0.010;
    double shimmer_db = 2.0;
    double correlation_s = 0.05;
    double noise_db = -35.0;
    double noise_quality = 20.0;
    int noise_harmonics = 4;
};

// (c) slow FM (cents) and AM (dB) per partial: low-passed noise with the given corners, a
// `shared_fraction` of the variance common to all partials.
struct FluctuationTuning {
    double fm_cents = 15.0;
    double fm_corner_hz = 8.0;
    double am_db = 1.5;
    double am_corner_hz = 8.0;
    double shared_fraction = 0.5;
};

struct ExcitationTuning {
    ResonatorTuning resonators{};
    PulseTuning pulse{};
    FluctuationTuning fluctuation{};
};

// Humpback best settings (excitation.variants_for("humpback")).
inline constexpr ExcitationTuning HUMPBACK_TUNING{
    {20.0, 2, 6.0}, {0.010, 2.0, 0.05, -35.0, 20.0, 4}, {15.0, 8.0, 1.5, 8.0, 0.5}};

// Blue best settings (excitation.variants_for("blue")).
inline constexpr ExcitationTuning BLUE_TUNING{
    {40.0, 2, 3.0}, {0.012, 2.5, 1.0, -35.0, 20.0, 4}, {20.0, 0.5, 3.5, 0.4, 0.7}};

// The tuning set that goes with a mixing mode.
inline constexpr const ExcitationTuning& tuning_for(MixingMode mixing) {
    return mixing == MixingMode::common_phase ? BLUE_TUNING : HUMPBACK_TUNING;
}

}  // namespace whale_engine
