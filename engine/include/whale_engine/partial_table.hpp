// The partial layout of a unit as the excitation sources use it (plan T3, port of
// excitation.partial_table): frequency ratio and sum-normalised level of every harmonic from the
// unit's spectrum (explicit levels or tilt, pitch-following low-pass, fixed random detune), then
// f/2 and f/3 when set, compacted so that slot i is the same partial from block to block. Levels
// follow the oscillator bank's rules but carry no amplitude drift, so the sources and the bank
// are equally loud for the same spectrum.
#pragma once

#include <whale_engine/oscillator_bank.hpp>
#include <whale_engine/random.hpp>

#include <array>

namespace whale_engine {

// Slots: all harmonics plus f/2 and f/3.
inline constexpr int MAX_PARTIAL_SLOTS = MAX_PARTIALS + 2;

struct PartialTable {
    int count = 0;            // slots in use: harmonics first, then f/2 and f/3 when set
    int harmonic_count = 0;
    std::array<double, MAX_PARTIAL_SLOTS> ratio{};          // frequency / fundamental
    std::array<double, MAX_PARTIAL_SLOTS> level{};          // sum-normalised amplitude, no fade
    std::array<double, MAX_PARTIAL_SLOTS> faded{};          // level x Nyquist fade x course gain at this block's end

    // Recomputes ratios (detune drawn from `random` whenever the harmonic count changes), levels
    // and fades for a block that ends at `fundamental_hz`. `gains` (N12d; null = unity) scales
    // `faded` per harmonic, so the normalisation and the source fits keep the unit's spectrum.
    void update(const SpectrumSettings& spectrum, double fundamental_hz, double sample_rate, Random& random,
                const HarmonicGains* gains = nullptr);

    // Mean power of the plain additive tone of the table: 0.5 x sum of level^2.
    [[nodiscard]] double reference_power() const;
};

}  // namespace whale_engine
