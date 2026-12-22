// Formant bank (synthesis §2.5): 2–4 parallel band-passes whose centre frequencies glide
// slowly and independently of the pitch, giving the vowel-like "ooo-eee" colour. The output
// mixes the dry signal with the summed bands, so a formant amount of 0 passes the tone.
#pragma once

#include <whale_engine/state_variable_filter.hpp>

#include <array>
#include <cstddef>

namespace whale_engine {

// Synthesis §2.5: at most 4 bands.
inline constexpr std::size_t MAX_FORMANTS = 4;

// Formant movement of a unit: each band glides from its start to its end frequency.
struct FormantSettings {
    std::size_t count = 0;                             // 0 = bypass
    std::array<double, MAX_FORMANTS> start_hz{};
    std::array<double, MAX_FORMANTS> end_hz{};
    std::array<double, MAX_FORMANTS> gain{1.0, 1.0, 1.0, 1.0};
    double quality = 4.0;                              // synthesis §2.5: medium resonance
    double amount = 0.7;                               // 0 = dry only, 1 = bands only
    double shift = 1.0;                                // multiplies every centre frequency
};

// Parallel band-pass bank.
class FormantBank {
public:
    // Sets the sample rate and clears all filter states.
    void prepare(double sample_rate);

    // Updates the centre frequencies for unit progress `progress` 0..1 (call per control tick).
    void set_progress(const FormantSettings& settings, double progress);

    // Filters `samples` samples of `signal` in place.
    void process(float* signal, int samples);

private:
    std::array<StateVariableFilter, MAX_FORMANTS> filters_{};
    std::array<float, MAX_FORMANTS> gains_{};
    std::size_t count_ = 0;
    float amount_ = 0.0f;
};

}  // namespace whale_engine
