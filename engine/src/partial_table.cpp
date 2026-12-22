// PartialTable implementation.
#include <whale_engine/partial_table.hpp>

#include <algorithm>
#include <cmath>

namespace whale_engine {

namespace {

// Plan E4 (oscillator_bank.cpp): partials above 0.45 fs are silent, fading in over 0.05 fs.
constexpr double NYQUIST_FADE_END = 0.45;
constexpr double NYQUIST_FADE_WIDTH = 0.05;

double _nyquist_gain(double frequency_hz, double sample_rate) {
    return std::clamp((NYQUIST_FADE_END * sample_rate - frequency_hz) / (NYQUIST_FADE_WIDTH * sample_rate), 0.0, 1.0);
}

// Explicit level (dB re the fundamental) of harmonic `index` or the tilt rule.
double _harmonic_amplitude(const SpectrumSettings& spectrum, int index) {
    const double level_db = spectrum.harmonic_level_count > 0
                                ? spectrum.harmonic_levels_db[static_cast<std::size_t>(index)]
                                : spectrum.tilt_db_per_octave * std::log2(index + 1.0);
    return std::pow(10.0, level_db / 20.0);
}

}  // namespace

void PartialTable::update(const SpectrumSettings& spectrum, double fundamental_hz, double sample_rate, Random& random,
                          const HarmonicGains* gains) {
    const int wanted = std::clamp(
        spectrum.harmonic_level_count > 0 ? spectrum.harmonic_level_count : spectrum.partial_count, 1, MAX_PARTIALS);
    if (wanted != harmonic_count) {
        // Fixed detune per harmonic, drawn on each count change; the fundamental stays exact.
        ratio[0] = 1.0;
        for (int index = 1; index < wanted; ++index) {
            const double cents = random.uniform(-1.0, 1.0) * spectrum.detune_cents;
            ratio[static_cast<std::size_t>(index)] = (index + 1.0) * std::exp2(cents / 1200.0);
        }
        harmonic_count = wanted;
    }
    int slots = harmonic_count;
    std::array<double, MAX_PARTIAL_SLOTS> amplitude{};
    double sum = 0.0;
    for (int index = 0; index < harmonic_count; ++index) {
        const auto slot = static_cast<std::size_t>(index);
        amplitude[slot] = _harmonic_amplitude(spectrum, index) * lowpass_gain(ratio[slot], spectrum.lowpass_harmonic);
        sum += amplitude[slot];
    }
    const double subs[2] = {spectrum.subharmonic_half, spectrum.subharmonic_third};
    const double sub_ratio[2] = {0.5, 1.0 / 3.0};
    for (int sub = 0; sub < 2; ++sub) {
        if (subs[sub] <= 0.0) continue;
        const auto slot = static_cast<std::size_t>(slots++);
        ratio[slot] = sub_ratio[sub];
        amplitude[slot] = subs[sub] * lowpass_gain(ratio[slot], spectrum.lowpass_harmonic);
        sum += amplitude[slot];
    }
    const double scale = sum > 0.0 ? 1.0 / sum : 0.0;
    for (int index = 0; index < std::max(slots, count); ++index) {
        const auto slot = static_cast<std::size_t>(index);
        level[slot] = index < slots ? amplitude[slot] * scale : 0.0;
        faded[slot] = level[slot] * _nyquist_gain(fundamental_hz * ratio[slot], sample_rate);
        if (gains != nullptr && index < harmonic_count) faded[slot] *= (*gains)[slot];
    }
    count = slots;
}

double PartialTable::reference_power() const {
    double sum = 0.0;
    for (int index = 0; index < count; ++index) {
        sum += level[static_cast<std::size_t>(index)] * level[static_cast<std::size_t>(index)];
    }
    return 0.5 * sum;
}

}  // namespace whale_engine
