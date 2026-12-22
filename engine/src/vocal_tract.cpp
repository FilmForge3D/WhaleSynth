// Vocal tract: harmonic levels split into source and resonance, resonance moved along frequency.
#include <whale_engine/vocal_tract.hpp>

#include <whale_engine/medium.hpp>

#include <algorithm>
#include <cmath>

namespace whale_engine {

namespace {

// Sound speed in helium over air at the same temperature: 1007 / 343 m/s = 2.9, rounded.
constexpr double HELIUM_FACTOR = 3.0;
// How far the top of the troposphere pulls a part filling towards helium: fill^(1 - 0.5), so a
// half filling goes from factor 2 to 2.4. Chosen by design; the plan only asks for a coupling.
constexpr double ALTITUDE_PULL = 0.5;
// Roll-off of a voiced source after radiation, the usual source-filter assumption (Fant 1960:
// -12 dB/oct at the source, +6 dB/oct radiation). What differs from it counts as resonance.
constexpr double SOURCE_TILT_DB = -6.0;
// N15b: a filling beyond 1 is fantasy (wish 2026-12-18); each further unit of fill adds this much
// to the factor, so fill 2 lands at 5, still inside the 32 partials of the bank for most units.
constexpr double OVERFILL_STEP = 2.0;
constexpr double MAX_FILL = 2.0;

// Level of harmonic `index` (from 0) in dB re the fundamental, explicit or by the tilt rule.
double _level_db(const SpectrumSettings& spectrum, int index) {
    if (spectrum.harmonic_level_count > 0) return spectrum.harmonic_levels_db[static_cast<std::size_t>(index)];
    return spectrum.tilt_db_per_octave * std::log2(index + 1.0);
}

// Resonance part of the levels at a fractional harmonic `number` (clamped to 1..count).
double _resonance_db(const SpectrumSettings& spectrum, int count, double number) {
    const double position = std::clamp(number, 1.0, static_cast<double>(count)) - 1.0;
    const int lower = static_cast<int>(position);
    const int upper = std::min(lower + 1, count - 1);
    const auto at = [&](int index) { return _level_db(spectrum, index) - SOURCE_TILT_DB * std::log2(index + 1.0); };
    return at(lower) + (position - lower) * (at(upper) - at(lower));
}

void _shift_spectrum(SpectrumSettings& spectrum, double factor) {
    const SpectrumSettings original = spectrum;
    const int count = std::clamp(original.harmonic_level_count > 0 ? original.harmonic_level_count : original.partial_count,
                                 1, MAX_PARTIALS);
    spectrum.harmonic_level_count = std::clamp(static_cast<int>(std::lround(count * factor)), 1, MAX_PARTIALS);
    for (int index = 0; index < spectrum.harmonic_level_count; ++index) {
        spectrum.harmonic_levels_db[static_cast<std::size_t>(index)] =
            SOURCE_TILT_DB * std::log2(index + 1.0) + _resonance_db(original, count, (index + 1.0) / factor);
    }
    spectrum.lowpass_harmonic *= factor;
}

}  // namespace

double formant_factor(double fill, double altitude_m) {
    if (fill > 1.0) return HELIUM_FACTOR + OVERFILL_STEP * (std::min(fill, MAX_FILL) - 1.0);
    const double share = std::max(fill, 0.0);
    const double height = std::clamp(altitude_m / MAX_ALTITUDE_M, 0.0, 1.0);
    return 1.0 + (HELIUM_FACTOR - 1.0) * std::pow(share, 1.0 - ALTITUDE_PULL * height);
}

void shift_formants(Unit& unit, double factor) {
    if (factor == 1.0) return;
    unit.formants.shift *= factor;
    _shift_spectrum(unit.spectrum, factor);
    _shift_spectrum(unit.second.spectrum, factor);
    unit.noise.band_hz *= factor;
    unit.noise.band_ratio *= factor;
    unit.creak.skin_hz *= factor;   // N17b: the skin creaks higher through helium too
}

}  // namespace whale_engine
