// Excitation of a unit as plain data: how much of the new noise-based source mixture
// replaces the additive oscillator bank, in which proportions its three sources (a) resonators
// on noise, (b) irregular pulse train, (c) slow FM/AM of the partials are mixed, and whether
// they are added as waveforms or on a shared carrier phase per harmonic. The default
// (amount 0) is today's bank alone, bit for bit.
#pragma once

#include <array>
#include <cstdint>

namespace whale_engine {

// How the sources are combined: `sum` adds the waveforms, so the
// sources interfere (wanted character for humpback); `common_phase` gives every harmonic one
// carrier phase and mixes the sources as envelopes around it, so they never cancel (blue).
enum class MixingMode : std::uint8_t {
    sum,
    common_phase,
};

struct ExcitationSettings {
    double amount = 0.0;   // 0 = oscillator bank only, 1 = source mixture only, between = crossfade
    // Weights of (a), (b), (c); any non-negative values, used relative to their sum.
    std::array<double, 3> weights{1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0};
    MixingMode mixing = MixingMode::sum;
};

}  // namespace whale_engine
