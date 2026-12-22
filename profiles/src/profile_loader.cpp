// Profile loader: structure via nlohmann/json (no exceptions), units via unit_from_json after
// merging the species defaults, then a range check of every value.
#include <whale_profiles/profile_loader.hpp>
#include <whale_profiles/unit_json.hpp>

#include "embedded.hpp"
#include "json_reading.hpp"
#include "names.hpp"

#include <whale_engine/excitation_weights.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <format>
#include <utility>
#include <vector>

namespace whale_profiles {

namespace {

using namespace reading;
using whale_engine::Profile;

constexpr int SCHEMA_VERSION = 1;

// Allowed ranges. They bound what the engine can render sensibly, not what a species uses:
// pitch from infrasonic blue whale calls (~10 Hz) to the top of hearing, durations up to the
// 20 s units of synthesis §4 with headroom, levels in the engine's own units.
constexpr Range BASE_HZ{5.0, 20000.0};
constexpr Range DURATION_S{0.05, 60.0};
constexpr Range SEMITONES{-48.0, 48.0};
constexpr Range FRACTION{0.0, 1.0};
constexpr Range LEVEL_DB{-120.0, 12.0};
constexpr Range FILTER_HZ{10.0, 20000.0};
constexpr Range RATE_HZ{0.0, 200.0};

void _check_contour(Checker& checker, const whale_engine::ContourSettings& contour, const std::string& prefix) {
    checker.range(prefix + "contour.baseHz", contour.base_hz, BASE_HZ);
    checker.range(prefix + "contour.durationS", contour.duration_s, DURATION_S);
    for (std::size_t index = 0; index < contour.point_count; ++index) {
        const auto& point = contour.points[index];
        const auto field = std::format("{}contour.points[{}]", prefix, index);
        checker.range(field, point.time, FRACTION);
        checker.range(field, point.semitones, SEMITONES);
        if (index > 0 && point.time <= contour.points[index - 1].time) checker.fail(field, "times must rise");
    }
    if (contour.points[0].time != 0.0 || contour.points[contour.point_count - 1].time != 1.0) {
        checker.fail(prefix + "contour.points", "expected the first time 0 and the last time 1");
    }
    checker.range(prefix + "contour.vibratoRateHz", contour.vibrato_rate_hz, {0.0, 20.0});
    checker.range(prefix + "contour.vibratoDepthSemitones", contour.vibrato_depth_semitones, {0.0, 12.0});
    checker.range(prefix + "contour.vibratoFadeS", contour.vibrato_fade_s, {0.0, 10.0});
    checker.range(prefix + "contour.jitter", contour.jitter_fraction, {0.0, 0.1});
    checker.range(prefix + "contour.jumpRatePerS", contour.jump_rate_per_s, {0.0, 10.0});
    checker.range(prefix + "contour.jumpSemitones", contour.jump_semitones, SEMITONES);
    checker.range(prefix + "contour.jumpHoldS", contour.jump_hold_s, {0.0, 10.0});
    checker.range(prefix + "contour.repeat", contour.repeat_count, {1.0, static_cast<double>(whale_engine::MAX_CONTOUR_REPEATS)});
    // N13a: an octave or a quarter of the tempo per figure is far beyond the measured cascades
    // (Weddell seal and bearded seal drift a few semitones and percent per figure).
    checker.range(prefix + "contour.repeatStepSemitones", contour.repeat_step_semitones, {-12.0, 12.0});
    checker.range(prefix + "contour.repeatTempo", contour.repeat_tempo, {0.75, 1.33});
    checker.range(prefix + "contour.repeatGap", contour.repeat_gap, {0.0, 0.9});
}

// N12d: one curve of spectrum.course; +12 dB is the most a course may lift a voice above its spectrum.
void _check_curve(Checker& checker, const whale_engine::CourseCurve& curve, const std::string& path,
                  Range values = {-90.0, 12.0}) {
    for (int index = 0; index < curve.count; ++index) {
        const auto& point = curve.points[static_cast<std::size_t>(index)];
        const auto field = std::format("{}[{}]", path, index);
        checker.range(field, point.time, FRACTION);
        checker.range(field, point.db, values);
        if (index > 0 && point.time <= curve.points[static_cast<std::size_t>(index - 1)].time) checker.fail(field, "times must rise");
    }
}

void _check_spectrum(Checker& checker, const whale_engine::SpectrumSettings& spectrum, const std::string& prefix) {
    for (int index = 0; index < spectrum.harmonic_level_count; ++index) {
        checker.range(std::format("{}spectrum.harmonicLevelsDb[{}]", prefix, index),
                      spectrum.harmonic_levels_db[static_cast<std::size_t>(index)], LEVEL_DB);
    }
    checker.range(prefix + "spectrum.partials", spectrum.partial_count, {1.0, static_cast<double>(whale_engine::MAX_PARTIALS)});
    checker.range(prefix + "spectrum.tiltDbPerOctave", spectrum.tilt_db_per_octave, {-60.0, 6.0});
    checker.range(prefix + "spectrum.lowpassHarmonic", spectrum.lowpass_harmonic, {0.0, static_cast<double>(whale_engine::MAX_PARTIALS)});
    checker.range(prefix + "spectrum.microFmCents", spectrum.micro_fm_cents, {0.0, 100.0});
    checker.range(prefix + "spectrum.microAmDepth", spectrum.micro_am_depth, FRACTION);
    checker.range(prefix + "spectrum.detuneCents", spectrum.detune_cents, {0.0, 100.0});
    checker.range(prefix + "spectrum.drift", spectrum.drift_depth, FRACTION);
    checker.range(prefix + "spectrum.subHalf", spectrum.subharmonic_half, FRACTION);
    checker.range(prefix + "spectrum.subThird", spectrum.subharmonic_third, FRACTION);
    _check_curve(checker, spectrum.course.level, prefix + "spectrum.course.levelDb");
    _check_curve(checker, spectrum.course.overtones, prefix + "spectrum.course.overtonesDb");
    checker.range(prefix + "spectrum.course.overtoneSpread", spectrum.course.overtone_spread, {0.0, 2.0});
    checker.range(prefix + "spectrum.course.flickerDb", spectrum.course.flicker_db, {0.0, 15.0});
    checker.range(prefix + "spectrum.course.levelFlickerDb", spectrum.course.level_flicker_db, {0.0, 12.0});
    checker.range(prefix + "spectrum.course.flickerHz", spectrum.course.flicker_hz, {0.1, 50.0});
}

void _check_sound(Checker& checker, const whale_engine::Unit& unit) {
    checker.range("pulse.rateHz", unit.pulse.rate_hz, RATE_HZ);
    if (unit.pulse_rate_end_hz >= 0.0) checker.range("pulse.rateEndHz", unit.pulse_rate_end_hz, RATE_HZ);
    checker.range("pulse.shape", unit.pulse.shape, FRACTION);
    checker.range("pulse.depth", unit.pulse.depth, FRACTION);
    // Up to 4 since N12g: three band-passes in series leave about a quarter of the raw noise's amplitude.
    checker.range("noise.level", unit.noise.level, {0.0, 4.0});
    checker.range("noise.bandRatio", unit.noise.band_ratio, {0.1, 64.0});
    checker.range("noise.bandHz", unit.noise.band_hz, FILTER_HZ);
    checker.range("noise.bandQuality", unit.noise.band_quality, {0.1, 50.0});
    checker.range("noise.bandOrder", unit.noise.band_order, {1.0, static_cast<double>(whale_engine::MAX_NOISE_BAND_ORDER)});
    checker.range("noise.pulseDepth", unit.noise.pulse_depth, FRACTION);
    checker.range("noise.pulseShape", unit.noise.pulse_shape, {0.0, whale_engine::MAX_PULSE_SHAPE});
    checker.range("noise.pulseSpreadDb", unit.noise.pulse_spread_db, {0.0, 24.0});
    _check_curve(checker, unit.noise.level_course, "noise.levelDb");
    _check_curve(checker, unit.noise.band_octaves, "noise.bandOctaves", {-5.0, 5.0});
    for (std::size_t index = 0; index < unit.formants.count; ++index) {
        checker.range(std::format("formants.startHz[{}]", index), unit.formants.start_hz[index], FILTER_HZ);
        checker.range(std::format("formants.endHz[{}]", index), unit.formants.end_hz[index], FILTER_HZ);
        checker.range(std::format("formants.gain[{}]", index), unit.formants.gain[index], {0.0, 4.0});
    }
    checker.range("formants.quality", unit.formants.quality, {0.1, 50.0});
    checker.range("formants.amount", unit.formants.amount, FRACTION);
    checker.range("envelope.attackS", unit.envelope.attack_s, {0.0, 10.0});
    checker.range("envelope.releaseS", unit.envelope.release_s, {0.0, 30.0});
    checker.range("envelope.pitchCouplingDb", unit.envelope.pitch_coupling_db_per_octave, {-24.0, 24.0});
}

void _read_variation(Checker& checker, const json& entry, whale_engine::UnitVariation& variation) {
    const json* group = member(entry, "variation");
    if (group == nullptr) return;
    if (!group->is_object()) return checker.fail("variation", "expected an object");
    number(checker, *group, "durationPercent", variation.duration_percent);
    number(checker, *group, "pitchSemitones", variation.pitch_semitones);
    number(checker, *group, "formantPercent", variation.formant_percent);
    number(checker, *group, "mutationWeight", variation.mutation_weight);
    number(checker, *group, "harmonicTiltDb", variation.harmonic_tilt_db);
    number(checker, *group, "noisePercent", variation.noise_percent);
    number(checker, *group, "vibratoPercent", variation.vibrato_percent);
    number(checker, *group, "glidePercent", variation.glide_percent);
    number(checker, *group, "turningPoint", variation.turning_point);
    number(checker, *group, "pulseRatePercent", variation.pulse_rate_percent);
    number(checker, *group, "pulseDepth", variation.pulse_depth);
    number(checker, *group, "attackPercent", variation.attack_percent);
    number(checker, *group, "releasePercent", variation.release_percent);
    number(checker, *group, "pitchJitterPercent", variation.pitch_jitter_percent);
    number(checker, *group, "pitchSemitonesUp", variation.pitch_semitones_up);
    number(checker, *group, "harmonicTiltDbUp", variation.harmonic_tilt_up_db);
    // Up to 100 since T3: the grunt of T2d2 varies its length by 60 %.
    checker.range("variation.durationPercent", variation.duration_percent, {0.0, 100.0});
    checker.range("variation.pitchSemitones", variation.pitch_semitones, {0.0, 12.0});
    checker.range("variation.formantPercent", variation.formant_percent, {0.0, 50.0});
    checker.range("variation.mutationWeight", variation.mutation_weight, {0.0, 10.0});
    // Texture variation ranges: docs/profile-schema.md 6b.
    checker.range("variation.harmonicTiltDb", variation.harmonic_tilt_db, {0.0, 12.0});
    checker.range("variation.noisePercent", variation.noise_percent, {0.0, 100.0});
    checker.range("variation.vibratoPercent", variation.vibrato_percent, {0.0, 100.0});
    checker.range("variation.glidePercent", variation.glide_percent, {0.0, 100.0});
    checker.range("variation.turningPoint", variation.turning_point, {0.0, 0.3});
    // Up to 300 since T5b (grunt: reference IQR is twice its median); above 100 only the upper side grows.
    checker.range("variation.pulseRatePercent", variation.pulse_rate_percent, {0.0, 300.0});
    checker.range("variation.pulseDepth", variation.pulse_depth, {0.0, 1.0});
    checker.range("variation.attackPercent", variation.attack_percent, {0.0, 100.0});
    checker.range("variation.releasePercent", variation.release_percent, {0.0, 100.0});
    // Up to 600 since T5c: factor up to 7 lifts the base jitter (≈ 5 cents) to the 35 cents of the
    // reference spread; above 100 only the upper side grows.
    checker.range("variation.pitchJitterPercent", variation.pitch_jitter_percent, {0.0, 600.0});
    // Upward extent of the asymmetric ranges; a negative value only appears when the field is absent.
    if (member(*group, "pitchSemitonesUp") != nullptr) checker.range("variation.pitchSemitonesUp", variation.pitch_semitones_up, {0.0, 12.0});
    if (member(*group, "harmonicTiltDbUp") != nullptr) checker.range("variation.harmonicTiltDbUp", variation.harmonic_tilt_up_db, {0.0, 12.0});
}

// Group 5b: amount, the two weight triples (each 0..1, sum above 0), the
// blend range and the weight spread; the triples are normalised to sum 1 once they pass.
void _check_excitation(Checker& checker, whale_engine::Unit& unit, whale_engine::ExcitationVariation& variation) {
    checker.range("excitation.amount", unit.excitation.amount, FRACTION);
    const std::pair<const char*, std::array<double, 3>*> triples[] = {{"weightsFit", &variation.weights_fit},
                                                                      {"weightsEqual", &variation.weights_equal}};
    for (const auto& [name, weights] : triples) {
        double sum = 0.0;
        for (std::size_t index = 0; index < weights->size(); ++index) {
            checker.range(std::format("excitation.{}[{}]", name, index), (*weights)[index], FRACTION);
            sum += (*weights)[index];
        }
        if (!(sum > 0.0)) checker.fail(std::format("excitation.{}", name), "expected a sum above 0");
    }
    checker.interval("excitation.blend", variation.blend, FRACTION);
    checker.range("excitation.weightSpread", variation.weight_spread, {0.0, whale_engine::MAX_WEIGHT_SPREAD});
    if (!checker.is_ok()) return;
    variation.weights_fit = whale_engine::normalised_weights(variation.weights_fit);
    variation.weights_equal = whale_engine::normalised_weights(variation.weights_equal);
    unit.excitation.weights = whale_engine::blended_weights(variation.weights_fit, variation.weights_equal,
                                                            0.5 * (variation.blend.low + variation.blend.high));
}

// N12a group "clicks.bang": ranges around the measured gunshot (10 ms hit, tail 0.18 s later, 0.2 s decay).
void _check_bang(Checker& checker, const whale_engine::BangSettings& bang, const std::string& prefix) {
    if (bang.decay_s == 0.0) return;
    checker.range(prefix + "clicks.bang.decayS", bang.decay_s, {0.001, 0.2});
    checker.range(prefix + "clicks.bang.levelDb", bang.level_db, {-40.0, 20.0});
    checker.range(prefix + "clicks.bang.centreHz", bang.centre_hz, {50.0, 8000.0});
    checker.range(prefix + "clicks.bang.tailLevelDb", bang.tail_level_db, {-120.0, 0.0});
    checker.range(prefix + "clicks.bang.tailDelayS", bang.tail_delay_s, {0.0, 1.0});
    checker.range(prefix + "clicks.bang.tailDecayS", bang.tail_decay_s, {0.01, 2.0});
    checker.range(prefix + "clicks.bang.tailCentreHz", bang.tail_centre_hz, {0.0, 16000.0});
}

// N2 group "clicks" (read by unit_from_json): ranges of the click generator.
void _check_clicks(Checker& checker, const whale_engine::ClickSettings& clicks, const std::string& prefix) {
    if (!clicks.is_active) return;
    // 0.1 to 1000 clicks per second: slow sperm-whale clicks (~1/s) up to a dolphin buzz (ICI ~1 ms).
    constexpr Range CLICK_RATE_HZ{0.1, 1000.0};
    checker.range(prefix + "clicks.rateHz", clicks.rate_hz, CLICK_RATE_HZ);
    if (clicks.rate_end_hz >= 0.0) checker.range(prefix + "clicks.rateEndHz", clicks.rate_end_hz, CLICK_RATE_HZ);
    checker.range(prefix + "clicks.jitter", clicks.jitter, {0.0, 0.9});
    for (std::size_t index = 0; index < clicks.coda_count; ++index) {
        checker.range(std::format("{}clicks.codaS[{}]", prefix, index), clicks.coda_intervals_s[index], {0.001, 10.0});
    }
    checker.range(prefix + "clicks.centreHz", clicks.centre_hz, {100.0, 20000.0});
    // N12g: the narwhal clip's clicks start between 6 and 12 kHz (± 0.5 octaves) and differ by about 15 dB.
    checker.range(prefix + "clicks.centreSpread", clicks.centre_spread, {0.0, 2.0});
    checker.range(prefix + "clicks.levelSpreadDb", clicks.level_spread_db, {0.0, 40.0});
    // 0.1-5 ms: a broadband dolphin click up to a long, narrow-band sperm-whale pulse; the table holds 5 ms.
    checker.range(prefix + "clicks.lengthS", clicks.length_s, {0.0001, 0.005});
    checker.range(prefix + "clicks.pulses", static_cast<double>(clicks.pulse_count), {1.0, static_cast<double>(whale_engine::MAX_CLICK_PULSES)});
    // 1-20 ms: the sperm whale's inter-pulse interval of 2-8 ms with headroom (Møhl et al. 2003).
    checker.range(prefix + "clicks.pulseIntervalS", clicks.pulse_interval_s, {0.001, 0.02});
    checker.range(prefix + "clicks.pulseDecay", clicks.pulse_decay, FRACTION);
    checker.range(prefix + "clicks.levelDb", clicks.level_db, LEVEL_DB);
    checker.range(prefix + "clicks.toneLevel", clicks.tone_level, FRACTION);
    _check_bang(checker, clicks.bang, prefix);
    if (clicks.body_hz <= 0.0) return;
    // N7c body: 20-2000 Hz covers the measured knocks (pilot whale 100-340 Hz, orca 250-600 Hz);
    // 1-30 ms decay gives events of about 5-150 ms (measured: 30-40 ms).
    checker.range(prefix + "clicks.bodyHz", clicks.body_hz, {20.0, 2000.0});
    checker.range(prefix + "clicks.bodyDecayS", clicks.body_decay_s, {0.001, 0.03});
    checker.range(prefix + "clicks.bodyLevelDb", clicks.body_level_db, {-40.0, 20.0});
}

// N5 group "second": its contour and spectrum as the unit's own, plus its level; N7b its pulse and clicks.
void _check_second(Checker& checker, const whale_engine::SecondPitchSettings& second) {
    if (!second.is_active) return;
    _check_contour(checker, second.contour, "second.");
    _check_spectrum(checker, second.spectrum, "second.");
    checker.range("second.levelDb", second.level_db, LEVEL_DB);
    checker.range("second.excitationAmount", second.excitation_amount, FRACTION);
    checker.range("second.pulse.rateHz", second.pulse.rate_hz, RATE_HZ);   // N7b
    checker.range("second.pulse.shape", second.pulse.shape, FRACTION);
    checker.range("second.pulse.depth", second.pulse.depth, FRACTION);
    _check_clicks(checker, second.clicks, "second.");
}

// N17 group "creak" (read by unit_from_json).
void _check_creak(Checker& checker, const whale_engine::CreakSettings& creak) {
    if (!creak.is_active) return;
    // 0.5 (a skin that barely moves) to 200 slips per second (a squeak).
    checker.range("creak.rateHz", creak.rate_hz, {0.5, 200.0});
    checker.range("creak.rateEndHz", creak.rate_end_hz, {0.5, 200.0});
    checker.range("creak.irregularity", creak.irregularity, FRACTION);
    checker.range("creak.skinHz", creak.skin_hz, {30.0, 4000.0});
    checker.range("creak.stretchSemitones", creak.stretch_semitones, {-24.0, 24.0});
    checker.range("creak.decayS", creak.decay_s, {0.01, 3.0});
    checker.range("creak.levelDb", creak.level_db, {-60.0, 6.0});
    checker.range("creak.toneLevel", creak.tone_level, FRACTION);
    checker.range("creak.highPassHz", creak.high_pass_hz, {0.0, 8000.0});
    checker.range("creak.drive", creak.drive, FRACTION);
}

// N16 group "body" (read by unit_from_json): a hull's lowest mode (20 Hz) up to a small glass shard.
void _check_body(Checker& checker, const whale_engine::BodySettings& body) {
    if (!body.is_active) return;
    checker.range("body.baseHz", body.base_hz, {20.0, 8000.0});
    checker.range("body.levelDb", body.level_db, {-60.0, 24.0});
    checker.range("body.bendSemitones", body.bend_semitones, {-24.0, 24.0});
    checker.range("body.dryLevel", body.dry_level, FRACTION);
    for (std::size_t index = 0; index < body.mode_count; ++index) {
        checker.range(std::format("body.modes[{}] ratio", index), body.modes[index].ratio, {0.1, 64.0});
        // 10 ms (a dull knock) to 30 s (a large bell's hum).
        checker.range(std::format("body.modes[{}] decayS", index), body.modes[index].decay_s, {0.01, 30.0});
        checker.range(std::format("body.modes[{}] levelDb", index), body.modes[index].level_db, {-60.0, 12.0});
    }
}

// G7 group "bubbles" of a unit entry: duration, rate, radius range, level; makes the unit a bubble burst.
void _read_bubbles(Checker& checker, const json& entry, whale_engine::Unit& unit) {
    const json* group = member(entry, "bubbles");
    if (group == nullptr) return;
    if (!group->is_object()) return checker.fail("bubbles", "expected an object");
    auto& bubbles = unit.bubbles;
    bubbles.is_active = true;
    whale_engine::Range radius{bubbles.radius_low_mm, bubbles.radius_high_mm};
    number(checker, *group, "durationS", unit.contour.duration_s);
    number(checker, *group, "ratePerS", bubbles.rate_per_s);
    pair(checker, *group, "radiusMm", radius);
    number(checker, *group, "levelDb", bubbles.level_db);
    number(checker, *group, "peakRadiusMm", bubbles.radius_peak_mm);
    bubbles.radius_low_mm = radius.low;
    bubbles.radius_high_mm = radius.high;
    checker.range("bubbles.durationS", unit.contour.duration_s, DURATION_S);
    // 0.1 to 100 bubbles per second: a few pops up to a dense stream; the ring pool holds the top rate.
    checker.range("bubbles.ratePerS", bubbles.rate_per_s, {0.1, 100.0});
    // 0.5-100 mm = Minnaert 6.5 kHz down to 33 Hz: the ambience's radii (1.9-5.4 mm) up to the large
    // bubbles of a whale's burst (H7: a dense burst sounds low).
    checker.interval("bubbles.radiusMm", radius, {0.5, 100.0});
    // Optional peak radius, 0 = none; when given at least the upper edge radius.
    if (bubbles.radius_peak_mm != 0.0) checker.range("bubbles.peakRadiusMm", bubbles.radius_peak_mm, {radius.high, 100.0});
    checker.range("bubbles.levelDb", bubbles.level_db, LEVEL_DB);
}

// One unit: species defaults patched by the entry, read by unit_from_json, then checked.
void _read_unit(Checker& checker, const json& defaults, const json& entry, Profile& profile) {
    whale_engine::ProfileUnit unit;
    unit.id = text(checker, entry, "id");
    checker.set_path(std::format("units[{}] ({}).", profile.units.size(), unit.id));
    if (!checker.is_ok()) return;
    json merged = defaults;
    merged.merge_patch(entry);
    merged.erase("variation");
    merged.erase("bubbles");
    const UnitJsonResult parsed = unit_from_json(merged.dump());
    if (!parsed.parsed) return checker.fail("", parsed.error);
    unit.unit = parsed.parsed->unit;
    // A bubble unit (G7) does not use the call fields it inherits from the species defaults.
    if (member(entry, "bubbles") == nullptr) {
        _check_contour(checker, unit.unit.contour, "");
        _check_spectrum(checker, unit.unit.spectrum, "");
        _check_sound(checker, unit.unit);
    }
    unit.excitation_variation = parsed.parsed->excitation_variation;
    _check_excitation(checker, unit.unit, unit.excitation_variation);
    _check_clicks(checker, unit.unit.clicks, "");
    _check_second(checker, unit.unit.second);
    _check_creak(checker, unit.unit.creak);
    _check_body(checker, unit.unit.body);
    _read_variation(checker, entry, unit.variation);
    _read_bubbles(checker, entry, unit.unit);
    if (profile.find_unit(unit.id) != profile.units.size()) checker.fail("id", "duplicate unit id");
    profile.units.push_back(std::move(unit));
}

void _read_species(Checker& checker, const json& root, Profile& profile, json& defaults) {
    checker.set_path("species.");
    const json* species = object(checker, root, "species");
    if (species == nullptr) return;
    auto& settings = profile.species;
    pair(checker, *species, "pitchRangeHz", settings.pitch_range_hz);
    checker.interval("pitchRangeHz", settings.pitch_range_hz, BASE_HZ);
    number(checker, *species, "audibleOctaves", settings.audible_octaves);
    checker.range("audibleOctaves", settings.audible_octaves, {0.0, 6.0});
    if (const json* follows = member(*species, "formantFollowsTranspose"); follows != nullptr) {
        if (!follows->is_boolean()) return checker.fail("formantFollowsTranspose", "expected true or false");
        settings.is_formant_following = follows->get<bool>();
    }
    const json* found = member(*species, "defaults");
    if (found == nullptr) return;
    if (!found->is_object()) return checker.fail("defaults", "expected an object");
    defaults = *found;
}

// Index of the entry in `list` whose id is `id`, or list.size().
template <typename Entry>
std::size_t _index_of(const std::vector<Entry>& list, std::string_view id) {
    const auto found = std::find_if(list.begin(), list.end(), [id](const Entry& entry) { return entry.id == id; });
    return static_cast<std::size_t>(found - list.begin());
}

// Resolves a list of ids against `list`; fails naming the first unknown id.
template <typename Entry>
std::vector<std::size_t> _resolve(Checker& checker, const json& ids, const char* key, const std::vector<Entry>& list) {
    std::vector<std::size_t> indices;
    for (const json& id : ids) {
        const std::size_t index = id.is_string() ? _index_of(list, id.get<std::string>()) : list.size();
        if (index == list.size()) {
            checker.fail(key, std::format("unknown id {}", id.dump()));
            return {};
        }
        indices.push_back(index);
    }
    return indices;
}

// A list [{"unit": id, "weight": w}, ...] (G3 choose, G9 chain); weights in (0, 1000], at most
// MAX_UNIT_CHOICES; an error leaves an empty result.
std::vector<whale_engine::UnitChoice> _read_alternatives(Checker& checker, const json& alternatives, const Profile& profile,
                                                         const std::string& key) {
    std::vector<whale_engine::UnitChoice> choice;
    for (const json& alternative : alternatives) {
        const json* unit = alternative.is_object() ? member(alternative, "unit") : nullptr;
        if (unit == nullptr) {
            checker.fail(key, "expected choose entries {\"unit\": id, \"weight\": w}");
            return {};
        }
        const auto resolved = _resolve(checker, json::array({*unit}), key.c_str(), profile.units);
        if (resolved.empty()) return {};
        whale_engine::UnitChoice option{resolved[0], 1.0};
        number(checker, alternative, "weight", option.weight);
        if (option.weight <= 0.0 || option.weight > 1000.0) {
            checker.fail(key, std::format("expected weight above 0 to 1000, got {}", option.weight));
        }
        choice.push_back(option);
    }
    if (choice.size() > whale_engine::MAX_UNIT_CHOICES) checker.fail(key, std::format("expected at most {} alternatives", whale_engine::MAX_UNIT_CHOICES));
    return choice;
}

// One phrase entry {"choose": [{"unit": id, "weight": w}, ...]} (G3); weights > 0, at least one alternative.
std::vector<whale_engine::UnitChoice> _read_choice(Checker& checker, const json& entry, const Profile& profile,
                                                   const std::string& key) {
    const json* alternatives = member(entry, "choose");
    if (alternatives == nullptr || !alternatives->is_array() || alternatives->empty()) {
        checker.fail(key, "expected a unit id or {\"choose\": [...]}");
        return {};
    }
    return _read_alternatives(checker, *alternatives, profile, key);
}

// A non-empty alternatives list under `key` of `parent`.
std::vector<whale_engine::UnitChoice> _required_alternatives(Checker& checker, const json& parent, const char* key,
                                                             const Profile& profile, const std::string& path) {
    const json* list = member(parent, key);
    if (list == nullptr || !list->is_array() || list->empty()) {
        checker.fail(path, "expected a non-empty list [{\"unit\": id, \"weight\": w}, ...]");
        return {};
    }
    return _read_alternatives(checker, *list, profile, path);
}

// G9 chain {"start": [...], "next": {"<unit>": [...]}, "end": {"first", "rise"}}; `units` gets the start alternatives.
void _read_chain(Checker& checker, const json& chain, const Profile& profile, whale_engine::Phrase& phrase) {
    if (!chain.is_object()) return checker.fail("chain", "expected an object");
    auto& result = phrase.chain;
    result.start = _required_alternatives(checker, chain, "start", profile, "chain.start");
    if (!checker.is_ok()) return;
    for (const auto& option : result.start) phrase.units.push_back(option.unit);
    if (const json* next = member(chain, "next")) {
        if (!next->is_object()) return checker.fail("chain.next", "expected an object {\"<unit>\": [...]}");
        result.next.resize(profile.units.size());
        for (const auto& [id, list] : next->items()) {
            const std::string path = std::format("chain.next.{}", id);
            const std::size_t unit = _index_of(profile.units, id);
            if (unit == profile.units.size()) return checker.fail(path, std::format("unknown id \"{}\"", id));
            result.next[unit] = _required_alternatives(checker, *next, id.c_str(), profile, path);
            if (!checker.is_ok()) return;
        }
    }
    if (const json* end = member(chain, "end")) {
        if (!end->is_object()) return checker.fail("chain.end", "expected an object {first, rise}");
        number(checker, *end, "first", result.end.first);
        number(checker, *end, "rise", result.end.rise);
    }
    checker.range("chain.end.first", result.end.first, FRACTION);
    checker.range("chain.end.rise", result.end.rise, FRACTION);
}

// Phrase units: ids, or choice objects (G3). `units` gets the first alternative of a choice.
void _read_phrase_units(Checker& checker, const json& units, const Profile& profile, whale_engine::Phrase& phrase) {
    bool has_choice = false;
    std::vector<std::vector<whale_engine::UnitChoice>> choices;
    for (std::size_t position = 0; position < units.size() && checker.is_ok(); ++position) {
        const json& entry = units[position];
        const std::string key = std::format("units[{}]", position);
        if (!entry.is_object()) {
            const auto resolved = _resolve(checker, json::array({entry}), "units", profile.units);
            if (resolved.empty()) return;
            phrase.units.push_back(resolved[0]);
            choices.emplace_back();
            continue;
        }
        choices.push_back(_read_choice(checker, entry, profile, key));
        if (choices.back().empty()) return;
        phrase.units.push_back(choices.back()[0].unit);
        has_choice = true;
    }
    if (has_choice) phrase.choices = std::move(choices);
}

// N9b legato {share, dipDb} of the song or of one phrase; absent = no joins
// or the song's. The join time follows the interval (engine).
void _read_legato(Checker& checker, const json& parent, whale_engine::LegatoSettings& legato) {
    const json* group = member(parent, "legato");
    if (group == nullptr) return;
    if (!group->is_object()) return checker.fail("legato", "expected an object {share, dipDb}");
    number(checker, *group, "share", legato.share);
    checker.range("legato.share", legato.share, FRACTION);
    number(checker, *group, "dipDb", legato.dip_db);
    checker.range("legato.dipDb", legato.dip_db, {-60.0, 0.0});
}

void _read_phrases(Checker& checker, const json& root, Profile& profile) {
    checker.set_path("");
    const json* phrases = array(checker, root, "phrases");
    for (std::size_t index = 0; phrases != nullptr && index < phrases->size() && checker.is_ok(); ++index) {
        const json& entry = (*phrases)[index];
        whale_engine::Phrase phrase;
        checker.set_path(std::format("phrases[{}].", index));
        if (!entry.is_object()) return checker.fail("", "expected an object");
        phrase.id = text(checker, entry, "id");
        if (const json* chain = member(entry, "chain")) {
            if (member(entry, "units") != nullptr) checker.fail("chain", "expected either units or chain");
            _read_chain(checker, *chain, profile, phrase);
        } else if (const json* units = array(checker, entry, "units")) {
            _read_phrase_units(checker, *units, profile, phrase);
        }
        pair(checker, entry, "gapsS", phrase.gap_s);
        checker.interval("gapsS", phrase.gap_s, {0.0, 60.0});
        log_normal(checker, entry, "gapLog", phrase.gap_log, 60.0);
        number(checker, entry, "repeatGapFactor", phrase.repeat_gap_factor);
        checker.range("repeatGapFactor", phrase.repeat_gap_factor, {0.0, 200.0});
        if (member(entry, "legato") != nullptr) _read_legato(checker, entry, phrase.legato.emplace());
        if (_index_of(profile.phrases, phrase.id) != profile.phrases.size()) checker.fail("id", "duplicate phrase id");
        profile.phrases.push_back(std::move(phrase));
    }
}

void _read_theme(Checker& checker, const json& entry, Profile& profile) {
    whale_engine::Theme theme;
    theme.id = text(checker, entry, "id");
    const json* phrase = member(entry, "phrase");
    if (phrase == nullptr) return checker.fail("phrase", "expected a phrase id");
    const auto resolved = _resolve(checker, json::array({*phrase}), "phrase", profile.phrases);
    if (!resolved.empty()) theme.phrase = resolved[0];
    Range repeat{1.0, 1.0};
    pair(checker, entry, "repeat", repeat);
    checker.interval("repeat", repeat, {1.0, 100.0});
    theme.repeat_low = static_cast<int>(repeat.low);
    theme.repeat_high = static_cast<int>(repeat.high);
    if (theme.repeat_low != repeat.low || theme.repeat_high != repeat.high) checker.fail("repeat", "expected whole numbers");
    if (_index_of(profile.themes, theme.id) != profile.themes.size()) checker.fail("id", "duplicate theme id");
    profile.themes.push_back(std::move(theme));
}

void _read_song(Checker& checker, const json& root, Profile& profile) {
    checker.set_path("");
    const json* themes = array(checker, root, "themes");
    for (std::size_t index = 0; themes != nullptr && index < themes->size() && checker.is_ok(); ++index) {
        checker.set_path(std::format("themes[{}].", index));
        if (!(*themes)[index].is_object()) return checker.fail("", "expected an object");
        _read_theme(checker, (*themes)[index], profile);
    }
    checker.set_path("song.");
    const json* song = checker.is_ok() ? object(checker, root, "song") : nullptr;
    if (song == nullptr) return;
    const json* order = array(checker, *song, "order");
    if (order != nullptr) profile.song.order = _resolve(checker, *order, "order", profile.themes);
    number(checker, *song, "stayProbability", profile.song.stay_probability);
    checker.range("stayProbability", profile.song.stay_probability, FRACTION);
    pair(checker, *song, "pauseS", profile.song.pause_s);
    checker.interval("pauseS", profile.song.pause_s, {0.0, 600.0});
    log_normal(checker, *song, "pauseLog", profile.song.pause_log, 600.0);
    number(checker, *song, "transitionProbability", profile.song.transition_probability);
    checker.range("transitionProbability", profile.song.transition_probability, FRACTION);
    _read_legato(checker, *song, profile.song.legato);
}

// N19 group "environment.grains": the group's presence with a mix above 0 switches the effect on.
void _read_grains(Checker& checker, const json& environment, whale_engine::GranularSettings& grains) {
    const json* group = member(environment, "grains");
    if (group == nullptr) return;
    if (!group->is_object()) return checker.fail("grains", "expected an object");
    checker.set_path("environment.grains.");
    number(checker, *group, "mix", grains.mix);
    number(checker, *group, "lengthS", grains.length_s);
    number(checker, *group, "densityPerS", grains.density_per_s);
    number(checker, *group, "delayS", grains.delay_s);
    number(checker, *group, "spreadS", grains.spread_s);
    number(checker, *group, "feedback", grains.feedback);
    number(checker, *group, "shiftSemitones", grains.shift_semitones);
    number(checker, *group, "shiftShare", grains.shift_share);
    checker.range("mix", grains.mix, FRACTION);
    checker.range("lengthS", grains.length_s, {0.02, 2.0});
    checker.range("densityPerS", grains.density_per_s, {0.1, 20.0});
    // Delay and spread together stay within the 8 s buffer.
    checker.range("delayS", grains.delay_s, {0.02, 4.0});
    checker.range("spreadS", grains.spread_s, {0.0, 4.0});
    checker.range("feedback", grains.feedback, {0.0, 0.95});
    checker.range("shiftSemitones", grains.shift_semitones, {-24.0, 24.0});
    checker.range("shiftShare", grains.shift_share, FRACTION);
    checker.set_path("environment.");
}

void _read_environment(Checker& checker, const json& root, Profile& profile) {
    checker.set_path("environment.");
    const json* group = member(root, "environment");
    if (group == nullptr) return;
    if (!group->is_object()) return checker.fail("", "expected an object");
    auto& environment = profile.environment;
    number(checker, *group, "reverbS", environment.reverb_s);
    checker.range("reverbS", environment.reverb_s, {0.0, 20.0});
    number(checker, *group, "noiseBed", environment.noise_bed);
    checker.range("noiseBed", environment.noise_bed, FRACTION);
    number(checker, *group, "distance", environment.distance);
    checker.range("distance", environment.distance, FRACTION);
    number(checker, *group, "airEcho", environment.air_echo);
    checker.range("airEcho", environment.air_echo, FRACTION);
    number(checker, *group, "airReverb", environment.air_reverb);
    checker.range("airReverb", environment.air_reverb, {0.0, 4.0});
    number(checker, *group, "fill", environment.fill);
    checker.range("fill", environment.fill, {0.0, 2.0});   // N15b: above 1 = fantasy overfill
    number(checker, *group, "altitudeM", environment.altitude_m);
    checker.range("altitudeM", environment.altitude_m, {0.0, whale_engine::MAX_ALTITUDE_M});
    number(checker, *group, "windDb", environment.wind_db);
    checker.range("windDb", environment.wind_db, {-120.0, 0.0});
    number(checker, *group, "swayWidth", environment.sway_width);
    checker.range("swayWidth", environment.sway_width, FRACTION);
    number(checker, *group, "swayPeriodS", environment.sway_period_s);
    checker.range("swayPeriodS", environment.sway_period_s, {2.0, 300.0});
    number(checker, *group, "pitchWanderSemitones", environment.pitch_wander_semitones);
    checker.range("pitchWanderSemitones", environment.pitch_wander_semitones, {0.0, 12.0});
    number(checker, *group, "pitchWanderPeriodS", environment.pitch_wander_period_s);
    checker.range("pitchWanderPeriodS", environment.pitch_wander_period_s, {5.0, 1200.0});
    number(checker, *group, "levelDb", environment.level_db);
    checker.range("levelDb", environment.level_db, {-24.0, 24.0});
    _read_grains(checker, *group, environment.grains);
    number(checker, *group, "windGust", environment.wind_gust);
    checker.range("windGust", environment.wind_gust, FRACTION);
    if (const json* medium = member(*group, "medium"); medium != nullptr) {
        const auto found = std::find(names::MEDIA.begin(), names::MEDIA.end(), medium->is_string() ? medium->get<std::string>() : "");
        if (found == names::MEDIA.end()) return checker.fail("medium", "expected water or air");
        environment.medium = static_cast<whale_engine::Medium>(found - names::MEDIA.begin());
    }
    const json* color = member(*group, "noiseColor");
    if (color == nullptr) return;
    const auto found = std::find(names::COLORS.begin(), names::COLORS.end(), color->is_string() ? color->get<std::string>() : "");
    if (found == names::COLORS.end()) return checker.fail("noiseColor", "expected white, pink or brown");
    environment.noise_color = static_cast<whale_engine::NoiseColor>(found - names::COLORS.begin());
}

// AP12 picture keywords, free text for the picture theme rule; no effect on the sound.
void _read_image_tags(Checker& checker, const json& root, Profile& profile) {
    const json* tags = member(root, "imageTags");
    if (tags == nullptr) return;
    if (!tags->is_array()) return checker.fail("imageTags", "expected a list of words");
    for (const json& tag : *tags) {
        if (!tag.is_string() || tag.get<std::string>().empty()) return checker.fail("imageTags", "expected a list of words");
        profile.image_tags.push_back(tag.get<std::string>());
    }
}

void _read_header(Checker& checker, const json& root, Profile& profile) {
    const json* version = member(root, "schemaVersion");
    if (version == nullptr || !version->is_number_integer() || version->get<int>() != SCHEMA_VERSION) {
        return checker.fail("schemaVersion", std::format("expected {}", SCHEMA_VERSION));
    }
    profile.id = text(checker, root, "id");
    profile.name = text(checker, root, "name");
    const std::string category = text(checker, root, "category");
    const auto found = std::find(names::CATEGORIES.begin(), names::CATEGORIES.end(), category);
    if (found == names::CATEGORIES.end()) return checker.fail("category", "expected baleen, toothed or invented");
    profile.category = static_cast<whale_engine::Category>(found - names::CATEGORIES.begin());
    _read_image_tags(checker, root, profile);
    number(checker, root, "groupDistance", profile.group_distance);
    checker.range("groupDistance", profile.group_distance, {0.02, 0.4});
    number(checker, root, "displayDepthM", profile.display_depth_m);
    checker.range("displayDepthM", profile.display_depth_m, {0.0, 11000.0});   // deepest place of the sea
}

}  // namespace

ProfileResult load_profile(std::string_view json_text, std::string_view source) {
    Checker checker(source);
    const json root = json::parse(json_text, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        checker.fail("", "not a JSON object");
        return {std::nullopt, checker.error()};
    }
    Profile profile;
    json defaults = json::object();
    _read_header(checker, root, profile);
    if (checker.is_ok()) _read_species(checker, root, profile, defaults);
    checker.set_path("");
    const json* units = checker.is_ok() ? array(checker, root, "units") : nullptr;
    if (units != nullptr && units->size() > whale_engine::MAX_PROFILE_UNITS) {
        checker.fail("units", std::format("expected at most {} units", whale_engine::MAX_PROFILE_UNITS));
    }
    for (std::size_t index = 0; units != nullptr && index < units->size() && checker.is_ok(); ++index) {
        checker.set_path(std::format("units[{}].", index));
        if (!(*units)[index].is_object()) checker.fail("", "expected an object");
        if (checker.is_ok()) _read_unit(checker, defaults, (*units)[index], profile);
    }
    if (checker.is_ok()) _read_phrases(checker, root, profile);
    if (checker.is_ok()) _read_song(checker, root, profile);
    if (checker.is_ok()) _read_environment(checker, root, profile);
    if (!checker.is_ok()) return {std::nullopt, checker.error()};
    return {std::move(profile), {}};
}

std::span<const std::string_view> embedded_profile_ids() {
    static const std::vector<std::string_view> ids = [] {
        std::vector<std::string_view> list;
        for (const auto& entry : embedded::entries()) list.push_back(entry.id);
        return list;
    }();
    return ids;
}

std::string display_depth_conflict(std::span<const Profile> profiles) {
    for (std::size_t index = 0; index < profiles.size(); ++index) {
        const Profile& profile = profiles[index];
        if (profile.display_depth_m <= 0.0) continue;
        for (const Profile& other : profiles.subspan(index + 1)) {
            if (other.display_depth_m != profile.display_depth_m) continue;
            return std::format("{} and {}: displayDepthM: expected a depth of its own, both have {}", profile.id, other.id, profile.display_depth_m);
        }
    }
    return {};
}

LibraryResult load_embedded_library() {
    LibraryResult library;
    for (const std::string_view id : embedded_profile_ids()) {
        ProfileResult result = load_embedded_profile(id);
        if (!result.profile) return {{}, std::move(result.error)};
        library.profiles.push_back(std::move(*result.profile));
    }
    library.error = display_depth_conflict(library.profiles);
    if (!library.error.empty()) library.profiles.clear();
    return library;
}

std::optional<std::string_view> embedded_profile_text(std::string_view id) {
    for (const auto& entry : embedded::entries()) {
        if (entry.id == id) return entry.text;
    }
    return std::nullopt;
}

ProfileResult load_embedded_profile(std::string_view id) {
    const auto text = embedded_profile_text(id);
    if (!text) return {std::nullopt, std::format("no embedded profile '{}'", id)};
    return load_profile(*text, std::format("{}.json", id));
}

}  // namespace whale_profiles
