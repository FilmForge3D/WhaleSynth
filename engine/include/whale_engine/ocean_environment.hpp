// The ocean around all voices (synthesis §3, plan E17): a feedback delay network with
// 8 lines and a Hadamard matrix for the long, dark reverberation (4–8 s), plus a noise bed
// (pink or brown) with optional snapping-shrimp clicks. Input is the summed reverb send of
// the voices (mono); output is stereo. Delay lines sized in prepare(), no allocation after.
#pragma once

#include <whale_engine/noise.hpp>
#include <whale_engine/random.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace whale_engine {

inline constexpr std::size_t FDN_LINES = 8;

struct OceanSettings {
    double reverb_s = 6.0;          // RT60 at low frequencies
    double damping_hz = 3000.0;     // in-loop low-pass: highs die out faster (dark)
    // Linear level of the old brown/pink noise bed; off by default since T9e (the Ambience module
    // replaces it, confirmed by listening). 0.003 would put it near -58 dBFS in a song; 0.03
    // (-38 dBFS) stood out at H2b.
    double noise_bed = 0.0;
    NoiseColor noise_color = NoiseColor::brown;
    double shrimp_rate_per_s = 0.0; // snapping-shrimp clicks per second (0 = off)
    double shrimp_level = 0.05;
};

class OceanEnvironment {
public:
    void prepare(double sample_rate, std::uint64_t seed);
    void reset();
    void set(const OceanSettings& settings);
    // Adds reverb of `send` plus the noise bed to left/right (accumulating).
    void process(float send, float& left, float& right);

private:
    void _update_gains();
    float _shrimp();

    double sample_rate_ = 48000.0;
    OceanSettings settings_{};
    std::array<std::vector<float>, FDN_LINES> lines_{};
    std::array<std::size_t, FDN_LINES> positions_{};
    std::array<double, FDN_LINES> gains_{};
    std::array<double, FDN_LINES> damping_state_{};
    double damping_coefficient_ = 1.0;
    NoiseSource noise_{};
    NoiseSource noise_right_{};
    Random clicks_{0};
    double click_envelope_ = 0.0;
};

}  // namespace whale_engine
