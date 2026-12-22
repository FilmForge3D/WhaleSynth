// Unit JSON writer and reader (nlohmann/json without exceptions).
#include <whale_profiles/unit_json.hpp>

#include "names.hpp"

#include <whale_engine/excitation_weights.hpp>

#include <nlohmann/json.hpp>

#include <array>
#include <cstddef>
#include <span>
#include <utility>

namespace whale_profiles {

namespace {

using nlohmann::json;
using whale_engine::CurveShape;
using whale_engine::NoiseColor;
using whale_engine::Unit;

constexpr auto SHAPE_NAMES = names::SHAPES;
constexpr auto COLOR_NAMES = names::COLORS;
constexpr auto MIXING_NAMES = names::MIXING;

json _list(std::span<const double> values) {
    json list = json::array();
    for (const double value : values) list.push_back(value);
    return list;
}

json _contour(const whale_engine::ContourSettings& contour) {
    json points = json::array();
    for (std::size_t index = 0; index < contour.point_count; ++index) {
        const auto& point = contour.points[index];
        points.push_back({point.time, point.semitones, SHAPE_NAMES[static_cast<std::size_t>(point.shape_to_next)]});
    }
    json group = {{"baseHz", contour.base_hz},
            {"durationS", contour.duration_s},
            {"points", points},
            {"vibratoRateHz", contour.vibrato_rate_hz},
            {"vibratoDepthSemitones", contour.vibrato_depth_semitones},
            {"vibratoFadeS", contour.vibrato_fade_s},
            {"jitter", contour.jitter_fraction},
            {"jumpRatePerS", contour.jump_rate_per_s},
            {"jumpSemitones", contour.jump_semitones},
            {"jumpHoldS", contour.jump_hold_s}};
    if (contour.repeat_count != 1) group["repeat"] = contour.repeat_count;
    if (contour.repeat_step_semitones != 0.0) group["repeatStepSemitones"] = contour.repeat_step_semitones;   // N13a
    if (contour.repeat_tempo != 1.0) group["repeatTempo"] = contour.repeat_tempo;
    if (contour.repeat_gap > 0.0) group["repeatGap"] = contour.repeat_gap;
    return group;
}

json _curve(const whale_engine::CourseCurve& curve) {
    json list = json::array();
    for (int index = 0; index < curve.count; ++index) {
        const auto& point = curve.points[static_cast<std::size_t>(index)];
        list.push_back({point.time, point.db});
    }
    return list;
}

// N12d group "course" of a spectrum.
json _course(const whale_engine::CourseSettings& course) {
    return {{"levelDb", _curve(course.level)},
            {"overtonesDb", _curve(course.overtones)},
            {"overtoneSpread", course.overtone_spread},
            {"flickerDb", course.flicker_db},
            {"levelFlickerDb", course.level_flicker_db},
            {"flickerHz", course.flicker_hz}};
}

json _spectrum(const whale_engine::SpectrumSettings& spectrum) {
    const auto count = static_cast<std::size_t>(spectrum.harmonic_level_count);
    json group = {{"harmonicLevelsDb", _list(std::span(spectrum.harmonic_levels_db).first(count))},
            {"lowpassHarmonic", spectrum.lowpass_harmonic},
            {"microFmCents", spectrum.micro_fm_cents},
            {"microAmDepth", spectrum.micro_am_depth},
            {"partials", spectrum.partial_count},
            {"tiltDbPerOctave", spectrum.tilt_db_per_octave},
            {"detuneCents", spectrum.detune_cents},
            {"drift", spectrum.drift_depth},
            {"subHalf", spectrum.subharmonic_half},
            {"subThird", spectrum.subharmonic_third}};
    if (spectrum.course.is_active()) group["course"] = _course(spectrum.course);
    return group;
}

json _noise(const Unit& unit) {
    const auto& noise = unit.noise;
    json group = {{"color", COLOR_NAMES[static_cast<std::size_t>(noise.color)]},
            {"level", noise.level},
            {"bandLimited", noise.is_band_limited},
            {"followsPitch", noise.follows_pitch},
            {"bandRatio", noise.band_ratio},
            {"bandHz", noise.band_hz},
            {"bandQuality", noise.band_quality}};
    if (noise.band_order != 1) group["bandOrder"] = noise.band_order;   // N12g, written only when steeper
    if (noise.pulse_depth > 0.0) {   // N12c, written only when the noise pulses
        group["pulseDepth"] = noise.pulse_depth;
        group["pulseShape"] = noise.pulse_shape;
    }
    if (noise.pulse_spread_db > 0.0) group["pulseSpreadDb"] = noise.pulse_spread_db;
    if (noise.level_course.count > 0) group["levelDb"] = _curve(noise.level_course);
    if (noise.band_octaves.count > 0) group["bandOctaves"] = _curve(noise.band_octaves);
    return group;
}

json _formants(const Unit& unit) {
    const auto& formants = unit.formants;
    const std::size_t count = formants.count;
    return {{"startHz", _list(std::span(formants.start_hz).first(count))},
            {"endHz", _list(std::span(formants.end_hz).first(count))},
            {"gain", _list(std::span(formants.gain).first(count))},
            {"quality", formants.quality},
            {"amount", formants.amount},
            {"shift", formants.shift}};
}

bool _is_default_excitation(const whale_engine::ExcitationSettings& excitation) {
    const whale_engine::ExcitationSettings defaults;
    return excitation.amount == defaults.amount && excitation.weights == defaults.weights &&
           excitation.mixing == defaults.mixing;
}

// The unit's own call weights as the fit weights at blend 0: reads back as exactly the same unit.
json _excitation(const Unit& unit) {
    const auto& excitation = unit.excitation;
    return {{"amount", excitation.amount},
            {"mixing", MIXING_NAMES[static_cast<std::size_t>(excitation.mixing)]},
            {"weightsFit", _list(excitation.weights)},
            {"weightsEqual", _list(excitation.weights)},
            {"blend", _list(std::array<double, 2>{0.0, 0.0})},
            {"weightSpread", 0.0}};
}

// N2 group "clicks", written only for an active click group.
json _clicks(const whale_engine::ClickSettings& clicks) {
    json group = {{"rateHz", clicks.rate_hz},
            {"rateEndHz", clicks.rate_end_hz},
            {"jitter", clicks.jitter},
            {"codaS", _list(std::span<const double>(clicks.coda_intervals_s.data(), clicks.coda_count))},
            {"codaRepeat", clicks.is_coda_repeated},
            {"centreHz", clicks.centre_hz},
            {"lengthS", clicks.length_s},
            {"pulses", clicks.pulse_count},
            {"pulseIntervalS", clicks.pulse_interval_s},
            {"pulseDecay", clicks.pulse_decay},
            {"levelDb", clicks.level_db},
            {"toneLevel", clicks.tone_level},
            {"rateFromPitch", clicks.is_rate_from_pitch}};
    if (clicks.centre_spread > 0.0) group["centreSpread"] = clicks.centre_spread;         // N12g
    if (clicks.level_spread_db > 0.0) group["levelSpreadDb"] = clicks.level_spread_db;   // N12g
    if (clicks.body_hz > 0.0) {   // N7c, written only when the click has a body
        group["bodyHz"] = clicks.body_hz;
        group["bodyDecayS"] = clicks.body_decay_s;
        group["bodyLevelDb"] = clicks.body_level_db;
    }
    if (clicks.bang.decay_s > 0.0) {   // N12a, written only when the click fires a bang
        group["bang"] = {{"decayS", clicks.bang.decay_s},           {"levelDb", clicks.bang.level_db},
                         {"centreHz", clicks.bang.centre_hz},       {"tailLevelDb", clicks.bang.tail_level_db},
                         {"tailDelayS", clicks.bang.tail_delay_s}, {"tailDecayS", clicks.bang.tail_decay_s},
                         {"tailCentreHz", clicks.bang.tail_centre_hz}};
    }
    return group;
}

// N5 group "second", written only when active; its duration always follows the unit's.
json _second(const Unit& unit) {
    json contour = _contour(unit.second.contour);
    contour.erase("durationS");
    json group = {{"contour", contour}, {"spectrum", _spectrum(unit.second.spectrum)}, {"levelDb", unit.second.level_db}};
    if (unit.second.excitation_amount > 0.0) group["excitationAmount"] = unit.second.excitation_amount;   // N12d
    const auto& pulse = unit.second.pulse;
    if (pulse.depth > 0.0 || pulse.rate_hz > 0.0) {   // N7b
        group["pulse"] = {{"rateHz", pulse.rate_hz}, {"shape", pulse.shape}, {"depth", pulse.depth}};
    }
    if (unit.second.clicks.is_active) group["clicks"] = _clicks(unit.second.clicks);
    return group;
}

// N16 group "body", written only when active; modes as [ratio, decay in seconds, level in dB].
json _body(const whale_engine::BodySettings& body) {
    json modes = json::array();
    for (std::size_t index = 0; index < body.mode_count; ++index) {
        modes.push_back({body.modes[index].ratio, body.modes[index].decay_s, body.modes[index].level_db});
    }
    return {{"baseHz", body.base_hz},   {"followsPitch", body.is_following_pitch},
            {"levelDb", body.level_db}, {"bendSemitones", body.bend_semitones},
            {"dryLevel", body.dry_level}, {"modes", modes}};
}

// N17 group "creak", written only when active.
json _creak(const whale_engine::CreakSettings& creak) {
    return {{"rateHz", creak.rate_hz},
            {"rateEndHz", creak.rate_end_hz},
            {"irregularity", creak.irregularity},
            {"skinHz", creak.skin_hz},
            {"stretchSemitones", creak.stretch_semitones},
            {"decayS", creak.decay_s},
            {"levelDb", creak.level_db},
            {"toneLevel", creak.tone_level},
            {"highPassHz", creak.high_pass_hz},
            {"drive", creak.drive}};
}

// Field reader that remembers the first error with its path.
class Reader {
public:
    const std::string& error() const { return error_; }

    // Returns the sub-object `key` of `parent` or null; a non-object is an error.
    const json* group(const json& parent, const char* key) {
        const auto found = parent.find(key);
        if (found == parent.end()) return nullptr;
        if (!found->is_object() && error_.empty()) error_ = std::string(key) + ": expected an object";
        return found->is_object() ? &*found : nullptr;
    }

    template <typename Number>
    void number(const json* parent, const char* key, Number& value) {
        const json* field = _field(parent, key);
        if (field == nullptr) return;
        if (!field->is_number()) return _fail(key, "expected a number");
        value = field->get<Number>();
    }

    void boolean(const json* parent, const char* key, bool& value) {
        const json* field = _field(parent, key);
        if (field == nullptr) return;
        if (!field->is_boolean()) return _fail(key, "expected true or false");
        value = field->get<bool>();
    }

    // Reads a number list of at most `values.size()` entries; returns the count read.
    template <typename Count>
    void list(const json* parent, const char* key, std::span<double> values, Count& count) {
        const json* field = _field(parent, key);
        if (field == nullptr) return;
        if (!field->is_array() || field->size() > values.size()) return _fail(key, "expected a list of numbers (too long?)");
        count = 0;
        for (const json& item : *field) {
            if (!item.is_number()) return _fail(key, "expected a list of numbers");
            values[static_cast<std::size_t>(count++)] = item.get<double>();
        }
    }

    // Reads a name from `names`; stores its index.
    template <typename Enum, std::size_t Size>
    void name(const json* parent, const char* key, const std::array<std::string_view, Size>& names, Enum& value) {
        const json* field = _field(parent, key);
        if (field == nullptr) return;
        for (std::size_t index = 0; field->is_string() && index < Size; ++index) {
            if (field->get<std::string>() == names[index]) {
                value = static_cast<Enum>(index);
                return;
            }
        }
        _fail(key, "unknown name");
    }

    void set_path(std::string path) { path_ = std::move(path); }

    void fail(const char* key, const char* message) { _fail(key, message); }

private:
    const json* _field(const json* parent, const char* key) const {
        if (parent == nullptr || !error_.empty()) return nullptr;
        const auto found = parent->find(key);
        return found == parent->end() ? nullptr : &*found;
    }

    void _fail(const char* key, const char* message) {
        if (error_.empty()) error_ = path_ + key + ": " + message;
    }

    std::string path_;
    std::string error_;
};

void _read_points(Reader& reader, const json* contour, whale_engine::ContourSettings& settings) {
    if (contour == nullptr || !reader.error().empty()) return;
    const auto found = contour->find("points");
    if (found == contour->end()) return;
    if (!found->is_array() || found->size() < 2 || found->size() > whale_engine::MAX_BREAKPOINTS) {
        return reader.fail("points", "expected 2 to MAX_BREAKPOINTS points");
    }
    settings.point_count = 0;
    for (const json& entry : *found) {
        if (!entry.is_array() || entry.size() != 3 || !entry[0].is_number() || !entry[1].is_number()) {
            return reader.fail("points", "each point is [time, semitones, shape]");
        }
        auto& point = settings.points[settings.point_count++];
        point.time = entry[0].get<double>();
        point.semitones = entry[1].get<double>();
        const json holder = {{"shape", entry[2]}};
        reader.name(&holder, "shape", SHAPE_NAMES, point.shape_to_next);
    }
}

void _read_contour(Reader& reader, const json& root, whale_engine::ContourSettings& contour,
                   const std::string& prefix) {
    reader.set_path(prefix + "contour.");
    const json* group = reader.group(root, "contour");
    reader.number(group, "baseHz", contour.base_hz);
    reader.number(group, "durationS", contour.duration_s);
    _read_points(reader, group, contour);
    reader.number(group, "vibratoRateHz", contour.vibrato_rate_hz);
    reader.number(group, "vibratoDepthSemitones", contour.vibrato_depth_semitones);
    reader.number(group, "vibratoFadeS", contour.vibrato_fade_s);
    reader.number(group, "jitter", contour.jitter_fraction);
    reader.number(group, "jumpRatePerS", contour.jump_rate_per_s);
    reader.number(group, "jumpSemitones", contour.jump_semitones);
    reader.number(group, "jumpHoldS", contour.jump_hold_s);
    reader.number(group, "repeat", contour.repeat_count);
    reader.number(group, "repeatStepSemitones", contour.repeat_step_semitones);
    reader.number(group, "repeatTempo", contour.repeat_tempo);
    reader.number(group, "repeatGap", contour.repeat_gap);
}

void _read_curve(Reader& reader, const json* group, const char* key, whale_engine::CourseCurve& curve) {
    if (group == nullptr || !reader.error().empty()) return;
    const auto found = group->find(key);
    if (found == group->end()) return;
    if (!found->is_array() || found->size() > curve.points.size()) return reader.fail(key, "expected at most 8 points [time, dB]");
    curve.count = 0;
    for (const json& entry : *found) {
        if (!entry.is_array() || entry.size() != 2 || !entry[0].is_number() || !entry[1].is_number()) {
            return reader.fail(key, "each point is [time, dB]");
        }
        curve.points[static_cast<std::size_t>(curve.count++)] = {entry[0].get<double>(), entry[1].get<double>()};
    }
}

void _read_course(Reader& reader, const json& spectrum, whale_engine::CourseSettings& course, const std::string& prefix) {
    reader.set_path(prefix + "spectrum.course.");
    const json* group = reader.group(spectrum, "course");
    _read_curve(reader, group, "levelDb", course.level);
    _read_curve(reader, group, "overtonesDb", course.overtones);
    reader.number(group, "overtoneSpread", course.overtone_spread);
    reader.number(group, "flickerDb", course.flicker_db);
    reader.number(group, "levelFlickerDb", course.level_flicker_db);
    reader.number(group, "flickerHz", course.flicker_hz);
}

void _read_spectrum(Reader& reader, const json& root, whale_engine::SpectrumSettings& spectrum,
                    const std::string& prefix) {
    reader.set_path(prefix + "spectrum.");
    const json* group = reader.group(root, "spectrum");
    reader.list(group, "harmonicLevelsDb", spectrum.harmonic_levels_db, spectrum.harmonic_level_count);
    reader.number(group, "lowpassHarmonic", spectrum.lowpass_harmonic);
    reader.number(group, "microFmCents", spectrum.micro_fm_cents);
    reader.number(group, "microAmDepth", spectrum.micro_am_depth);
    reader.number(group, "partials", spectrum.partial_count);
    reader.number(group, "tiltDbPerOctave", spectrum.tilt_db_per_octave);
    reader.number(group, "detuneCents", spectrum.detune_cents);
    reader.number(group, "drift", spectrum.drift_depth);
    reader.number(group, "subHalf", spectrum.subharmonic_half);
    reader.number(group, "subThird", spectrum.subharmonic_third);
    if (group != nullptr) _read_course(reader, *group, spectrum.course, prefix);
}

void _read_sound(Reader& reader, const json& root, Unit& unit) {
    reader.set_path("pulse.");
    const json* pulse = reader.group(root, "pulse");
    reader.number(pulse, "rateHz", unit.pulse.rate_hz);
    reader.number(pulse, "rateEndHz", unit.pulse_rate_end_hz);
    reader.number(pulse, "shape", unit.pulse.shape);
    reader.number(pulse, "depth", unit.pulse.depth);
    reader.set_path("noise.");
    const json* noise = reader.group(root, "noise");
    reader.name(noise, "color", COLOR_NAMES, unit.noise.color);
    reader.number(noise, "level", unit.noise.level);
    reader.boolean(noise, "bandLimited", unit.noise.is_band_limited);
    reader.boolean(noise, "followsPitch", unit.noise.follows_pitch);
    reader.number(noise, "bandRatio", unit.noise.band_ratio);
    reader.number(noise, "bandHz", unit.noise.band_hz);
    reader.number(noise, "bandQuality", unit.noise.band_quality);
    reader.number(noise, "bandOrder", unit.noise.band_order);
    reader.number(noise, "pulseDepth", unit.noise.pulse_depth);
    reader.number(noise, "pulseShape", unit.noise.pulse_shape);
    reader.number(noise, "pulseSpreadDb", unit.noise.pulse_spread_db);
    _read_curve(reader, noise, "levelDb", unit.noise.level_course);
    _read_curve(reader, noise, "bandOctaves", unit.noise.band_octaves);
    reader.set_path("formants.");
    const json* formants = reader.group(root, "formants");
    std::size_t end_count = unit.formants.count;
    std::size_t gain_count = unit.formants.count;
    reader.list(formants, "startHz", unit.formants.start_hz, unit.formants.count);
    reader.list(formants, "endHz", unit.formants.end_hz, end_count);
    reader.list(formants, "gain", unit.formants.gain, gain_count);
    if (end_count != unit.formants.count) reader.fail("endHz", "needs as many entries as startHz");
    reader.number(formants, "quality", unit.formants.quality);
    reader.number(formants, "amount", unit.formants.amount);
    reader.number(formants, "shift", unit.formants.shift);
    reader.set_path("envelope.");
    const json* envelope = reader.group(root, "envelope");
    reader.number(envelope, "attackS", unit.envelope.attack_s);
    reader.number(envelope, "releaseS", unit.envelope.release_s);
    reader.number(envelope, "pitchCouplingDb", unit.envelope.pitch_coupling_db_per_octave);
}

// Reads a list of exactly `values.size()` numbers if present.
void _read_fixed_list(Reader& reader, const json* group, const char* key, std::span<double> values) {
    std::size_t count = values.size();
    reader.list(group, key, values, count);
    if (count != values.size()) reader.fail(key, values.size() == 3 ? "expected 3 numbers" : "expected [low, high]");
}

void _read_excitation(Reader& reader, const json& root, Unit& unit, whale_engine::ExcitationVariation& variation) {
    reader.set_path("excitation.");
    const json* group = reader.group(root, "excitation");
    if (group == nullptr) return;
    reader.number(group, "amount", unit.excitation.amount);
    reader.name(group, "mixing", MIXING_NAMES, unit.excitation.mixing);
    _read_fixed_list(reader, group, "weightsFit", variation.weights_fit);
    _read_fixed_list(reader, group, "weightsEqual", variation.weights_equal);
    std::array<double, 2> blend{variation.blend.low, variation.blend.high};
    _read_fixed_list(reader, group, "blend", blend);
    variation.blend = {blend[0], blend[1]};
    reader.number(group, "weightSpread", variation.weight_spread);
    unit.excitation.weights = whale_engine::blended_weights(variation.weights_fit, variation.weights_equal,
                                                            0.5 * (variation.blend.low + variation.blend.high));
}

// N2: the group's presence makes the click generator active; missing fields keep their defaults.
// `prefix` names the enclosing group in error paths ("" or "second.").
void _read_clicks(Reader& reader, const json& root, whale_engine::ClickSettings& clicks, const std::string& prefix) {
    reader.set_path(prefix + "clicks.");
    const json* group = reader.group(root, "clicks");
    if (group == nullptr) return;
    clicks.is_active = true;
    reader.number(group, "rateHz", clicks.rate_hz);
    reader.number(group, "rateEndHz", clicks.rate_end_hz);
    reader.number(group, "jitter", clicks.jitter);
    reader.list(group, "codaS", clicks.coda_intervals_s, clicks.coda_count);
    reader.boolean(group, "codaRepeat", clicks.is_coda_repeated);
    reader.number(group, "centreHz", clicks.centre_hz);
    reader.number(group, "centreSpread", clicks.centre_spread);
    reader.number(group, "levelSpreadDb", clicks.level_spread_db);
    reader.number(group, "lengthS", clicks.length_s);
    reader.number(group, "pulses", clicks.pulse_count);
    reader.number(group, "pulseIntervalS", clicks.pulse_interval_s);
    reader.number(group, "pulseDecay", clicks.pulse_decay);
    reader.number(group, "levelDb", clicks.level_db);
    reader.number(group, "toneLevel", clicks.tone_level);
    reader.boolean(group, "rateFromPitch", clicks.is_rate_from_pitch);
    reader.number(group, "bodyHz", clicks.body_hz);
    reader.number(group, "bodyDecayS", clicks.body_decay_s);
    reader.number(group, "bodyLevelDb", clicks.body_level_db);
    reader.set_path(prefix + "clicks.bang.");   // N12a
    const json* bang = reader.group(*group, "bang");
    reader.number(bang, "decayS", clicks.bang.decay_s);
    reader.number(bang, "levelDb", clicks.bang.level_db);
    reader.number(bang, "centreHz", clicks.bang.centre_hz);
    reader.number(bang, "tailLevelDb", clicks.bang.tail_level_db);
    reader.number(bang, "tailDelayS", clicks.bang.tail_delay_s);
    reader.number(bang, "tailDecayS", clicks.bang.tail_decay_s);
    reader.number(bang, "tailCentreHz", clicks.bang.tail_centre_hz);
}

// N5: the group's presence makes the second pitch active; its contour and spectrum read like the
// unit's own (missing fields keep the engine defaults).
void _read_second(Reader& reader, const json& root, Unit& unit) {
    reader.set_path("");
    const json* group = reader.group(root, "second");
    if (group == nullptr || !reader.error().empty()) return;
    unit.second.is_active = true;
    _read_contour(reader, *group, unit.second.contour, "second.");
    _read_spectrum(reader, *group, unit.second.spectrum, "second.");
    reader.set_path("second.");
    reader.number(group, "levelDb", unit.second.level_db);
    reader.number(group, "excitationAmount", unit.second.excitation_amount);
    reader.set_path("second.pulse.");   // N7b: the second pitch's own pulsing and clicks
    const json* pulse = reader.group(*group, "pulse");
    reader.number(pulse, "rateHz", unit.second.pulse.rate_hz);
    reader.number(pulse, "shape", unit.second.pulse.shape);
    reader.number(pulse, "depth", unit.second.pulse.depth);
    _read_clicks(reader, *group, unit.second.clicks, "second.");
}

// N17: the group's presence makes the creak active.
void _read_creak(Reader& reader, const json& root, whale_engine::CreakSettings& creak) {
    reader.set_path("creak.");
    const json* group = reader.group(root, "creak");
    if (group == nullptr) return;
    creak.is_active = true;
    reader.number(group, "rateHz", creak.rate_hz);
    reader.number(group, "rateEndHz", creak.rate_end_hz);
    reader.number(group, "irregularity", creak.irregularity);
    reader.number(group, "skinHz", creak.skin_hz);
    reader.number(group, "stretchSemitones", creak.stretch_semitones);
    reader.number(group, "decayS", creak.decay_s);
    reader.number(group, "levelDb", creak.level_db);
    reader.number(group, "toneLevel", creak.tone_level);
    reader.number(group, "highPassHz", creak.high_pass_hz);
    reader.number(group, "drive", creak.drive);
}

// Reads the "modes" list of a body; each entry is [ratio, decay, level].
void _read_modes(Reader& reader, const json& group, whale_engine::BodySettings& body) {
    const auto found = group.find("modes");
    if (found == group.end() || !reader.error().empty()) return;
    if (!found->is_array() || found->empty() || found->size() > body.modes.size()) return reader.fail("modes", "expected 1 to 16 modes [ratio, decayS, levelDb]");
    body.mode_count = 0;
    for (const json& entry : *found) {
        const bool is_triple = entry.is_array() && entry.size() == 3 && entry[0].is_number() && entry[1].is_number() && entry[2].is_number();
        if (!is_triple) return reader.fail("modes", "each mode is [ratio, decayS, levelDb]");
        body.modes[body.mode_count++] = {entry[0].get<double>(), entry[1].get<double>(), entry[2].get<double>()};
    }
}

// N16: the group's presence makes the modal body active.
void _read_body(Reader& reader, const json& root, whale_engine::BodySettings& body) {
    reader.set_path("body.");
    const json* group = reader.group(root, "body");
    if (group == nullptr) return;
    body.is_active = true;
    reader.number(group, "baseHz", body.base_hz);
    reader.boolean(group, "followsPitch", body.is_following_pitch);
    reader.number(group, "levelDb", body.level_db);
    reader.number(group, "bendSemitones", body.bend_semitones);
    reader.number(group, "dryLevel", body.dry_level);
    _read_modes(reader, *group, body);
}

}  // namespace

std::string unit_to_json(const Unit& unit, double audible_octaves) {
    json root = {{"id", std::string(unit.name)},
                       {"audibleOctaves", audible_octaves},
                       {"contour", _contour(unit.contour)},
                       {"spectrum", _spectrum(unit.spectrum)},
                       {"pulse",
                        {{"rateHz", unit.pulse.rate_hz},
                         {"rateEndHz", unit.pulse_rate_end_hz},
                         {"shape", unit.pulse.shape},
                         {"depth", unit.pulse.depth}}},
                       {"noise", _noise(unit)},
                       {"formants", _formants(unit)},
                       {"envelope",
                        {{"attackS", unit.envelope.attack_s},
                         {"releaseS", unit.envelope.release_s},
                         {"pitchCouplingDb", unit.envelope.pitch_coupling_db_per_octave}}}};
    if (!_is_default_excitation(unit.excitation)) root["excitation"] = _excitation(unit);
    if (unit.clicks.is_active) root["clicks"] = _clicks(unit.clicks);
    if (unit.second.is_active) root["second"] = _second(unit);
    if (unit.creak.is_active) root["creak"] = _creak(unit.creak);
    if (unit.body.is_active) root["body"] = _body(unit.body);
    return root.dump(2);
}

UnitJsonResult unit_from_json(std::string_view json_text) {
    const json root = json::parse(json_text, nullptr, false);
    if (root.is_discarded() || !root.is_object()) return {std::nullopt, "not a JSON object"};
    ParsedUnit parsed;
    Reader reader;
    const auto id = root.find("id");
    if (id != root.end() && id->is_string()) parsed.name = id->get<std::string>();
    reader.number(&root, "audibleOctaves", parsed.audible_octaves);
    _read_contour(reader, root, parsed.unit.contour, "");
    _read_spectrum(reader, root, parsed.unit.spectrum, "");
    _read_sound(reader, root, parsed.unit);
    _read_excitation(reader, root, parsed.unit, parsed.excitation_variation);
    _read_clicks(reader, root, parsed.unit.clicks, "");
    _read_second(reader, root, parsed.unit);
    _read_creak(reader, root, parsed.unit.creak);
    _read_body(reader, root, parsed.unit.body);
    if (!reader.error().empty()) return {std::nullopt, reader.error()};
    return {std::move(parsed), {}};
}

}  // namespace whale_profiles
