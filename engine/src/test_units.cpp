// Test unit values. Starting points from synthesis §1–§2 (frequency ranges, unit lengths,
// pulse rates); tuned by ear and against the reference spectrograms. Harmonic levels where
// noted are measured with whale_analysis.similarity on the annotated excerpts. Values
// marked "fit" come from whale_analysis.fit (E10e, renders/fit/*.fit.json); fitted values
// the measure cannot see (harmonics above a reference's band limit, pulse rates above its
// modulation range) were not adopted: there the tail falls 24 dB/oct from the last harmonic
// the reference shows. E10f refit humpback timbre and pulsing against NOAA + BBC excerpts
// (renders/fit/e10f/), adopted for whoop_up and creak only; pitch and contour stay, because that
// fit averaged song and feeding calls. E10k fit against the median of many field-recording
// events per unit type (renders/fit3/, whale_analysis.distribution): pitch, contour, h2/h3,
// micro FM, pulsing. Noise level (max 0.1), upper slope and formants were held fixed, because
// fitted against field recordings they reproduce the ocean noise floor; from h4 the tail
// falls 12 dB/oct from h3 (between the type tilts of -9 to -18 dB/oct).
#include <whale_engine/test_units.hpp>

#include <array>

namespace whale_engine {

namespace {

using enum CurveShape;

// Contour with up to four breakpoints; unused ones stay out of point_count.
ContourSettings _contour(double base_hz, double duration_s, std::initializer_list<Breakpoint> points) {
    ContourSettings contour;
    contour.base_hz = base_hz;
    contour.duration_s = duration_s;
    contour.point_count = 0;
    for (const Breakpoint& point : points) {
        contour.points[contour.point_count++] = point;
    }
    return contour;
}

FormantSettings _formants(std::initializer_list<std::array<double, 2>> bands, double amount) {
    FormantSettings formants;
    formants.amount = amount;
    for (const auto& band : bands) {
        formants.start_hz[formants.count] = band[0];
        formants.end_hz[formants.count] = band[1];
        ++formants.count;
    }
    return formants;
}

// Humpback "whoop": fast rise over ~1.5 octaves, settles a little lower (synthesis §2.1).
Unit _whoop_up() {
    Unit unit;
    unit.name = "whoop_up";
    // E10k: base 134 Hz, rise ~12 semitones (type: median 236 Hz, glide +9.6 semitones).
    unit.contour = _contour(134.2, 1.2, {{0.0, 0.0, bezier}, {0.65, 11.9, exponential}, {1.0, 9.8, exponential}});
    unit.contour.jitter_fraction = 0.003;
    unit.spectrum = {20, -6.0, 4.0, 0.15, 0.0, 0.0};
    // E10k: h2/h3 fitted (type median -15/-21 dB), tail -12 dB/oct. The E10f plateau around
    // -30 dB was the recordings' noise floor.
    unit.spectrum.set_harmonic_levels({0.0, -6.9, -33.0, -38.0, -41.9, -45.0, -47.7, -50.0});
    unit.spectrum.micro_fm_cents = 19.6;  // E10k fit
    unit.spectrum.micro_am_depth = 0.05;
    unit.noise = {NoiseColor::pink, 0.1, true, true, 2.0, 1000.0, 1.5};  // E10k: capped
    unit.formants = _formants({{500.0, 900.0}, {1500.0, 2300.0}}, 0.85);  // E10f fit: amount
    unit.envelope = {0.06, 0.35, 2.0};
    return unit;
}

// Humpback moan: slow fall by an octave with gentle vibrato that fades in (synthesis §2.1).
Unit _moan_down() {
    Unit unit;
    unit.name = "moan_down";
    // E10k: base 490 Hz, fall ~6 semitones (type: median 473 Hz, glide -10 semitones).
    unit.contour = _contour(489.8, 3.0, {{0.0, 0.0, bezier}, {0.2, 0.5, exponential}, {1.0, -5.91, exponential}});
    // E28: 0.1 st keeps the vibrato's peak slope (2 pi 3 Hz 0.1 = 1.9 st/s) under the glide
    // (2.7 st/s); 0.25 stalled it on every wave. The cleanest
    // moan reference wobbles 0.09 st at 2.6 Hz.
    unit.contour.vibrato_depth_semitones = 0.1;
    unit.contour.vibrato_rate_hz = 3.0;
    unit.contour.vibrato_fade_s = 0.8;
    unit.spectrum = {24, -7.0, 3.0, 0.2, 0.0, 0.0};
    // E10k: h2/h3 fitted (type median -19/-25 dB), tail -12 dB/oct.
    unit.spectrum.set_harmonic_levels({0.0, -7.6, -24.0, -29.0, -32.9, -36.0, -38.7, -41.0});
    unit.spectrum.micro_fm_cents = 3.8;  // E10k fit
    unit.spectrum.micro_am_depth = 0.05;
    unit.formants = _formants({{700.0, 400.0}, {1200.0, 1600.0}, {2600.0, 2200.0}}, 0.96);  // fit: amount
    unit.noise = {NoiseColor::pink, 0.1, true, true, 2.0, 1000.0, 1.5};  // E10k: capped
    unit.envelope = {0.25, 1.0, 1.5};
    return unit;
}

// Humpback grunt: low pulses around 20 Hz with breathy brown noise (§2.3).
Unit _grunt() {
    Unit unit;
    unit.name = "grunt";
    // fit: base 44 Hz, pulses 20.5 Hz; the spectrum stays (the reference cannot judge it).
    unit.contour = _contour(44.0, 0.7, {{0.0, 1.0, exponential}, {1.0, -2.0, exponential}});
    unit.spectrum = {16, -12.0, 6.0, 0.2, 0.4, 0.0};
    // The E10f refit was not adopted: its timbre only fits with its +13 semitones pitch.
    // No E10k refit: event detection starts at 80 Hz, so the grunt type misses low grunts.
    unit.spectrum.lowpass_harmonic = 4.0;
    unit.pulse = {20.5, 0.6, 0.84};
    unit.noise = {NoiseColor::brown, 0.22, true, true, 3.0, 1000.0, 1.0};
    unit.formants = _formants({{350.0, 300.0}, {900.0, 800.0}}, 0.69);
    unit.envelope = {0.03, 0.25, 0.0};
    return unit;
}

// Humpback creak: fast pulses fuse into a rasping timbre (synthesis §2.3; fitted 24–36 Hz).
Unit _creak() {
    Unit unit;
    unit.name = "creak";
    // E10k: base 156 Hz, pulses 39 -> 59 Hz at depth 0.34 (type: median 229 Hz).
    unit.contour = _contour(156.2, 1.5, {{0.0, 0.0, exponential}, {1.0, 3.0, exponential}});
    unit.spectrum = {24, -3.0, 8.0, 0.25, 0.3, 0.2};
    unit.spectrum.set_harmonic_levels({0.0, -17.2, -21.0, -25.9, -29.8, -33.0, -35.6, -37.9});  // E10k
    unit.pulse = {39.4, 0.34, 0.92};
    unit.pulse_rate_end_hz = 59.1;
    unit.noise = {NoiseColor::pink, 0.1, true, true, 4.0, 1000.0, 1.0};  // E10k: capped
    unit.formants = _formants({{800.0, 1100.0}, {2000.0, 2500.0}}, 0.60);
    unit.envelope = {0.04, 0.3, 0.0};
    return unit;
}

// Humpback squeak: high, nearly pure, inverted-U shape with fast vibrato and more jitter.
Unit _squeak() {
    Unit unit;
    unit.name = "squeak";
    // E10k: 736 Hz and nearly flat like the type (median 735 Hz, IQR 722-757); vibrato stays.
    unit.contour = _contour(736.2, 0.6, {{0.0, 0.0, bezier}, {0.5, 0.02, bezier}, {1.0, 0.0, exponential}});
    unit.contour.vibrato_depth_semitones = 0.4;
    unit.contour.vibrato_rate_hz = 6.0;
    unit.contour.vibrato_fade_s = 0.15;
    unit.contour.jitter_fraction = 0.006;
    unit.spectrum = {6, -12.0, 2.0, 0.1, 0.0, 0.0};
    unit.spectrum.set_harmonic_levels({0.0, -20.7, -31.8, -36.7, -40.6, -43.8, -46.4, -48.7});  // E10k
    unit.spectrum.micro_fm_cents = 13.0;  // E10k fit
    unit.envelope = {0.03, 0.2, 2.0};
    return unit;
}

// Blue whale A call (NE Pacific type): ~16 Hz tone in slow pulses, ~15 s (synthesis §1).
// Real frequency; render with 3 octaves of "making audible" to hear it on normal speakers.
Unit _call_a() {
    Unit unit;
    unit.name = "call_a";
    // fit: base 19 Hz, pulse depth/shape, no formant; the fitted pulse rate (36 Hz) lies above
    // the measurable 10 Hz, so the measured ~1.4 per second is used.
    unit.contour = _contour(19.0, 15.0, {{0.0, 0.0, exponential}, {1.0, -0.5, exponential}});
    unit.contour.jitter_fraction = 0.001;
    unit.spectrum = {8, -3.0, 1.0, 0.1, 0.0, 0.0};
    // E10k: only h2/h3 adopted (+3/+5 dB): MARS blue calls carry h2/h3 about as strong as
    // h1. Pitch and pulsing stay: 4 events only, and the fitted 19 Hz pulses at depth 0.09
    // are no pulsing at all.
    unit.spectrum.set_harmonic_levels({0.0, 3.0, 4.9, 0.0, -3.9, -7.1, -9.7, -12.0});
    unit.pulse = {1.4, 0.36, 0.44};
    unit.formants = _formants({{48.0, 47.0}}, 0.0);
    unit.formants.quality = 2.0;
    unit.envelope = {0.3, 2.0, 0.0};
    return unit;
}

// Blue whale B call: long tonal down-sweep over ~18 s with strong 2nd/3rd harmonics (E10k).
Unit _call_b() {
    Unit unit;
    unit.name = "call_b";
    // E10k: base 14.8 Hz, falls <1 semitone (type: median 14 Hz, glide -0.5 semitones).
    unit.contour = _contour(14.8, 18.0, {{0.0, 0.0, exponential}, {0.15, 0.11, exponential}, {1.0, -0.78, exponential}});
    unit.contour.jitter_fraction = 0.001;
    unit.spectrum = {8, -2.0, 1.0, 0.1, 0.0, 0.0};
    // E10k: h2 -4, h3 -13 dB (type median +0.5/-0.3 dB); not a pure tone.
    unit.spectrum.set_harmonic_levels({0.0, -4.2, -13.4, -18.4, -22.3, -25.4, -28.1, -30.4});
    unit.spectrum.micro_fm_cents = 0.6;  // E10k fit
    unit.noise = {NoiseColor::pink, 0.07, true, true, 2.0, 1000.0, 1.5};
    unit.formants = _formants({{51.0, 45.0}}, 0.77);
    unit.formants.quality = 2.0;
    unit.envelope = {1.5, 3.0, 0.0};
    return unit;
}

const std::array<Unit, 7> TEST_UNITS = {_whoop_up(), _moan_down(), _grunt(), _creak(), _squeak(), _call_a(), _call_b()};

}  // namespace

std::span<const Unit> test_units() { return TEST_UNITS; }

const Unit* find_test_unit(std::string_view name) {
    for (const Unit& unit : TEST_UNITS) {
        if (unit.name == name) {
            return &unit;
        }
    }
    return nullptr;
}

}  // namespace whale_engine
